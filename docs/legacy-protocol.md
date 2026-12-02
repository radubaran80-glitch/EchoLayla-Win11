# Echo 8.6 private control protocol

This document records static observations from the original Echo 8.6 Windows
binaries and the experimental compatibility implementation. It does **not**
establish working audio, working ASIO or runtime compatibility with the original
console. The proprietary binaries are not included in this repository.

The companion [legacy-contract.json](legacy-contract.json) contains SHA-256
identifiers, binary sizes and 41 nonempty IOCTL table entries. These identify
the exact analyzed versions without including executable payloads or local
machine paths. Analysis used pefile 2024.8.26 and Capstone 5.0.6; no original
Echo executable was run. Addresses below are preferred virtual addresses,
not offsets in an arbitrary installed driver version.

## Discovery

The original Console4.exe uses this SetupAPI interface:

```text
{9781A3C4-FFB1-45AC-B47C-965CA3482C90}
```

- Console4.exe: x86, image base `0x400000`; GUID bytes at VA `0x5E4A10`.
- `SetupDiGetClassDevsA` call at `0x530295`, flags `0x12`
  (`DIGCF_PRESENT | DIGCF_DEVICEINTERFACE`).
- `SetupDiEnumDeviceInterfaces` call at `0x52FFCE`.
- `CreateFileA` call at `0x53364E`, access `GENERIC_READ | GENERIC_WRITE`,
  sharing `FILE_SHARE_READ | FILE_SHARE_WRITE`, disposition `OPEN_EXISTING`.
- echo3g.sys: AMD64, image base `0x10000`; the same GUID at `0x3C8F8` is
  passed to `IoRegisterDeviceInterface` at `0x3F01E`.

## Encoding and table

Private controls use `FILE_DEVICE_SOUND` (`0x1D`), `METHOD_BUFFERED` and
`FILE_ANY_ACCESS`, with function numbers starting at `0x800`. The original
console is 32-bit even when the kernel is 64-bit. Its mixer structures have
no native pointers: both `BOOL` and `ECHOSTATUS` must remain 32-bit.

The descriptor table starts at driver VA `0x3BC80`, file offset `0x2A680`.
Each row has a 32-byte stride:

| Offset | Field |
| --- | --- |
| 0 | IOCTL code, 32-bit |
| 8 | Handler address, 64-bit |
| 16 | Flags, 32-bit |
| 20 | Input length, 32-bit |
| 24 | Output length, 32-bit |

`0xFFFFFFFF` denotes variable length. Handlers impose additional checks, so
table lengths alone do not fully define an operation. Null handler entries
are recorded for completeness, not evidence that an operation is implemented.

## Implemented console operations

| IOCTL | Original handler VA | Wire meaning |
| --- | --- | --- |
| `0x1D2000` | `0x11B6C` | No input; 32-bit version `0x80600` |
| `0x1D2004` | `0x116B8` | No input; 680-byte capabilities, or two box-type DWORDs |
| `0x1D2008` | `0x11774` | No input; opaque nonzero 32-bit mixer token |
| `0x1D200C` | `0x11834` | 32-bit token input; close the per-file mixer client |
| `0x1D2010` | `0x11978` | Same input/output length; count32 then 1056-byte functions |
| `0x1D2014` | `0x118B8` | Console sends no input; 1052-byte polling response |
| `0x1D2018` | `0x11A48` | Reserved32, count32, then 8-byte notifications |
| `0x1D2020` | `0x12300` | No input; ANSI card name, output at least 256 bytes |
| `0x1D2424` | `0x1214C` | Sample rate32 input; supported BOOL32 output |

Echo's published `MixerXface.h` and `EchoGalsXface.h` agree with the observed
size checks when compiled for Windows:

| Structure | Bytes | Relevant offsets |
| --- | ---: | --- |
| `ECHOGALS_CAPS` | 680 (`0x2A8`) | Card type128; input clocks136; output buses152 |
| `ECHOGALS_METERS` | 1040 (`0x410`) | Fixed arrays of up to 32 channels |
| `MIXER_FUNCTION` | 1056 (`0x420`) | Channel0; function8; status12; union data16 |
| `ECHO_POLLED_STUFF` | 1052 (`0x41C`) | Meters4; clocks1044; pending count1048 |
| `MIXER_NOTIFY` | 8 | Four 16-bit fields |

