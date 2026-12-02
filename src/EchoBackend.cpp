// SPDX-License-Identifier: GPL-2.0-or-later
// Experimental Windows transport around Echo's LGPL generic hardware library.
#include <ntddk.h>
#include "EchoBackend.h"
#include <initguid.h>
#include <wdmguid.h>
#include "C3g.h"
#include "compat/EchoLegacyIoctl.h"

namespace {
constexpr ULONG Tag = 'BkLE';
class Guard {
    KMUTEX& mutex;
public:
    explicit Guard(KMUTEX& m) : mutex(m) { KeWaitForSingleObject(&mutex, Executive, KernelMode, FALSE, nullptr); }
    ~Guard() { KeReleaseMutex(&mutex, FALSE); }
};
NTSTATUS Status(ECHOSTATUS value) {
    switch (value) {
    case ECHOSTATUS_OK: return STATUS_SUCCESS;
    case ECHOSTATUS_NO_MEM: return STATUS_INSUFFICIENT_RESOURCES;
    case ECHOSTATUS_BUSY: return STATUS_DEVICE_BUSY;
    case ECHOSTATUS_DSP_TIMEOUT: return STATUS_IO_TIMEOUT;
    case ECHOSTATUS_NOT_SUPPORTED: return STATUS_NOT_SUPPORTED;
    default: return STATUS_DEVICE_NOT_READY;
    }
}
NTSTATUS QueryPciInterface(PDEVICE_OBJECT pdo, BUS_INTERFACE_STANDARD* bus) {
    KEVENT event;
    KeInitializeEvent(&event, NotificationEvent, FALSE);
    IO_STATUS_BLOCK result = {};
    PDEVICE_OBJECT target = IoGetAttachedDeviceReference(pdo);
    PIRP irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, target, nullptr, 0, nullptr, &event, &result);
    if (!irp) { ObDereferenceObject(target); return STATUS_INSUFFICIENT_RESOURCES; }
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    auto* stack = IoGetNextIrpStackLocation(irp);
    stack->MinorFunction = IRP_MN_QUERY_INTERFACE;
    stack->Parameters.QueryInterface.InterfaceType = &GUID_BUS_INTERFACE_STANDARD;
    stack->Parameters.QueryInterface.Size = sizeof(*bus);
    stack->Parameters.QueryInterface.Version = 1;
    stack->Parameters.QueryInterface.Interface = reinterpret_cast<PINTERFACE>(bus);
    NTSTATUS status = IoCallDriver(target, irp);
    if (status == STATUS_PENDING) { KeWaitForSingleObject(&event, Executive, KernelMode, FALSE, nullptr); status = result.Status; }
    ObDereferenceObject(target);
    return status;
}
}

struct EchoStream {
    EchoBackend* backend;
    bool capture;
    bool pipeOpen;
    USHORT bits;
    WORD pipe;
    ULONG rate;
    KSSTATE state;
    PPAGE_BLOCK block;
    ULONG requestedBytes;
    ULONG bytes;
    PDWORD counter;
    KSPIN_LOCK positionLock;
    // Protected by positionLock, never the PASSIVE_LEVEL control mutex in
    // GetPosition. Freeze polling BEFORE commands that reset the DMA counter.
    bool pollCounter;
    NTSTATUS positionStatus;
    ULONG lastCounter;
    ULONGLONG totalBytes;
};

