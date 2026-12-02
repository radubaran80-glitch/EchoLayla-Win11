// SPDX-License-Identifier: GPL-2.0-or-later
// PortCls entry points for the experimental Echo Layla 3G driver.
#include <ntddk.h>
#include <portcls.h>
#include "../EchoBackend.h"
#include "../compat/EchoLegacyIoctl.h"

namespace {
enum PortIndex : ULONG { RenderWave, RenderTopology, CaptureWave, CaptureTopology, PortCount };
wchar_t PortNames[PortCount][32] = {
    L"WaveRender", L"TopologyRender", L"WaveCapture", L"TopologyCapture"
};

struct Subdevice {
    PPORT Port;
    PUNREGISTERSUBDEVICE Unregister;
    bool Registered;
};

// PcAddAdapterDevice reserves the first PORT_CLASS_DEVICE_EXTENSION_SIZE bytes.
// IoCreateDevice zero-initializes the appended extension. PnP serializes Start,
// Stop and Remove; the global lock only protects the backend borrowed by Create.
struct Extension {
    EchoBackend* Backend;
    bool Started;
    bool PowerRegistered;
    bool RenderConnected;
    bool CaptureConnected;
    Subdevice Ports[PortCount];
    PUNREGISTERPHYSICALCONNECTION UnregisterConnection;
    UNICODE_STRING ControlLink;
};
KSPIN_LOCK BackendLock;
char ControlFileMarker;

Extension* GetExtension(PDEVICE_OBJECT fdo)
{
    return reinterpret_cast<Extension*>(
        static_cast<UCHAR*>(fdo->DeviceExtension) + PORT_CLASS_DEVICE_EXTENSION_SIZE);
}

void LogCleanupFailure(PCSTR operation, NTSTATUS status)
{
    if (!NT_SUCCESS(status)) {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
            "EchoLayla: %s cleanup returned 0x%08lx\n", operation, status);
    }
}

// Never access the extension after PcDispatchIrp forwards REMOVE_DEVICE.
// Surviving stream/control objects own backend references. Shutdown makes that
// backend unavailable before PnP relinquishes its hardware resources.
void StopDevice(PDEVICE_OBJECT fdo, bool surpriseRemoval)
{
    PAGED_CODE();
    auto* extension = GetExtension(fdo);
    KIRQL oldIrql;
    KeAcquireSpinLock(&BackendLock, &oldIrql);
    EchoBackend* backend = extension->Backend;
    extension->Started = false;
    extension->Backend = nullptr;
    KeReleaseSpinLock(&BackendLock, oldIrql);

    if (extension->ControlLink.Buffer) {
        LogCleanupFailure("disable console interface",
            IoSetDeviceInterfaceState(&extension->ControlLink, FALSE));
        RtlFreeUnicodeString(&extension->ControlLink);
        RtlZeroMemory(&extension->ControlLink, sizeof(extension->ControlLink));
    }
    if (extension->PowerRegistered) {
        LogCleanupFailure("unregister power", PcUnregisterAdapterPowerManagement(fdo));
        extension->PowerRegistered = false;
    }
    if (backend) EchoShutdownBackend(backend, surpriseRemoval);

    auto* ports = extension->Ports;
    if (extension->RenderConnected) {
        LogCleanupFailure("unregister render connection",
            extension->UnregisterConnection->UnregisterPhysicalConnection(
                fdo, ports[RenderWave].Port, 1, ports[RenderTopology].Port, 0));
        extension->RenderConnected = false;
    }
    if (extension->CaptureConnected) {
        LogCleanupFailure("unregister capture connection",
            extension->UnregisterConnection->UnregisterPhysicalConnection(
                fdo, ports[CaptureTopology].Port, 1, ports[CaptureWave].Port, 1));
        extension->CaptureConnected = false;
    }
    for (ULONG count = PortCount; count != 0; --count) {
        auto& subdevice = ports[count - 1];
        if (subdevice.Registered) {
            LogCleanupFailure("unregister subdevice",
                subdevice.Unregister->UnregisterSubdevice(fdo, subdevice.Port));
            subdevice.Registered = false;
        }
        if (subdevice.Unregister) {
            subdevice.Unregister->Release();
            subdevice.Unregister = nullptr;
        }
        if (subdevice.Port) {
            subdevice.Port->Release();
            subdevice.Port = nullptr;
        }
    }
    if (extension->UnregisterConnection) {
        extension->UnregisterConnection->Release();
        extension->UnregisterConnection = nullptr;
    }
    if (backend) EchoBackendRelease(backend);
}