`EchoLegacyIoctl.cpp` calls the actual generic card methods for supported
requests. It bounds count and total capacity, checks every tag and channel
before processing a batch, enforces supported control capabilities and
setting ranges, rejects unknown operations, and never exposes a kernel
pointer as the user-visible mixer token.

The buffered batch input and output lengths must match. Every byte initially
comes from the caller; unused batch capacity is additionally zeroed. Getter
outputs are initialized before use. Individual core errors remain visible in
each function's `RtnStatus`; batches are not transactional if a hardware
operation fails after earlier operations have completed.

### Restrictions of the initial backend

- Only INTERNAL input clock may be selected through the legacy protocol.
  The modern GUI displays clock state without a setter.
- Enabling driver flags, including sample-rate lock and synchronized wave
  start, is rejected. Setting a locked sample rate is also rejected. Clearing
  the sample-rate-lock flag remains permitted when no stream is open.
- Sample-rate lock is deliberately disabled because the original generic
  `SetAudioSampleRate` reports success without changing hardware when locked.
  Accepting a new WaveRT format in that state could produce the wrong rate.
- Backend integration serializes control operations with card/stream lifecycle
  and rejects disruptive clock, digital-mode, rate, flag and S/PDIF-format
  changes while a stream is open.
- Persistent settings and Windows endpoint rebuild operations are unsupported.
- The modern GUI exposes output gain/mute only on explicit user action. It
  performs no settings writes at startup and has no phantom-power control.

## ASIO structures recovered for future implementation

These observations are recorded in `EchoLegacyAbi.h`; the compatibility
dispatcher does **not** implement ASIO streaming.

- `0x1D2400` / `0x1D2404`: create/destroy a per-file session. The original
  driver's session allocation is `0x680` bytes.
- `0x1D241C`: 16-byte request: reserved32, open32, input32, pipe16, channels16.
  DLL wrapper `0x180003C20`; driver handler `0x11DFC`, helper `0x12844`.
- `0x1D2408`: 16-byte request: reserved32, input32, pipe16, padding16, frames32.
  Output is a native 64-bit mapped address or 32-bit WOW64 address.
  DLL wrapper `0x180003C90`; driver handler `0x11E7C`, helper `0x12AA4`.
  Frames must be a multiple of 16; `frames * channels * 4` bytes must be at
  most `0x100000`; an existing mapping is rejected.
- `0x1D2410`: 12-byte request: reserved32, input32, pipe16, padding16;
  pointer-sized output. Handler `0x11F64` calls helper `0x12C68` with third
  argument1. Position-map meaning is inferred from DLL use; cursor semantics
  still require verification.
- `0x1D240C`: event request of 8 bytes for WOW64 or 16 bytes natively, with
  handle at offset4 or8. Handler `0x1204C` checks `IoIs32bitProcess` and
  sign-extends the 32-bit handle.
- `0x1D2414` / `0x1D2418`: start/stop, 4-byte input and output.
- `0x1D2420`: sample-rate setter.
- `0x1D2428`: input direction32, pipe16, count16. Returns1 if any requested
  channel is occupied. Original behavior also returns0 for out-of-range
  channel requests; this is not a suitable validation model for a new driver.
- `0x1D242C` / `0x1D2430`: buffer-size setting; the original accepts32–256
  and stores the value shifted left4.
- `0x1D2438`: controls original Windows endpoint rate, separately from ASIO.
- `0x1D2028` / `0x1D202C` flag, `0x1D2030` persistent name, `0x1D2034` and
  `0x1D2Cxx` commands still need further semantic recovery.

## Validation and limits

Static extraction checked all three binary hashes, the shared GUID, version
immediate and table entries. `tests/compat/BoundsTests.cpp` tests valid requests,
negative/oversized counts, truncation, mismatched lengths and excess capacity
at compile time. The dispatcher compiled with MSVC14.44 and WDK/SDK26100.

The modern UI has a separate `--self-test` for its wire serializer/parser and
a read-only `--diagnostic-json` mode. With the card disconnected, actual
SetupAPI enumeration returned an empty device list. The [UI preview](images/console-preview.png)
is a direct WPF rendering of the disconnected state.

No attached-card audio test or original-console runtime test has been completed.
Preserving the recovered ABI is necessary for compatibility; it does not by
itself prove correct DSP timing, DMA, audio behavior or compatibility with a
PCIe-to-PCI bridge.