// The DSP writes a little-endian 32-bit byte counter in coherent common-buffer
// RAM. This read is not MMIO and the comm page outlives every stream reference.
static void SamplePositionLocked(EchoStream* s) {
    if (!s->bytes || !s->counter) return;
    const ULONG raw = *reinterpret_cast<volatile ULONG*>(s->counter);
    KeMemoryBarrier();
    s->totalBytes += static_cast<ULONG>(raw - s->lastCounter);
    s->lastCounter = raw;
}
static void FreezePosition(EchoStream* s, bool unavailable = false) {
    KIRQL irql;
    KeAcquireSpinLock(&s->positionLock, &irql);
    if (s->pollCounter) SamplePositionLocked(s);
    s->pollCounter = false;
    if (unavailable) {
        s->positionStatus = STATUS_DEVICE_NOT_READY;
        s->state = KSSTATE_STOP;
    }
    KeReleaseSpinLock(&s->positionLock, irql);
}
static void PublishPosition(EchoStream* s, KSSTATE state, bool reset, bool finalSample) {
    KIRQL irql;
    KeAcquireSpinLock(&s->positionLock, &irql);
    if (reset) {
        s->lastCounter = 0;
        s->totalBytes = 0;
    } else if (finalSample) {
        // StopTransport acknowledged completion without resetting the counter.
        SamplePositionLocked(s);
    }
    s->state = state;
    s->pollCounter = state == KSSTATE_RUN;
    KeReleaseSpinLock(&s->positionLock, irql);
}

struct EchoBackend final : IAdapterPowerManagement {
    volatile LONG references;
    KMUTEX mutex;
    COsSupport* os;
    C3g* card;
    PVOID registers;
    ULONG registerBytes;
    BUS_INTERFACE_STANDARD bus;
    USHORT savedCommand;
    bool haveBus;
    bool busMasterDisabled;
    bool initialized;
    bool ready;
    bool removed;
    bool stopped;
    bool unsafeDma;
    bool faulted;
    ULONG sampleRate;
    EchoStream* streams[2];

