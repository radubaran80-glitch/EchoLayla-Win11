# Changelog

## 0.1.0-alpha.1 — 2026-12-02

First experimental source and binary release. No connected-card tests have been performed.

- New Windows 11 x64 PortCls/WaveRT kernel driver using the public Echo 3G hardware library.
- Stereo analog playback/capture 1–2 at 44.1/48 kHz, PCM16 or 24 valid bits in a 32-bit container.
- OS-managed 32-bit logical DMA addresses, checked allocation bounds, real DSP cursor polling and guarded transport teardown.
- Explicit DSP command/handshake and failure propagation patches in the generated upstream build tree.
- Original Echo 8.6 console discovery/protocol compatibility subset with bounded buffers and command validation.
- Portable modern WPF console with real discovery, output gain/mute and sample-rate display; disabled controls when hardware is absent.
- Familiar white ECHO wordmark on a red field, yellow 3G lettering, and red navigation and control accents.
- Pinned source/toolchain checksums, build scripts, test-signed kernel package and source archives.

Validation: compiler/linker checks, DMA address/buffer arithmetic, format-policy assertions, legacy ABI bounds, GUI serialization/parser self-test, disconnected discovery, INF and catalog generation. These do not validate device startup, audio quality or kernel reliability.

Known limitations: no native ASIO, no MIDI/digital audio streaming, no all-channel Windows endpoints, no event-driven WaveRT, no automatic active-stream restoration after sleep, no complete original-console compatibility and no Microsoft production signature. The main public DSP firmware array does not have a complete byte-for-byte match in the original 8.6 binary; loader and ASIC arrays do. See `docs/firmware-comparison.md`.

The original Windows installer/console/ASIO binaries and local diagnostic reports are excluded from public downloads. The distortion reported through an ASM1083 bridge remains unresolved until hardware measurements are available.
