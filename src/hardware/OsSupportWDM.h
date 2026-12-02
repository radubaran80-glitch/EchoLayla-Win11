// SPDX-License-Identifier: LGPL-2.1-or-later
// Windows 11 x64 OS adapter for Echo's public generic driver library.
// New implementation; this is not Echo's proprietary Windows driver source.
#pragma once

#if !defined(ECHO_WDM) || !defined(ECHO3G_FAMILY)
#error Build this adapter with ECHO_WDM and ECHO3G_FAMILY defined.
#endif
#if !defined(_AMD64_)
#error This adapter currently supports Windows x64 only.
#endif
#if defined(UNICODE) || defined(_UNICODE)
#error The existing Echo Console ABI requires single-byte TCHAR.
#endif

// Some upstream headers include OsSupport.h while DSP packing is active.
#pragma pack(push, 8)
#include <ntddk.h>
#include <windef.h>

typedef ULONG_PTR NUINT;
typedef LONG_PTR NINT;
typedef void** PPVOID;
typedef ULONG ECHOSTATUS;

// Historical name: this is a DEVICE LOGICAL DMA address, never a CPU PA.
typedef ULONG PHYS_ADDR, *PPHYS_ADDR;
struct ECHO_WDM_PAGE_BLOCK;
typedef ECHO_WDM_PAGE_BLOCK* PPAGE_BLOCK;

static_assert(sizeof(BOOL) == 4 && sizeof(DWORD) == 4 && sizeof(ECHOSTATUS) == 4,
              "Echo's Windows mixer ABI requires 32-bit fields");
static_assert(sizeof(TCHAR) == 1 && sizeof(NUINT) == sizeof(void*),
              "Echo Console strings and private cookies have distinct widths");

#ifndef CALLBACK
#define CALLBACK __stdcall
#endif
#define SWAP(value) (value) // x64 and the Echo DSP use little-endian words.
#define ECHO_POOL_TAG 'OHCE'
#define ECHO_ASSERT(expression) NT_ASSERT(expression)
#if DBG
#define ECHO_DEBUG
#define ECHO_DEBUGPRINTF(arguments) do { DbgPrint arguments; } while (0)
#define ECHO_DEBUGBREAK() NT_ASSERT(FALSE)
#else
#define ECHO_DEBUGPRINTF(arguments) do { } while (0)
#define ECHO_DEBUGBREAK() do { } while (0)
#endif

// WDK exposes these as functions on AMD64. Define macros so upstream's
// #ifndef fallbacks cannot replace them with unbarriered pointer accesses.
__forceinline ULONG EchoReadRegisterUlong(volatile ULONG* address)
{
    return READ_REGISTER_ULONG(address);
}
__forceinline void EchoWriteRegisterUlong(volatile ULONG* address, ULONG value)
{
    WRITE_REGISTER_ULONG(address, value);
}
#ifndef READ_REGISTER_ULONG
#define READ_REGISTER_ULONG(address) EchoReadRegisterUlong(address)
#endif
#ifndef WRITE_REGISTER_ULONG
#define WRITE_REGISTER_ULONG(address, value) EchoWriteRegisterUlong(address, value)
#endif

#define OsCopyMemory(destination, source, bytes) RtlCopyMemory(destination, source, bytes)
#define OsZeroMemory(destination, bytes) RtlZeroMemory(destination, bytes)
#define APPVERSION OsGetVersion()
#define APPREVISION OsGetRevision()
#define APPRELEASE OsGetRelease()
BYTE OsGetVersion();
BYTE OsGetRevision();
BYTE OsGetRelease();
void OsAllocateInit();
_IRQL_requires_max_(DISPATCH_LEVEL)
ECHOSTATUS OsAllocateNonPaged(SIZE_T bytes, PPVOID result);
_IRQL_requires_max_(DISPATCH_LEVEL)
ECHOSTATUS OsFreeNonPaged(PVOID memory);

class COsSupport {
public:
    COsSupport(WORD deviceId, WORD cardRevision);
    ~COsSupport();
    COsSupport(const COsSupport&) = delete;
    COsSupport& operator=(const COsSupport&) = delete;

    // Start before creating C3g. Stop/remove must quiesce hardware/ISRs/DPCs,
    // unmap user buffers, delete C3g and release every block before shutdown.
    _IRQL_requires_(PASSIVE_LEVEL)
    NTSTATUS InitializeDma(PDEVICE_OBJECT physicalDeviceObject,
                           ULONG maximumCommonBufferBytes = 256 * 1024);
    _IRQL_requires_(PASSIVE_LEVEL)
    NTSTATUS ShutdownDma(); // STATUS_DEVICE_BUSY leaves adapter intact.
    // Parent PnP layer sets true only after BAR mapping and false before
    // surprise-removal cleanup. It also synchronizes with ISR/DPC/control paths;
    // this flag alone cannot make concurrent MMIO safe.
    void SetHardwareAccessible(bool accessible)
    {
        InterlockedExchange(&m_hardwareAccessible, accessible ? 1 : 0);
    }
    bool IsHardwareAccessible() const
    {
        return InterlockedCompareExchange(&m_hardwareAccessible, 0, 0) != 0;
    }

    ECHOSTATUS OsGetSystemTime(PULONGLONG microseconds);
    ECHOSTATUS OsSnooze(DWORD microseconds);
    LONGLONG GetMidiInTimestamp();

    _IRQL_requires_(PASSIVE_LEVEL)
    ECHOSTATUS AllocPhysPageBlock(DWORD bytes, PPAGE_BLOCK& block);
    _IRQL_requires_(PASSIVE_LEVEL)
    ECHOSTATUS FreePhysPageBlock(DWORD originalBytes, PPAGE_BLOCK block);

    // Borrowed addresses/MDLs: caller holds block lifetime across use. These
    // accessors never dereference an unrecognized block handle. No user pointer
    // may be treated as a block handle by the driver's IOCTL layer.
    _IRQL_requires_max_(DISPATCH_LEVEL)
    PVOID GetPageBlockVirtAddress(PPAGE_BLOCK block);
    _IRQL_requires_max_(DISPATCH_LEVEL)
    PMDL GetPageBlockMdl(PPAGE_BLOCK block);
    _IRQL_requires_max_(DISPATCH_LEVEL)
    ULONG GetPageBlockByteCount(PPAGE_BLOCK block);
    _IRQL_requires_max_(DISPATCH_LEVEL)
    ECHOSTATUS GetPageBlockPhysSegment(PPAGE_BLOCK block, DWORD offset,
                                      PHYS_ADDR& deviceAddress, DWORD& length);

    void EchoErrorMsg(const char* message, const char* title);
    WORD GetDeviceId() const { return m_deviceId; }
    WORD GetCardRev() const { return m_cardRevision; }
    PVOID operator new(size_t bytes);
    VOID operator delete(PVOID memory);

private:
    PPAGE_BLOCK FindBlockLocked(PPAGE_BLOCK block) const;
    WORD m_deviceId;
    WORD m_cardRevision;
    KMUTEX m_controlMutex; // Does not raise IRQL, unlike FAST_MUTEX.
    KSPIN_LOCK m_blockLock;
    LIST_ENTRY m_blocks;
    PDMA_ADAPTER m_dmaAdapter;
    PDEVICE_OBJECT m_physicalDeviceObject;
    ULONG m_maximumCommonBufferBytes;
    mutable volatile LONG m_hardwareAccessible;
};
typedef COsSupport* PCOsSupport;
#pragma pack(pop)
