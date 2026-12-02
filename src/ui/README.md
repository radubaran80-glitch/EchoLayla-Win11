# Echo Console experimental

Standalone Windows x64 WPF client using the original Echo private device
interface and byte-for-byte mixer request layouts. Requires .NET Framework4.8
(part of Windows11). No additional runtime, original console or ASIO DLL is
embedded. Build with `tools/Build-Console.ps1`.

Implemented: real SetupAPI enumeration, version/capabilities parsing, current
sample rate, physical output bus gains and mute. Device absence and IOCTL errors
are visible; the application does not populate simulated channel values.

Startup performs reads only. Gain/mute changes require the user to click a
control. The alpha backend's input clock is INTERNAL-only; clock selection is
displayed read-only until hardware validation. No phantom power control exists.
Meter enabling, routing, ASIO buffers, endpoint-rate changes and persistent
presets are not implemented. Original Echo Console8.6 remains a separate local
test application; it is not redistributed with this UI.

Commands:

```powershell
.\EchoConsole.exe --self-test
.\EchoConsole.exe --diagnostic-json report.json
.\EchoConsole.exe --render-preview preview.png
```

`--self-test` checks request field offsets, capabilities parsing and malformed
capability length/channel count rejection with no device access. `--diagnostic-json` performs
SetupAPI enumeration and version/capability reads only; it writes the specified
JSON file, without modifying mixer settings. `--render-preview` renders the
disconnected window directly with WPF and exits; it does not enumerate hardware.
WinExe processes should be awaited with Start-Process -Wait when scripting.

Validated locally: x64 compilation, ABI self-test, read-only enumeration
(`devices:[]` with the card disconnected), and rendered no-device UI. Audio,
hardware controls and live GUI use with the card attached remain untested.