NTSTATUS InstallSubdevice(PDEVICE_OBJECT fdo, PIRP irp, PRESOURCELIST resources,
                         PortIndex index)
{
    PAGED_CODE();
    auto* extension = GetExtension(fdo);
    auto& subdevice = extension->Ports[index];
    const bool topology = index == RenderTopology || index == CaptureTopology;
    const bool capture = index == CaptureWave || index == CaptureTopology;
    NTSTATUS status = PcNewPort(&subdevice.Port,
        topology ? CLSID_PortTopology : CLSID_PortWaveRT);
    if (!NT_SUCCESS(status)) return status;

    // Acquire rollback interfaces before making any externally visible change.
    status = subdevice.Port->QueryInterface(IID_IUnregisterSubdevice,
        reinterpret_cast<void**>(&subdevice.Unregister));
    if (!NT_SUCCESS(status)) return status;
    if (index == RenderTopology) {
        status = subdevice.Port->QueryInterface(IID_IUnregisterPhysicalConnection,
            reinterpret_cast<void**>(&extension->UnregisterConnection));
        if (!NT_SUCCESS(status)) return status;
    }
    PUNKNOWN miniport = nullptr;
    status = topology ? EchoCreateTopologyMiniport(extension->Backend, capture, &miniport)
                      : EchoCreateWaveMiniport(extension->Backend, capture, &miniport);
    if (!NT_SUCCESS(status)) return status;
    status = subdevice.Port->Init(fdo, irp, miniport,
        EchoBackendUnknown(extension->Backend), resources);
    miniport->Release();
    if (!NT_SUCCESS(status)) return status;
    status = PcRegisterSubdevice(fdo, PortNames[index], subdevice.Port);
    if (NT_SUCCESS(status)) subdevice.Registered = true;
    return status;
}

NTSTATUS StartDevice(PDEVICE_OBJECT fdo, PIRP irp, PRESOURCELIST resources)
{
    PAGED_CODE();
    auto* extension = GetExtension(fdo);
    if (extension->Backend) return STATUS_INVALID_DEVICE_STATE;
    EchoBackend* backend = nullptr;
    NTSTATUS status = EchoCreateBackend(fdo, resources, &backend);
    if (!NT_SUCCESS(status)) return status;
    KIRQL oldIrql;
    KeAcquireSpinLock(&BackendLock, &oldIrql);
    extension->Backend = backend; // initial owning reference, not yet published
    KeReleaseSpinLock(&BackendLock, oldIrql);

    status = PcRegisterAdapterPowerManagement(EchoBackendUnknown(backend), fdo);
    if (NT_SUCCESS(status)) extension->PowerRegistered = true;
    for (ULONG index = 0; NT_SUCCESS(status) && index != PortCount; ++index)
        status = InstallSubdevice(fdo, irp, resources, static_cast<PortIndex>(index));

    if (NT_SUCCESS(status)) {
        status = PcRegisterPhysicalConnection(fdo,
            extension->Ports[RenderWave].Port, 1,
            extension->Ports[RenderTopology].Port, 0);
        if (NT_SUCCESS(status)) extension->RenderConnected = true;
    }
    if (NT_SUCCESS(status)) {
        status = PcRegisterPhysicalConnection(fdo,
            extension->Ports[CaptureTopology].Port, 1,
            extension->Ports[CaptureWave].Port, 1);
        if (NT_SUCCESS(status)) extension->CaptureConnected = true;
    }
    if (NT_SUCCESS(status)) {
        PDEVICE_OBJECT pdo = nullptr; // borrowed from PortCls, not referenced
        status = PcGetPhysicalDeviceObject(fdo, &pdo);
        if (NT_SUCCESS(status)) {
            UNICODE_STRING reference = RTL_CONSTANT_STRING(L"EchoLegacy");
            status = IoRegisterDeviceInterface(pdo, &GUID_ECHO_LEGACY_CONTROL,
                &reference, &extension->ControlLink);
        }
    }
    if (NT_SUCCESS(status)) {
        KeAcquireSpinLock(&BackendLock, &oldIrql);
        extension->Started = true;
        KeReleaseSpinLock(&BackendLock, oldIrql);
        status = IoSetDeviceInterfaceState(&extension->ControlLink, TRUE);
    }
    if (!NT_SUCCESS(status)) StopDevice(fdo, false);
    return status;
}

NTSTATUS AddDevice(PDRIVER_OBJECT driver, PDEVICE_OBJECT pdo)
{
    PAGED_CODE();
    return PcAddAdapterDevice(driver, pdo, StartDevice, PortCount,
        PORT_CLASS_DEVICE_EXTENSION_SIZE + sizeof(Extension));
}

NTSTATUS CompletePrivateIrp(PIRP irp, NTSTATUS status, ULONG_PTR information = 0)
{
    irp->IoStatus.Status = status;
    irp->IoStatus.Information = information;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return status;
}

