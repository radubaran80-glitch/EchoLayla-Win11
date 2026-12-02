# Echo Windows hardware adapter

This is actual Windows kernel code for the public Echo generic hardware core. It
has been compiled with Microsoft's WDK; compilation is not evidence that a Layla
3G produces correct audio. There is no software clock or fake hardware backend.

`OsSupportWDM.h/.cpp` replaces the missing Windows OS abstraction. The upstream
`OsSupport.h` already selects that filename under `ECHO_WDM`. The pinned upstream
reference stays untouched. `Patch-Generic.ps1` verifies every source SHA-256,
copies the generic subtree to a generated build directory, and applies ten
bounded patches: allocation-failure safety, DMA segment validation, firmware
error/IRQL handling, transport command acknowledgement, and safe destruction
after surprise removal. It records
the changes and output hashes in `WINDOWS-PATCHES.json`.

## Integration contract

1. Construct `COsSupport(deviceId, cardRevision)` at PASSIVE_LEVEL. Call
   `InitializeDma(physicalDeviceObject, 256 * 1024)` and check its NTSTATUS before
   constructing the `C3g` core. Pass the Echo PCI PDO, not the bridge's PDO.
2. Map and validate the translated Echo BAR resource in the parent driver. Set
   `SetHardwareAccessible(true)` before core firmware initialization. Serialize
   core control/firmware calls at PASSIVE_LEVEL. Short DSP polls stall at most
   50 microseconds per OS wait; longer firmware waits use a passive thread delay.
3. Allocate with `AllocPhysPageBlock(bytes, block)`. Query a borrowed CPU pointer
   with `GetPageBlockVirtAddress`, a borrowed resident MDL with `GetPageBlockMdl`,
   and a **device logical** 32-bit address with `GetPageBlockPhysSegment`.
   `GetPageBlockByteCount` returns the requested length. MDL length is rounded
   to whole pages; the entire allocation is zeroed before any user mapping.
4. The parent holds block lifetime while using borrowed pointers/MDLs and removes
   all user mappings before free. On x64 the buffer cache policy is `MmCached`.
   Do not derive device addresses from the MDL PFNs or `MmGetPhysicalAddress`.
   Do not call `MmUnlockPages` or unmap the MDL's existing kernel mapping.
5. Stop DMA, synchronize/disconnect interrupts, drain DPC/control users, delete
   the core, and free remaining audio blocks with
   `FreePhysPageBlock(originalRequestedBytes, block)`. Call `ShutdownDma` last.
   It returns `STATUS_DEVICE_BUSY` without releasing the adapter if blocks remain.
   Destruction with live blocks is a caller bug: checked builds assert, release
   builds retain the DMA resources rather than freeing device-accessible pages.
6. On surprise removal set `SetHardwareAccessible(false)` before deferred core
   destruction. The parent must still serialize every concurrent hardware access;
   the flag alone does not close an ISR/control/PnP race. Keep the core/adapter
   alive until all stream references have been released.

`PHYS_ADDR` is retained only for source compatibility; its content is the DMA
adapter's device logical address. `DEVICE_DESCRIPTION_VERSION3` explicitly sets
`DmaAddressWidth = 32`; the legacy `Dma32BitAddresses` field is ignored for v3.
Common-buffer allocation/free uses the returned `DMA_OPERATIONS`, preserves exact
length/address/cache arguments, verifies the full allocation below 4 GiB, rejects
zero sentinel addresses, and unwinds metadata/MDL/common-buffer failures. General
objects use zeroed nonexecutable `ExAllocatePool2(POOL_FLAG_NON_PAGED)` memory.

The WDK register wrappers intentionally prevent the upstream header's
`#ifndef READ_REGISTER_ULONG` fallback from replacing WDK accesses with plain
pointer dereferences. The public core's older source still requires hardware
verification of firmware, transport, sample formats, timing, clock selection,
PnP/power, shared interrupts and DMA behavior across the ASM1083 bridge.

## Build and verification

Run `tests/hardware/Run-HardwareTests.ps1` using the local project toolchain.
It compiles the new adapter with `/kernel /W4 /WX`, verifies PortCls/Echo type
coexistence and the 8.6 mixer ABI widths with static assertions, compiles all 19
selected hardware-core units with `/W3 /WX`, and runs arithmetic boundary tests.
The latter cover overflow, page rounding, zero sentinels, ranges crossing 4 GiB,
invalid offsets, and every byte offset in the last addressable page. They do not
exercise a WDK DMA adapter or physical hardware.

Build defines: `ECHO_WDM`, `ECHO3G_FAMILY`, `AUTO_DUCK_ALLOCATE`, `_AMD64_`,
`AMD64`, `_WIN64`, `_WIN32_WINNT=0x0A00`, `NTDDI_VERSION=0x0A00000C`.
Use `/std:c++17 /kernel /GR- /EHs-c- /Zc:throwingNew-`; kernel new must preserve
the upstream null-return allocation convention. `ECHO3G` is already defined by
upstream as hardware ID `0x0100`; do not define it as a boolean build flag.
Do not define `UNICODE` or `_UNICODE`: the original Console ABI uses byte strings.
The adapter provides the actual Windows `BOOL` (4 bytes), 32-bit `ECHOSTATUS`,
and pointer-width `NUINT` for private cookies.

Include paths: MSVC `include`; SDK `shared` and `ucrt`; WDK `km` and `km/crt`;
`src/hardware`; generated `generic`, `generic/DSP`, and `generic/ASIC`. The
standalone adapter's kernel imports come from `ntoskrnl.lib` and `hal.lib`;
the parent PortCls layer has additional libraries. No user CRT is linked into
the driver. The host test uses the user CRT and excludes optional `OLDNAMES.lib`,
which is absent from the acquired subset and is not required by these tests.

Version bytes default to experimental 0.1.0; optional
`ECHO_DRIVER_VERSION_MAJOR/MINOR/PATCH` defines override them. This adapter does
not identify itself as the original driver 8.6.

## Primary API references

- [DMA adapter description and v3 address width](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/ns-wdm-_device_description)
- [AllocateCommonBuffer: logical address, cache policy and PASSIVE_LEVEL](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-pallocate_common_buffer)
- [FreeCommonBuffer: preserve the original allocation arguments](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-pfree_common_buffer)
- [Building an MDL for a common buffer](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/using-common-buffer-system-dma)
- [Resident MDL usage constraints](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-mmbuildmdlfornonpagedpool)
- [Precise interrupt time in 100 ns units](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-kequeryinterrupttimeprecise)
