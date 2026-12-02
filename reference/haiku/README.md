# Echo 3G hardware-core reference

This folder preserves the unmodified public Echo hardware-core sources. The project's Windows port is implemented separately under `src/hardware`, `src/driver`, `src/audio`, and `src/compat`; generated build copies receive the documented Windows patches. The reference directory alone is not a standalone driver or installer.

## Provenance and verification

Repository: https://github.com/haiku/haiku  
Pinned commit: `c74fbe2f662010fd3731f14d8fcd306ba0ffe78c`  
Upstream subtree: `src/add-ons/kernel/drivers/audio/echo`

The downloaded subset contains **45 upstream files / 1,063,774 bytes**. Every file was checked against its pinned upstream Git blob SHA-1 and byte length; SHA-256 values and individual raw URLs are recorded in `PROVENANCE.json`. `UPSTREAM-METADATA.json` inventories the upstream generic directory and its firmware subdirectories; the inventory is larger than the downloaded subset.

`Acquire-Reference.ps1` reproduces the selection and validates existing bytes. It downloads only absent selected files, preserves original bytes and notices, and performs no installation or system configuration changes.

## Selection

- `3g/Jamfile`: exact upstream 3G build inventory, retained as reference.
- 19 generic C++ hardware, transport, mixer, MIDI, and helper implementations selected by that build inventory.
- Their local headers, including `C3g.h`, `C3gDco.h`, `CDaffyDuck.h`, `CDspCommObject.h`, `EchoGalsXface.h`, `MixerXface.h`.
- `OsSupport.h`, `OsSupportBeOS.cpp`, `OsSupportBeOS.h`, and `family.h` as OS abstraction references.
- `DSP/Echo3gDSP.c`, `DSP/LoaderDSP.c`, and `ASIC/3G_ASIC.c`: compiled firmware arrays.
- `generic/license.txt`: the upstream LGPL license.

The BeOS OS adapter depends on surrounding Haiku headers not downloaded here. All unresolved quoted includes, including the absent Windows adapter, are recorded in `PROVENANCE.json`. This intentionally limited reference subset is not a stand-alone Haiku or Windows build.

## License boundaries

The generic library files carry LGPL-2.1-or-later notices. Firmware-array headers also contain separate wording allowing distribution with Linux or other GPL projects, and state that underlying firmware source is not disclosed. Preserve all original notices and evaluate firmware redistribution separately; the generic library license alone does not establish unrestricted firmware redistribution.

## Device DMA and interrupt evidence

- `generic/CDaffyDuck.h:63-70`: the DSP consumes scatter/gather entries consisting of a 32-bit DWORD address and a 32-bit size.
- `generic/CDaffyDuck.h:154-177`: mappings require an appropriately translated PCI bus address and physically contiguous segment; an entry can request an interrupt after consumption.
- `generic/CDspCommObject.cpp:118-142` and `generic/CDspCommObject.h:659`: the shared communication page is accessed through PCI bus mastering; its stored device-facing address is a DWORD.
- `generic/CDaffyDuck.cpp:819-842`: the descriptor page also has a stored device-facing physical address.

This supports a 32-bit device-facing DMA address requirement. A new Windows implementation must preserve the descriptor format, obtain valid device/logical bus addresses, and keep buffers/descriptors alive for the entire transfer. It does not show that Echo 8.6 mishandles those requirements. Bus/logical DMA addresses need not equal CPU physical addresses on systems with translation.

Microsoft background: https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/map-registers

See `BRIDGE-EVIDENCE.md` for exact Linux ASM1083/1085 ASPM and DMA-alias workarounds. Those are diagnostic leads, not proof of the user's Windows failure.

## Windows port and original Console compatibility

`OsSupport.h:58` includes `OsSupportWDM.h` when `ECHO_WDM` is set. That file and its implementation are absent from this upstream subtree. The project now supplies a Windows OS adapter, driver lifecycle/resource integration, an experimental PortCls/WaveRT path, and a validated subset of the original console's private control protocol outside this preserved reference tree. These components have compiled; attached-card behavior remains untested. See the project's root README and build/testing documents for the current supported subset.

`MixerXface.h` supplies generic mixer operations and structures. Static comparison with the Windows 8.6 binaries identified the original discovery GUID, private IOCTL table, mixer/notification structure sizes, and portions of the ASIO protocol. Compile-time assertions check the mixer layouts. This establishes concrete compatibility work, not a successful runtime test of the original console. Persistent settings and ASIO streaming are not implemented. See [the recovered legacy protocol](../../docs/legacy-protocol.md).

The original 8.6 package already uses WaveRT; using WaveRT alone is not a repair for the reported distortion. The public generic library is older than 8.6. Whole-array comparison found exact matches for the resident loader and ASIC firmware in the original x64 driver, but no exact match for the complete public main DSP array. See [firmware comparison](../../docs/firmware-comparison.md) for hashes, offsets and limits. A new experimental driver has been built from this core with the Windows port, but audio, DMA timing and PCIe-to-PCI bridge behavior still require hardware testing.

