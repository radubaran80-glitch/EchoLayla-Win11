# EchoLayla — Windows 11 experimental driver

A community driver and modern desktop console for the **Echo Layla 3G PCI** audio interface. The project implements a new Windows x64 kernel driver around Echo's published hardware library and a control protocol recovered from the original Windows 8.6 package.

**Development alpha: not tested on a connected card.** Compilation, static checks and disconnected-console tests do not establish usable audio, stability, HVCI compatibility or a cure for distortion. This is not an official Echo release or a production replacement for 8.6.

[Download experimental builds](https://github.com/radubaran80-glitch/EchoLayla-Win11/releases) · [Test instructions](docs/TESTING.md) · [Build from source](docs/BUILDING.md)

![Echo Console, disconnected state](docs/images/console-preview.png)

## Current implementation

| Component | Implemented scope | Hardware status |
| --- | --- | --- |
| Kernel driver | Windows 11 x64, PortCls polling WaveRT, PnP and power handling | Unverified |
| Audio transport | Analog input/output 1–2, stereo, 44.1/48 kHz, PCM16 or 24 valid bits in a 32-bit container | Unverified |
| DMA | OS-provided common buffers, 32-bit device logical addresses, DSP scatter/gather ring, actual device position counter | Unverified |
| Modern console | WPF desktop application, real device discovery, output gain/mute and sample-rate display | Builds; disconnected state tested |
| Original Console 8.6 | Recovered discovery GUID and a validated subset of private mixer IOCTLs | Not yet run against the new driver |
| Original ASIO | Protocol research only; streaming requests explicitly rejected | Not implemented |

Initial operation uses the internal clock and polling. MIDI, ADAT/S/PDIF streaming, all-channel endpoints, ASIO streaming, event-driven WaveRT, saved presets and seamless stream continuation after sleep are future work. After a sleep/resume cycle, audio applications must reopen their streams. Clock/rate/topology changes through the legacy console are restricted while a stream is open.

The modern console is a separate application. It has no simulated meters or pretend connected devices. Hardware controls remain unavailable when no supported card is detected. It is not a full reproduction of every original-console function.

## Why this project exists

The development configuration uses a Layla 3G with a Delock 90062 PCIe-to-PCI bridge carrying an ASMedia ASM1083. The original 8.6 driver reportedly produced distorted audio under Windows 11. The bridge was externally powered. The cause has **not** been established, and the card was disconnected during development.

The original Windows driver already uses WaveRT. The new implementation is not based on a claim that switching to WaveRT fixes distortion. Its hardware core comes from Echo's public library preserved in Haiku, while the 8.6 binaries are used as local compatibility references. No proprietary Windows driver has been renamed or repackaged as a new driver.

## Downloads and installation

Release assets separate the desktop console from the experimental driver package. The console can be opened without installing a driver. The kernel package is **test-signed**, not Microsoft production-signed; ordinary Windows installations will not load it by default. See the [test instructions](docs/TESTING.md) before considering installation.

The original `Console4.exe`, ASIO DLLs and Echo installer are **not redistributed**. Obtain the manufacturer's package from [Echo legacy support](https://support.echotm.com/legacy/legacy) if you want to compare the original console. Keep that package for rollback. Original-console compatibility remains incomplete and must be tested separately.

## Source layout

- `src/hardware`: Windows DMA, allocation, timing and register-access adapter.
- `src/audio`, `src/driver`, `src/EchoBackend.cpp`: WaveRT miniports, device lifecycle and DSP transport.
- `src/compat`: checked, fixed-width legacy-console protocol.
- `src/ui`: modern desktop console.
- `reference/haiku`: pinned upstream library and firmware images with unchanged notices and per-file hashes.
- `tools`, `tests`, `package`: build scripts, boundary tests and Windows INF.

Build scripts work in the project directory; they do not install a driver, enroll a certificate or change Windows security settings. Diagnostics stay local by default. Review reports before posting them publicly because Windows logs and device paths may identify a machine.

## License and attribution

New driver/application code is GPL-2.0-or-later. The OS abstraction and upstream generic Echo library are LGPL-2.1-or-later. Echo firmware images have their own redistribution permission for Linux or other GPL projects; preserve their notices. See [LICENSE](LICENSE), [third-party notices](THIRD-PARTY-NOTICES.md) and [upstream provenance](reference/haiku/PROVENANCE.json).

Echo and Layla names identify supported hardware and do not imply endorsement. Contributions should include precise reproduction steps and distinguish compile-time evidence from actual hardware tests.
