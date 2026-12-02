// SPDX-License-Identifier: LGPL-2.1-or-later
#include "OsSupportWDM.h"
#include "EchoGalsXface.h"
#include "DmaAddressChecks.h"

#ifndef ECHO_DRIVER_VERSION_MAJOR
#define ECHO_DRIVER_VERSION_MAJOR 0
#endif
#ifndef ECHO_DRIVER_VERSION_MINOR
#define ECHO_DRIVER_VERSION_MINOR 1
#endif
#ifndef ECHO_DRIVER_VERSION_PATCH
#define ECHO_DRIVER_VERSION_PATCH 0
#endif

struct ECHO_WDM_PAGE_BLOCK {
    LIST_ENTRY entry;
    PVOID virtualAddress;
    PHYSICAL_ADDRESS logicalAddress;
    PMDL mdl;
    ULONG allocatedBytes;
    ULONG requestedBytes;
};

namespace {
constexpr BOOLEAN kCacheEnabled = TRUE; // x64 common-buffer DMA is coherent.
class ControlGuard {
public:
    explicit ControlGuard(KMUTEX& mutex) : m_mutex(mutex)
    {
        KeWaitForSingleObject(&m_mutex, Executive, KernelMode, FALSE, nullptr);
    }
    ~ControlGuard() { KeReleaseMutex(&m_mutex, FALSE); }
private:
    KMUTEX& m_mutex;
};
}

BYTE OsGetVersion() { return ECHO_DRIVER_VERSION_MAJOR; }
BYTE OsGetRevision() { return ECHO_DRIVER_VERSION_MINOR; }
BYTE OsGetRelease() { return ECHO_DRIVER_VERSION_PATCH; }
void OsAllocateInit() { }

ECHOSTATUS OsAllocateNonPaged(SIZE_T bytes, PPVOID result)
{
    if (!result)
        return ECHOSTATUS_INVALID_PARAM;
    *result = nullptr;
    if (bytes == 0 || bytes > MAXULONG || KeGetCurrentIrql() > DISPATCH_LEVEL)
        return ECHOSTATUS_INVALID_PARAM;
    // ExAllocatePool2 zeroes by default. Never request executable pool.
    *result = ExAllocatePool2(POOL_FLAG_NON_PAGED, bytes, ECHO_POOL_TAG);
    return *result ? ECHOSTATUS_OK : ECHOSTATUS_NO_MEM;
}

ECHOSTATUS OsFreeNonPaged(PVOID memory)
{
    if (KeGetCurrentIrql() > DISPATCH_LEVEL)
        return ECHOSTATUS_INVALID_PARAM;
    if (memory)
        ExFreePoolWithTag(memory, ECHO_POOL_TAG);
    return ECHOSTATUS_OK;
}

COsSupport::COsSupport(WORD deviceId, WORD cardRevision)
    : m_deviceId(deviceId), m_cardRevision(cardRevision), m_dmaAdapter(nullptr),
      m_physicalDeviceObject(nullptr), m_maximumCommonBufferBytes(0),
      m_hardwareAccessible(0)
{
    KeInitializeMutex(&m_controlMutex, 0);
    KeInitializeSpinLock(&m_blockLock);
    InitializeListHead(&m_blocks);
}

COsSupport::~COsSupport()
{
    const NTSTATUS status = ShutdownDma();
    // A caller lifetime bug must not free pages that hardware may still DMA to.
    // On misuse fail closed (retain allocation/adapter), and flag checked builds.
    if (!NT_SUCCESS(status)) {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "EchoLayla: COsSupport destroyed with live DMA resources (%08lx)\n", status);
        NT_ASSERT(NT_SUCCESS(status));
    }
}