    EchoBackend() : references(1), os(nullptr), card(nullptr), registers(nullptr), registerBytes(0),
        bus{}, savedCommand(0), haveBus(false), busMasterDisabled(false), initialized(false), ready(false),
        removed(false), stopped(false), unsafeDma(false), faulted(false), sampleRate(48000), streams{} { KeInitializeMutex(&mutex, 0); }
    static void* operator new(size_t size) { return ExAllocatePool2(POOL_FLAG_NON_PAGED, size, Tag); }
    static void operator delete(void* value) { if (value) ExFreePoolWithTag(value, Tag); }
    ~EchoBackend() {
        // A failed DSP stop AND failed PCI bus-master disable must never release
        // pages that the device could still write. Fail closed, retaining pages.
        if (!unsafeDma) {
            if (os) os->SetHardwareAccessible(false);
            delete card;
            if (os) { os->ShutdownDma(); delete os; }
            if (registers) MmUnmapIoSpace(registers, registerBytes);
        }
        if (haveBus) bus.InterfaceDereference(bus.Context);
    }
    STDMETHODIMP QueryInterface(REFIID id, PVOID* object) override {
        if (!object) return STATUS_INVALID_PARAMETER;
        *object = nullptr;
        if (IsEqualGUID(id, IID_IUnknown) || IsEqualGUID(id, IID_IAdapterPowerManagement)) {
            *object = static_cast<IAdapterPowerManagement*>(this); AddRef(); return STATUS_SUCCESS;
        }
        return STATUS_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&references); }
    STDMETHODIMP_(ULONG) Release() override { LONG n = InterlockedDecrement(&references); if (!n) delete this; return n; }
    bool SetBusMaster(bool enable) {
        if (!haveBus || removed) return false;
        USHORT command = 0;
        if (bus.GetBusData(bus.Context, PCI_WHICHSPACE_CONFIG, &command, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(command)) != sizeof(command)) return false;
        if (command == 0xffff) return false;
        command = enable ? static_cast<USHORT>(command | PCI_ENABLE_BUS_MASTER) : static_cast<USHORT>(command & ~PCI_ENABLE_BUS_MASTER);
        if (bus.SetBusData(bus.Context, PCI_WHICHSPACE_CONFIG, &command, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(command)) != sizeof(command)) return false;
        USHORT verified = 0xffff;
        if (bus.GetBusData(bus.Context, PCI_WHICHSPACE_CONFIG, &verified, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(verified)) != sizeof(verified)) return false;
        bool ok = verified != 0xffff && ((verified & PCI_ENABLE_BUS_MASTER) != 0) == enable;
        if (ok) busMasterDisabled = !enable;
        return ok;
    }
    void Fault() {
        ready = false;
        faulted = true; // only a new PnP start may recover a transport failure
        for (auto* stream : streams) if (stream) FreezePosition(stream, true);
        // Configuration through the PCI bus interface, never raw config ports.
        if (!SetBusMaster(false)) unsafeDma = true;
        if (os) os->SetHardwareAccessible(false);
    }
    void Quiesce(bool surprise) {
        ready = false;
        // This also synchronizes with an in-flight GetPosition before closing
        // any DSP pipes or changing their shared communication-page counters.
        for (auto* stream : streams) if (stream) FreezePosition(stream, true);
        if (surprise) {
            removed = true;
            if (os) os->SetHardwareAccessible(false);
            return; // PDO/bus owns removal; absolutely no MMIO/config access.
        }
        if (card && initialized && os->IsHardwareAccessible()) {
            bool success = true;
            for (auto* stream : streams) {
                if (!stream || !stream->pipeOpen) continue;
                ECHOGALS_CLOSEAUDIOPARAMETERS close = { stream->pipe };
                if (card->CloseAudio(&close) != ECHOSTATUS_OK) {
                    success = false;
                    break;
                }
                stream->pipeOpen = false;
            }
            if (success && card->GoComatose() != ECHOSTATUS_OK) success = false;
            const bool disabled = SetBusMaster(false);
            // GoComatose only submits a vector. Even when audio Reset succeeded,
            // it does not prove that the DSP stopped all comm-page DMA. Require
            // confirmed bus-master disable before freeing shared DMA resources.
            unsafeDma = unsafeDma || !disabled;
            if (!success || !disabled) faulted = true;
        }
        if (os) os->SetHardwareAccessible(false);
    }
    STDMETHODIMP_(void) PowerChangeState(POWER_STATE power) override {
        if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;
        Guard lock(mutex);
        if (stopped || removed || !initialized || faulted) return;
        if (power.DeviceState != PowerDeviceD0) { Quiesce(false); return; }
        if (ready) return;
        if (unsafeDma) return;
        if (!SetBusMaster(true)) { Fault(); return; }
        os->SetHardwareAccessible(true);
        if (card->WakeUp() != ECHOSTATUS_OK || card->SetInputClock(ECHO_CLOCK_INTERNAL) != ECHOSTATUS_OK ||
            card->SetAudioSampleRate(sampleRate) != ECHOSTATUS_OK) { Fault(); return; }
        // Old streams were closed in D3. The application must reopen them.
        ready = true;
    }
    STDMETHODIMP_(NTSTATUS) QueryPowerChangeState(POWER_STATE) override { return STATUS_SUCCESS; }
    STDMETHODIMP_(NTSTATUS) QueryDeviceCapabilities(PDEVICE_CAPABILITIES caps) override {
        return caps ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
    }
};

