# PortCls lifecycle

`Driver.cpp` provides `DriverEntry`, `AddDevice`, `StartDevice` and the dispatch
interposition needed by the original Console's separate control namespace.

The FDO extension is appended after `PORT_CLASS_DEVICE_EXTENSION_SIZE`; the
PortCls-owned prefix is never overwritten. The four registered subdevice names
are `WaveRender`, `TopologyRender`, `WaveCapture`, and `TopologyCapture`. Their
categories and exact reference names match `package/EchoLayla.inf`.

Start creates the backend, registers power management, creates/initializes the
four ports, registers their physical connections, then publishes/enables the
`EchoLegacy` control interface. Every successful registration has a corresponding
rollback path. `IUnregisterSubdevice` and `IUnregisterPhysicalConnection` are
acquired before the associated registration can succeed.

Stop, surprise removal, removal and failed start disable the console interface,
unregister power management, shut down the backend, unregister connections and
subdevices, and release local references. All cleanup is complete before calling
`PcDispatchIrp`, which may delete the FDO on removal. Cleanup is idempotent;
registration failures during cleanup are logged to the kernel debugger. PortCls
still handles its own PnP teardown. Stop followed by start creates a fresh backend;
any handles from the previous start continue to refer to the unavailable old one.

A short global spinlock protects publication/borrowing of backend references for
console Create requests. Therefore `EchoBackendAddRef` must be nonpageable and
safe at DISPATCH_LEVEL (an interlocked increment). No blocking hardware call runs
under this lock. The backend serializes its own control operations and shutdown.
`EchoControlCreate` must own a backend reference until `EchoControlClose`.

Only the exact `\\EchoLegacy` reference-string filename is claimed on Create;
relative opens and KS filenames go to PortCls. Successful private files receive
an address-unique `FsContext2` marker. Cleanup, Close and buffered IOCTLs for those
files go to the backend; other private operations fail. KS operations retain
PortCls dispatch unchanged. The backend must enforce ABI buffer sizes and a
closed/unavailable state after cleanup/removal. The driver additionally bounds
the returned byte count to the output buffer length.

Power/system-control/unload dispatch remains owned by PortCls. No security
settings, certificates, registry-wide policies or installed drivers are modified
by this source or its packaging.

Validation: AMD64 kernel compilation with MSVC 19.44, WDK 10.0.26100.0,
`/kernel /GR- /EHs-c- /GS /W4 /WX /Zl` succeeded on 2026-12-02.
`infverif.exe /w /v package/EchoLayla.inf` reported `INF is VALID`.
This is compile/INF validation only; install/start, audio endpoint discovery,
DMA, concurrent removal, original Console operation and power transitions still
require the physical card and Driver Verifier on a test system.

Microsoft API references used:

- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/portcls/nf-portcls-pcaddadapterdevice
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/portcls/nf-portcls-pcunregisteradapterpowermanagement
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/portcls/nf-portcls-iunregistersubdevice-unregistersubdevice
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/portcls/nn-portcls-iunregisterphysicalconnection
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-ioregisterdeviceinterface
- https://learn.microsoft.com/en-us/windows-hardware/drivers/audio/installing-a-port-class-audio-adapter

The implementation was written against the WDK APIs. No Microsoft sample source
was copied into the driver.