bool IsControlCreate(PFILE_OBJECT file)
{
    if (!file || file->RelatedFileObject) return false;
    const UNICODE_STRING name = RTL_CONSTANT_STRING(L"\\EchoLegacy");
    // IoRegisterDeviceInterface's reference string is delivered in FileName.
    // Do not match arbitrary suffixes: KS pin names and subdevices go to PortCls.
    return RtlEqualUnicodeString(&file->FileName, &name, TRUE) != FALSE;
}

NTSTATUS Dispatch(PDEVICE_OBJECT fdo, PIRP irp)
{
    auto* stack = IoGetCurrentIrpStackLocation(irp);
    if (stack->MajorFunction == IRP_MJ_PNP) {
        switch (stack->MinorFunction) {
        case IRP_MN_STOP_DEVICE:
        case IRP_MN_REMOVE_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            StopDevice(fdo, stack->MinorFunction == IRP_MN_SURPRISE_REMOVAL);
            break;
        default: break;
        }
        return PcDispatchIrp(fdo, irp);
    }

    auto* file = stack->FileObject;
    if (stack->MajorFunction == IRP_MJ_CREATE && IsControlCreate(file)) {
        if (KeGetCurrentIrql() != PASSIVE_LEVEL)
            return CompletePrivateIrp(irp, STATUS_INVALID_DEVICE_STATE);
        if (file->FsContext || file->FsContext2)
            return CompletePrivateIrp(irp, STATUS_INVALID_PARAMETER);
        auto* extension = GetExtension(fdo);
        KIRQL oldIrql;
        KeAcquireSpinLock(&BackendLock, &oldIrql);
        EchoBackend* backend = extension->Started ? extension->Backend : nullptr;
        if (backend) EchoBackendAddRef(backend);
        KeReleaseSpinLock(&BackendLock, oldIrql);
        if (!backend) return CompletePrivateIrp(irp, STATUS_DEVICE_NOT_READY);
        void* context = nullptr;
        const NTSTATUS status = EchoControlCreate(backend, &context);
        EchoBackendRelease(backend);
        if (NT_SUCCESS(status)) {
            file->FsContext = context;
            file->FsContext2 = &ControlFileMarker;
        }
        return CompletePrivateIrp(irp, status, NT_SUCCESS(status) ? FILE_OPENED : 0);
    }

    if (!file || file->FsContext2 != &ControlFileMarker)
        return PcDispatchIrp(fdo, irp);
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return CompletePrivateIrp(irp, STATUS_INVALID_DEVICE_STATE);

    switch (stack->MajorFunction) {
    case IRP_MJ_CLEANUP:
        EchoControlCleanup(file->FsContext);
        return CompletePrivateIrp(irp, STATUS_SUCCESS);
    case IRP_MJ_CLOSE:
        EchoControlClose(file->FsContext);
        file->FsContext = nullptr;
        file->FsContext2 = nullptr;
        return CompletePrivateIrp(irp, STATUS_SUCCESS);
    case IRP_MJ_DEVICE_CONTROL: {
        const auto& ioctl = stack->Parameters.DeviceIoControl;
        if (METHOD_FROM_CTL_CODE(ioctl.IoControlCode) != METHOD_BUFFERED)
            return CompletePrivateIrp(irp, STATUS_INVALID_DEVICE_REQUEST);
        ULONG_PTR returned = 0;
        const NTSTATUS status = EchoControlIoctl(file->FsContext,
            ioctl.IoControlCode, irp->AssociatedIrp.SystemBuffer,
            ioctl.InputBufferLength, ioctl.OutputBufferLength, &returned);
        // The backend owns ABI sizing, but never let a bad count disclose pool.
        if (returned > ioctl.OutputBufferLength)
            return CompletePrivateIrp(irp, STATUS_INTERNAL_ERROR);
        return CompletePrivateIrp(irp, status, returned);
    }
    default:
        return CompletePrivateIrp(irp, STATUS_INVALID_DEVICE_REQUEST);
    }
}
} // namespace

extern "C" DRIVER_INITIALIZE DriverEntry;
extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registryPath)
{
    KeInitializeSpinLock(&BackendLock);
    const NTSTATUS status = PcInitializeAdapterDriver(driver, registryPath, AddDevice);
    if (!NT_SUCCESS(status)) return status;
    // Preserve PortCls's power, system-control and unload implementation. Only
    // routes needed for the distinct console file namespace are interposed.
    driver->MajorFunction[IRP_MJ_PNP] = Dispatch;
    driver->MajorFunction[IRP_MJ_CREATE] = Dispatch;
    driver->MajorFunction[IRP_MJ_CLEANUP] = Dispatch;
    driver->MajorFunction[IRP_MJ_CLOSE] = Dispatch;
    driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = Dispatch;
    driver->MajorFunction[IRP_MJ_READ] = Dispatch;
    driver->MajorFunction[IRP_MJ_WRITE] = Dispatch;
    driver->MajorFunction[IRP_MJ_FLUSH_BUFFERS] = Dispatch;
    return STATUS_SUCCESS;
}
