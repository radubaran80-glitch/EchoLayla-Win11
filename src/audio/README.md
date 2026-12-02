# WaveRT and topology implementation

`EchoWaveRT.cpp` implements the PortCls miniport classes and both topology filters.
It calls the real backend in `../EchoBackend.h`; it does not synthesize playback
positions or acknowledge unimplemented audio transfers.

## Connection contract

Both wave filters use stream pin **0** and physical bridge pin **1**.

| Filter | Pin 0 | Pin 1 | Internal connection |
| --- | --- | --- | --- |
| Render WaveRT | IN, instantiable sink | OUT, bridge | 0 -> 1 |
| Capture WaveRT | OUT, instantiable sink | IN, bridge | 1 -> 0 |
| Render Topology | IN, bridge | OUT, speaker | 0 -> 1 |
| Capture Topology | IN, line connector | OUT, bridge | 0 -> 1 |

Register physical connections in this direction:

```cpp
PcRegisterPhysicalConnection(fdo, renderWavePort, 1, renderTopologyPort, 0);
PcRegisterPhysicalConnection(fdo, captureTopologyPort, 1, captureWavePort, 1);
```

The topology has no pretend gain/mute nodes. Mixer hardware control belongs to
the Echo private control interface. There is one concurrent kernel stream per
direction; backend arbitration must also enforce that limit and a shared clock.

## Formats and lifecycle

- Stereo analog input/output 1-2, 44.1 or 48 kHz.
- PCM16, or PCM32 container with **24 valid bits** using WAVEFORMATEXTENSIBLE.
- Packed PCM24, arbitrary rates, mono and unsupported channel masks are rejected.
- Classic WAVEFORMATEX PCM16 is accepted; PCM32 requires explicit valid-bits data.
- Rates/bit depths are separate fixed ranges, so no intermediate unsupported
  rate or packed format is advertised.
- Buffer allocation is delegated to the backend and checked before exposing its
  MDL. It must be zeroed, page-aligned, frame-aligned, at least the requested size,
  and at most 256 KiB. Cache type must describe its real allocation.
- The backend must use device logical DMA addresses and retain buffers until DMA
  is quiesced. WaveRT frees only its own MDL; the backend owns the actual free.
- `EchoCloseStream` must stop DMA, free any remaining buffer, close DSP pipes and
  release stream/backend resources. It is also called for stream teardown.
- Live format changes require closing/reopening a stream. An unchanged format
  is accepted. `SetState`, `GetPosition` and latency read actual backend results.
- This implementation uses polling WaveRT. Position/clock register mapping and
  event notification interfaces are not exposed; unsupported optional methods
  return `STATUS_NOT_SUPPORTED` and zero output structures.
- Miniports/streams retain backend references. Objects use NX nonpaged pool and
  interlocked COM reference counts. Backend lifetime logic must handle PnP
  removal while references survive and must not tear down shared mappings early.

## Build evidence and limits

Compiled as AMD64 kernel C++17 with MSVC 19.44 / WDK 10.0.26100.0 on
2026-12-02, using `/kernel /GR- /EHs-c- /GS /W4 /Zl`; no compiler warnings.
`FormatPolicyTests.cpp` has 15 compile-time assertions covering the accepted
formats, rate/channel/format mismatches, wrong byte counts, zero-size requests
and the DMA-buffer maximum. It compiled with `/W4 /WX`.

This verifies declarations and bounded format policy; it does not validate
hardware streaming, Windows Audio endpoint enumeration, PortCls lifecycle under
Driver Verifier, or user-mode mixer compatibility. Parent build should compile
only `EchoWaveRT.cpp` into the driver, not `FormatPolicyTests.cpp`.

The definitions were implemented against Microsoft's WDK interface declarations
and documentation. No SysVAD timing/tone-generator code is incorporated.

- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/portcls/nn-portcls-iminiportwavert
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/portcls/nn-portcls-iminiportwavertstream
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/portcls/nn-portcls-iminiporttopology
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/portcls/nf-portcls-iminiport-datarangeintersection