NTSTATUS COsSupport::InitializeDma(PDEVICE_OBJECT physicalDeviceObject,
                                  ULONG maximumCommonBufferBytes)
{
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;
    uint32_t rounded = 0;
    if (!physicalDeviceObject || !EchoDma::RoundToPages(maximumCommonBufferBytes,
            PAGE_SIZE, MAXULONG, rounded) || rounded != maximumCommonBufferBytes)
        return STATUS_INVALID_PARAMETER;
    ControlGuard guard(m_controlMutex);
    if (m_dmaAdapter)
        return STATUS_DEVICE_BUSY;
    DEVICE_DESCRIPTION description = {};
    description.Version = DEVICE_DESCRIPTION_VERSION3;
    description.Master = TRUE;
    description.ScatterGather = TRUE;
    description.InterfaceType = PCIBus;
    description.MaximumLength = maximumCommonBufferBytes;
    description.DmaAddressWidth = 32; // VERSION3 ignores Dma32BitAddresses.
    ULONG mapRegisters = 0;
    PDMA_ADAPTER adapter = IoGetDmaAdapter(physicalDeviceObject, &description,
                                         &mapRegisters);
    if (!adapter)
        return STATUS_INSUFFICIENT_RESOURCES;
    PDMA_OPERATIONS operations = adapter->DmaOperations;
    if (!operations || operations->Size < FIELD_OFFSET(DMA_OPERATIONS, FreeCommonBuffer)
            + sizeof(operations->FreeCommonBuffer) || !operations->PutDmaAdapter
            || !operations->AllocateCommonBuffer || !operations->FreeCommonBuffer) {
        if (operations && operations->Size >= FIELD_OFFSET(DMA_OPERATIONS, PutDmaAdapter)
                + sizeof(operations->PutDmaAdapter) && operations->PutDmaAdapter)
            operations->PutDmaAdapter(adapter);
        return STATUS_NOT_SUPPORTED;
    }
    ObReferenceObject(physicalDeviceObject);
    m_physicalDeviceObject = physicalDeviceObject;
    m_maximumCommonBufferBytes = maximumCommonBufferBytes;
    m_dmaAdapter = adapter;
    return STATUS_SUCCESS;
}

NTSTATUS COsSupport::ShutdownDma()
{
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;
    ControlGuard guard(m_controlMutex);
    if (!IsListEmpty(&m_blocks))
        return STATUS_DEVICE_BUSY;
    if (m_dmaAdapter) {
        m_dmaAdapter->DmaOperations->PutDmaAdapter(m_dmaAdapter);
        m_dmaAdapter = nullptr;
    }
    if (m_physicalDeviceObject) {
        ObDereferenceObject(m_physicalDeviceObject);
        m_physicalDeviceObject = nullptr;
    }
    m_maximumCommonBufferBytes = 0;
    return STATUS_SUCCESS;
}

ECHOSTATUS COsSupport::AllocPhysPageBlock(DWORD bytes, PPAGE_BLOCK& result)
{
    result = nullptr;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return ECHOSTATUS_INVALID_PARAM;
    ControlGuard guard(m_controlMutex);
    if (!m_dmaAdapter)
        return ECHOSTATUS_CANT_OPEN;
    uint32_t allocationBytes = 0;
    if (!EchoDma::RoundToPages(bytes, PAGE_SIZE, m_maximumCommonBufferBytes, allocationBytes))
        return ECHOSTATUS_BAD_BUFFER_SIZE;
    auto block = static_cast<PPAGE_BLOCK>(ExAllocatePool2(POOL_FLAG_NON_PAGED,
                                                         sizeof(ECHO_WDM_PAGE_BLOCK), ECHO_POOL_TAG));
    if (!block)
        return ECHOSTATUS_NO_MEM;
    block->allocatedBytes = allocationBytes;
    block->requestedBytes = bytes;
    block->virtualAddress = m_dmaAdapter->DmaOperations->AllocateCommonBuffer(
        m_dmaAdapter, allocationBytes, &block->logicalAddress, kCacheEnabled);
    ECHOSTATUS error = ECHOSTATUS_NO_MEM;
    if (block->virtualAddress) {
        if (!EchoDma::IsDeviceRange32(static_cast<uint64_t>(block->logicalAddress.QuadPart),
                                     allocationBytes)
                || (block->logicalAddress.QuadPart & (PAGE_SIZE - 1)) != 0
                || (reinterpret_cast<ULONG_PTR>(block->virtualAddress) & (PAGE_SIZE - 1)) != 0) {
            error = ECHOSTATUS_NOT_SUPPORTED;
        } else {
            // Zero the entire rounded allocation before a possible user mapping.
            RtlZeroMemory(block->virtualAddress, allocationBytes);
            block->mdl = IoAllocateMdl(block->virtualAddress, allocationBytes,
                                       FALSE, FALSE, nullptr);
            if (block->mdl) {
                MmBuildMdlForNonPagedPool(block->mdl);
                KIRQL oldIrql;
                KeAcquireSpinLock(&m_blockLock, &oldIrql);
                InsertTailList(&m_blocks, &block->entry);
                KeReleaseSpinLock(&m_blockLock, oldIrql);
                result = block;
                return ECHOSTATUS_OK;
            }
        }
        m_dmaAdapter->DmaOperations->FreeCommonBuffer(m_dmaAdapter, allocationBytes,
            block->logicalAddress, block->virtualAddress, kCacheEnabled);
    }
    ExFreePoolWithTag(block, ECHO_POOL_TAG);
    return error;
}