NTSTATUS EchoCreateBackend(PDEVICE_OBJECT fdo, PRESOURCELIST resources, EchoBackend** output) {
    if (!output || !resources || KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_PARAMETER;
    *output = nullptr;
    auto* backend = new EchoBackend;
    if (!backend) return STATUS_INSUFFICIENT_RESOURCES;
    PDEVICE_OBJECT pdo = nullptr;
    NTSTATUS status = PcGetPhysicalDeviceObject(fdo, &pdo);
    if (NT_SUCCESS(status)) status = QueryPciInterface(pdo, &backend->bus);
    PCI_COMMON_CONFIG pci = {};
    if (NT_SUCCESS(status)) {
        backend->haveBus = backend->bus.InterfaceDereference != nullptr;
        if (!backend->bus.GetBusData || !backend->bus.SetBusData || !backend->bus.InterfaceDereference ||
            backend->bus.GetBusData(backend->bus.Context, PCI_WHICHSPACE_CONFIG, &pci, 0, PCI_COMMON_HDR_LENGTH) != PCI_COMMON_HDR_LENGTH ||
            pci.VendorID != 0x1057 || pci.DeviceID != 0x3410 || pci.u.type0.SubVendorID != 0xecc0 || pci.u.type0.SubSystemID != 0x0100)
            status = STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    if (NT_SUCCESS(status)) {
        backend->savedCommand = pci.Command;
        auto* memory = resources->FindTranslatedMemory(0);
        if (!memory || memory->u.Memory.Length < 32) status = STATUS_DEVICE_CONFIGURATION_ERROR;
        else {
            backend->registerBytes = memory->u.Memory.Length;
            backend->registers = MmMapIoSpaceEx(memory->u.Memory.Start, memory->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
            if (!backend->registers) status = STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    if (NT_SUCCESS(status)) {
        backend->os = new COsSupport(pci.DeviceID, pci.RevisionID);
        status = backend->os ? backend->os->InitializeDma(pdo) : STATUS_INSUFFICIENT_RESOURCES;
    }
    if (NT_SUCCESS(status)) {
        if (!backend->SetBusMaster(true)) status = STATUS_DEVICE_CONFIGURATION_ERROR;
        else {
            backend->os->SetHardwareAccessible(true);
            backend->card = new C3g(backend->os);
            if (!backend->card) status = STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    if (NT_SUCCESS(status)) status = Status(backend->card->AssignResources(backend->registers, "Echo Layla 3G"));
    if (NT_SUCCESS(status)) status = Status(backend->card->InitHw());
    if (NT_SUCCESS(status)) {
        backend->initialized = true;
        DWORD original = 0, current = 0;
        backend->card->Get3gBoxType(&original, &current);
        if (current != LAYLA3G) status = STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    if (NT_SUCCESS(status)) status = Status(backend->card->ClearFlags(ECHOGALS_FLAG_SYNCH_WAVE | ECHOGALS_FLAG_SAMPLE_RATE_LOCKED));
    if (NT_SUCCESS(status)) status = Status(backend->card->SetInputClock(ECHO_CLOCK_INTERNAL));
    if (NT_SUCCESS(status)) status = Status(backend->card->SetAudioSampleRate(48000));
    if (!NT_SUCCESS(status)) {
        if (backend->os && backend->os->IsHardwareAccessible()) backend->Fault();
        backend->Release(); return status;
    }
    backend->ready = true;
    *output = backend;
    return STATUS_SUCCESS;
}
void EchoShutdownBackend(EchoBackend* backend, bool surprise) {
    if (!backend) return;
    Guard lock(backend->mutex);
    backend->Quiesce(surprise);
    backend->stopped = true;
}
PUNKNOWN EchoBackendUnknown(EchoBackend* b) { return static_cast<IAdapterPowerManagement*>(b); }
void EchoBackendAddRef(EchoBackend* b) { if (b) b->AddRef(); }
void EchoBackendRelease(EchoBackend* b) { if (b) b->Release(); }

struct Control { EchoBackend* backend; EchoLegacyHandleContext mixer; bool cleaned; };
NTSTATUS EchoControlCreate(EchoBackend* b, void** output) {
    if (!b || !output || KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_PARAMETER;
    *output = nullptr;
    Guard lock(b->mutex);
    if (!b->ready) return STATUS_DEVICE_NOT_READY;
    auto* c = static_cast<Control*>(ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(Control), Tag));
    if (!c) return STATUS_INSUFFICIENT_RESOURCES;
    c->backend = b; b->AddRef(); *output = c;
    return STATUS_SUCCESS;
}
void EchoControlCleanup(void* context) {
    auto* c = static_cast<Control*>(context);
    if (!c) return;
    Guard lock(c->backend->mutex);
    if (c->cleaned) return;
    EchoLegacyClose(c->backend->card, &c->mixer); // list removal only, no MMIO.
    c->cleaned = true;
}
void EchoControlClose(void* context) {
    auto* c = static_cast<Control*>(context);
    if (!c) return;
    EchoControlCleanup(c);
    c->backend->Release(); ExFreePoolWithTag(c, Tag);
}
NTSTATUS EchoControlIoctl(void* context, ULONG code, void* buffer, ULONG inBytes, ULONG outBytes, ULONG_PTR* returned) {
    if (!context || !returned || KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_PARAMETER;
    *returned = 0;
    auto* c = static_cast<Control*>(context);
    auto* b = c->backend;
    Guard lock(b->mutex);
    if (c->cleaned || !b->ready) return STATUS_DEVICE_NOT_READY;
    if ((b->streams[0] || b->streams[1]) && code == EchoLegacyAbi::MixerMulti && buffer && inBytes >= 4) {
        auto* multi = static_cast<PMIXER_MULTI_FUNCTION>(buffer);
        if (!EchoLegacyAbi::ValidMixerEnvelope(inBytes, outBytes, multi->iCount)) return STATUS_INVALID_BUFFER_SIZE;
        for (INT32 i = 0; i < multi->iCount; ++i) switch (multi->MixerFunction[i].iFunction) {
        case MXF_SET_INPUT_CLOCK: case MXF_SET_OUTPUT_CLOCK: case MXF_SET_DIGITAL_MODE:
        case MXF_SET_FLAGS: case MXF_CLEAR_FLAGS: case MXF_SET_SAMPLERATE_LOCK: case MXF_SET_PROF_SPDIF:
            return STATUS_DEVICE_BUSY;
        }
    }
    return EchoLegacyDispatch(b->card, &c->mixer, code, buffer, inBytes, outBytes, returned);
}

NTSTATUS EchoOpenStream(EchoBackend* b, bool capture, ULONG rate, USHORT bits, USHORT channels, EchoStream** output) {
    if (!b || !output || KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_PARAMETER;
    *output = nullptr;
    if (channels != 2 || (rate != 44100 && rate != 48000) || (bits != 16 && bits != 32)) return STATUS_NO_MATCH;
    Guard lock(b->mutex);
    if (!b->ready) return STATUS_DEVICE_NOT_READY;
    if (b->streams[capture ? 1 : 0]) return STATUS_DEVICE_BUSY;
    if ((b->streams[0] || b->streams[1]) && rate != b->sampleRate) return STATUS_DEVICE_BUSY;
    auto* s = static_cast<EchoStream*>(ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(EchoStream), Tag));
    if (!s) return STATUS_INSUFFICIENT_RESOURCES;
    s->backend = b; s->capture = capture; s->rate = rate; s->bits = bits;
    KeInitializeSpinLock(&s->positionLock);
    // Both directions share a clock. Do not send a redundant rate-change
    // command while the other direction is transporting audio.
    NTSTATUS status = STATUS_SUCCESS;
    if (!b->streams[0] && !b->streams[1])
        status = Status(b->card->SetAudioSampleRate(rate));
    ECHOGALS_OPENAUDIOPARAMETERS open = {};
    open.Pipe.nPipe = 0; open.Pipe.bIsInput = capture; open.Pipe.wInterleave = channels; open.bIsCyclic = TRUE;
    if (NT_SUCCESS(status)) {
        const ECHOSTATUS opened = b->card->OpenAudio(&open, &s->pipe, FALSE);
        status = Status(opened);
        // OpenAudio allocates its descriptor ring and records pipe ownership
        // before its initial Reset. On a transport error those resources remain
        // card-owned even though no usable stream can be published here.
        if (opened != ECHOSTATUS_OK && opened != ECHOSTATUS_NO_MEM) b->Fault();
    }
    if (NT_SUCCESS(status)) {
        s->pipeOpen = true;
        ECHOGALS_AUDIOFORMAT format = {channels, bits, 0, 0};
        status = Status(b->card->SetAudioFormat(s->pipe, &format));
    }
    if (NT_SUCCESS(status)) status = Status(b->card->GetAudioPositionPtr(s->pipe, s->counter));
    if (NT_SUCCESS(status) && (!s->counter ||
            (reinterpret_cast<ULONG_PTR>(s->counter) & (sizeof(ULONG) - 1))))
        status = STATUS_DEVICE_CONFIGURATION_ERROR;
    if (!NT_SUCCESS(status)) {
        if (s->pipeOpen) { ECHOGALS_CLOSEAUDIOPARAMETERS close = {s->pipe}; if (b->card->CloseAudio(&close) != ECHOSTATUS_OK) b->Fault(); }
        ExFreePoolWithTag(s, Tag); return status;
    }
    b->sampleRate = rate; b->streams[capture ? 1 : 0] = s; b->AddRef(); *output = s;
    return STATUS_SUCCESS;
}

static void FreeBufferLocked(EchoStream* s) {
    auto* b = s->backend;
    if (!s->block) return;
    // GetPosition must not observe the DSP counter being reset underneath it.
    FreezePosition(s);
    if (s->pipeOpen && b->os->IsHardwareAccessible()) {
        if (b->card->Reset(s->pipe) != ECHOSTATUS_OK) b->Fault();
        if (b->os->IsHardwareAccessible()) {
            auto* duck = b->card->GetDaffyDuck(s->pipe);
            if (duck) duck->Reset();
        }
    }
    KIRQL irql; KeAcquireSpinLock(&s->positionLock, &irql);
    s->bytes = 0; s->state = KSSTATE_STOP;
    s->lastCounter = 0; s->totalBytes = 0;
    KeReleaseSpinLock(&s->positionLock, irql);
    if (!b->unsafeDma) b->os->FreePhysPageBlock(s->requestedBytes, s->block);
    s->block = nullptr; s->requestedBytes = 0;
}
void EchoFreeBuffer(EchoStream* s) {
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (s) { Guard lock(s->backend->mutex); FreeBufferLocked(s); }
}
void EchoCloseStream(EchoStream* s) {
    if (!s) return;
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    auto* b = s->backend;
    {
        Guard lock(b->mutex);
        FreezePosition(s, true);
        FreeBufferLocked(s);
        if (s->pipeOpen && b->os->IsHardwareAccessible()) {
            ECHOGALS_CLOSEAUDIOPARAMETERS close = {s->pipe};
            if (b->card->CloseAudio(&close) != ECHOSTATUS_OK) b->Fault();
            else s->pipeOpen = false;
        }
        b->streams[s->capture ? 1 : 0] = nullptr;
    }
    ExFreePoolWithTag(s, Tag); b->Release();
}
NTSTATUS EchoAllocateBuffer(EchoStream* s, ULONG requested, PMDL* mdl, ULONG* actual, MEMORY_CACHING_TYPE* cache) {
    if (!s || !mdl || !actual || !cache || KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_PARAMETER;
    *mdl = nullptr; *actual = 0; *cache = MmCached;
    auto* b = s->backend; Guard lock(b->mutex);
    if (!b->ready || !s->pipeOpen) return STATUS_DEVICE_NOT_READY;
    const ULONG frameBytes = s->bits / 8 * 2;
    if (s->block || requested < frameBytes || requested > 256 * 1024) return STATUS_INVALID_PARAMETER;
    const ULONG alignedBytes = (requested + frameBytes - 1) / frameBytes * frameBytes;
    NTSTATUS status = Status(b->os->AllocPhysPageBlock(alignedBytes, s->block));
    if (!NT_SUCCESS(status)) return status;
    s->requestedBytes = alignedBytes;
    ULONG bytes = b->os->GetPageBlockByteCount(s->block);
    PHYS_ADDR address = 0; DWORD segment = 0;
    status = Status(b->os->GetPageBlockPhysSegment(s->block, 0, address, segment));
    auto* duck = b->card->GetDaffyDuck(s->pipe);
    if (NT_SUCCESS(status) && (!duck || segment < bytes || bytes < requested ||
            bytes > 256 * 1024 || bytes % frameBytes)) status = STATUS_DEVICE_CONFIGURATION_ERROR;
    if (NT_SUCCESS(status)) {
        duck->Reset(); DWORD freeEntries = 0;
        status = Status(duck->AddMapping(address, bytes, 0, 0, freeEntries));
        if (NT_SUCCESS(status)) duck->Wrap();
    }
    if (!NT_SUCCESS(status)) { FreeBufferLocked(s); return status; }
    PMDL allocationMdl = b->os->GetPageBlockMdl(s->block);
    if (!allocationMdl) { FreeBufferLocked(s); return STATUS_DEVICE_CONFIGURATION_ERROR; }
    KIRQL irql;
    KeAcquireSpinLock(&s->positionLock, &irql);
    s->bytes = bytes; s->lastCounter = 0; s->totalBytes = 0;
    s->pollCounter = false;
    KeReleaseSpinLock(&s->positionLock, irql);
    *mdl = allocationMdl; *actual = bytes;
    return STATUS_SUCCESS;
}
NTSTATUS EchoSetState(EchoStream* s, KSSTATE state) {
    if (!s || KeGetCurrentIrql() != PASSIVE_LEVEL || state < KSSTATE_STOP || state > KSSTATE_RUN) return STATUS_INVALID_PARAMETER;
    auto* b = s->backend; Guard lock(b->mutex);
    if (!b->ready || !s->pipeOpen) {
        // Shutdown has already stopped/disabled transport and invalidated this
        // stream. STOP remains a valid idempotent teardown operation.
        if (state == KSSTATE_STOP) { FreezePosition(s, true); return STATUS_SUCCESS; }
        return STATUS_DEVICE_NOT_READY;
    }
    if (state == s->state) return STATUS_SUCCESS;
    if ((state == KSSTATE_PAUSE || state == KSSTATE_RUN) && !s->block) return STATUS_INVALID_DEVICE_STATE;
    const KSSTATE previous = s->state;
    FreezePosition(s);
    ECHOSTATUS result = ECHOSTATUS_OK;
    if (state == KSSTATE_RUN) result = b->card->Start(s->pipe);
    else if (state == KSSTATE_STOP) result = b->card->Reset(s->pipe);
    else if (previous == KSSTATE_RUN) result = b->card->Stop(s->pipe);
    if (result != ECHOSTATUS_OK) { b->Fault(); return Status(result); }
    PublishPosition(s, state, state == KSSTATE_STOP,
        previous == KSSTATE_RUN && state != KSSTATE_STOP && state != KSSTATE_RUN);
    return STATUS_SUCCESS;
}
NTSTATUS EchoGetPosition(EchoStream* s, KSAUDIO_POSITION* position) {
    if (!s || !position || KeGetCurrentIrql() > DISPATCH_LEVEL) return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(position, sizeof(*position));
    KIRQL irql; KeAcquireSpinLock(&s->positionLock, &irql);
    const NTSTATUS status = s->positionStatus;
    if (NT_SUCCESS(status)) {
        if (s->pollCounter) SamplePositionLocked(s);
        if (s->bytes) position->PlayOffset = position->WriteOffset = s->totalBytes % s->bytes;
    }
    KeReleaseSpinLock(&s->positionLock, irql);
    return status;
}
void EchoGetHardwareLatency(EchoStream*, KSRTAUDIO_HWLATENCY* latency) {
    if (!latency) return;
    // Echo C3g.cpp documents 45 samples total at 44.1/48k. Hardware split and
    // host bridge delay are not measured; leave these fields unknown/zero.
    RtlZeroMemory(latency, sizeof(*latency));
}