PPAGE_BLOCK COsSupport::FindBlockLocked(PPAGE_BLOCK candidate) const
{
    for (PLIST_ENTRY entry = m_blocks.Flink; entry != &m_blocks; entry = entry->Flink) {
        auto block = CONTAINING_RECORD(entry, ECHO_WDM_PAGE_BLOCK, entry);
        if (block == candidate)
            return block;
    }
    return nullptr;
}

ECHOSTATUS COsSupport::FreePhysPageBlock(DWORD originalBytes, PPAGE_BLOCK candidate)
{
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return ECHOSTATUS_INVALID_PARAM;
    ControlGuard guard(m_controlMutex);
    KIRQL oldIrql;
    KeAcquireSpinLock(&m_blockLock, &oldIrql);
    PPAGE_BLOCK block = FindBlockLocked(candidate);
    if (!block || block->requestedBytes != originalBytes) {
        KeReleaseSpinLock(&m_blockLock, oldIrql);
        return ECHOSTATUS_INVALID_PARAM;
    }
    RemoveEntryList(&block->entry);
    KeReleaseSpinLock(&m_blockLock, oldIrql);
    // MDL describes already-resident common-buffer pages: do not unlock pages
    // or unmap its original kernel address. User mappings belong to the caller.
    IoFreeMdl(block->mdl);
    m_dmaAdapter->DmaOperations->FreeCommonBuffer(m_dmaAdapter, block->allocatedBytes,
        block->logicalAddress, block->virtualAddress, kCacheEnabled);
    ExFreePoolWithTag(block, ECHO_POOL_TAG);
    return ECHOSTATUS_OK;
}

PVOID COsSupport::GetPageBlockVirtAddress(PPAGE_BLOCK candidate)
{
    if (KeGetCurrentIrql() > DISPATCH_LEVEL)
        return nullptr;
    KIRQL oldIrql;
    KeAcquireSpinLock(&m_blockLock, &oldIrql);
    PPAGE_BLOCK block = FindBlockLocked(candidate);
    PVOID address = block ? block->virtualAddress : nullptr;
    KeReleaseSpinLock(&m_blockLock, oldIrql);
    return address;
}

PMDL COsSupport::GetPageBlockMdl(PPAGE_BLOCK candidate)
{
    if (KeGetCurrentIrql() > DISPATCH_LEVEL)
        return nullptr;
    KIRQL oldIrql;
    KeAcquireSpinLock(&m_blockLock, &oldIrql);
    PPAGE_BLOCK block = FindBlockLocked(candidate);
    PMDL mdl = block ? block->mdl : nullptr;
    KeReleaseSpinLock(&m_blockLock, oldIrql);
    return mdl;
}

ULONG COsSupport::GetPageBlockByteCount(PPAGE_BLOCK candidate)
{
    if (KeGetCurrentIrql() > DISPATCH_LEVEL)
        return 0;
    KIRQL oldIrql;
    KeAcquireSpinLock(&m_blockLock, &oldIrql);
    PPAGE_BLOCK block = FindBlockLocked(candidate);
    ULONG bytes = block ? block->requestedBytes : 0;
    KeReleaseSpinLock(&m_blockLock, oldIrql);
    return bytes;
}

ECHOSTATUS COsSupport::GetPageBlockPhysSegment(PPAGE_BLOCK candidate, DWORD offset,
                                             PHYS_ADDR& deviceAddress, DWORD& length)
{
    deviceAddress = 0;
    length = 0;
    if (KeGetCurrentIrql() > DISPATCH_LEVEL)
        return ECHOSTATUS_INVALID_PARAM;
    KIRQL oldIrql;
    KeAcquireSpinLock(&m_blockLock, &oldIrql);
    PPAGE_BLOCK block = FindBlockLocked(candidate);
    uint32_t address32 = 0, remaining = 0;
    const bool valid = block && EchoDma::GetSegment32(
        static_cast<uint64_t>(block->logicalAddress.QuadPart), block->requestedBytes,
        offset, address32, remaining);
    deviceAddress = address32;
    length = remaining;
    KeReleaseSpinLock(&m_blockLock, oldIrql);
    return valid ? ECHOSTATUS_OK : ECHOSTATUS_INVALID_PARAM;
}

ECHOSTATUS COsSupport::OsGetSystemTime(PULONGLONG microseconds)
{
    if (!microseconds)
        return ECHOSTATUS_INVALID_PARAM;
    ULONG64 qpc;
    *microseconds = KeQueryInterruptTimePrecise(&qpc) / 10;
    return ECHOSTATUS_OK;
}

LONGLONG COsSupport::GetMidiInTimestamp()
{
    ULONGLONG microseconds = 0;
    OsGetSystemTime(&microseconds);
    return static_cast<LONGLONG>(microseconds);
}

ECHOSTATUS COsSupport::OsSnooze(DWORD microseconds)
{
    if (microseconds <= 50) {
        if (microseconds != 0)
            KeStallExecutionProcessor(microseconds);
        return ECHOSTATUS_OK;
    }
    // Firmware loading includes 2 ms and 1 s waits. Never busy-wait them in an
    // ISR/DPC. Firmware initialization and generic control operations run passive.
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return ECHOSTATUS_NOT_SUPPORTED;
    LARGE_INTEGER delay;
    delay.QuadPart = -static_cast<LONGLONG>(microseconds) * 10;
    const NTSTATUS status = KeDelayExecutionThread(KernelMode, FALSE, &delay);
    return NT_SUCCESS(status) ? ECHOSTATUS_OK : ECHOSTATUS_OPERATION_CANCELED;
}

void COsSupport::EchoErrorMsg(const char* message, const char* title)
{
    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EchoLayla: %s: %s\n",
               title ? title : "hardware", message ? message : "unspecified error");
}

PVOID COsSupport::operator new(size_t bytes)
{
    if (bytes > MAXULONG)
        return nullptr;
    PVOID memory = nullptr;
    OsAllocateNonPaged(static_cast<DWORD>(bytes), &memory);
    return memory;
}

VOID COsSupport::operator delete(PVOID memory)
{
    OsFreeNonPaged(memory);
}

// The generic CLineLevel hierarchy embeds polymorphic objects in its owner and
// still emits deleting-destructor thunks. Supply kernel deallocation symbols;
// never pull the user-mode C++ runtime into the image to resolve these thunks.
void __cdecl operator delete(void* memory) noexcept
{
    OsFreeNonPaged(memory);
}
void __cdecl operator delete(void* memory, size_t) noexcept
{
    OsFreeNonPaged(memory);
}
