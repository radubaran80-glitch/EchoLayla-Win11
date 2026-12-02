# Building on Windows x64

Use PowerShell 7 on Windows 11 x64. Build outputs are local and ignored by Git. The modern console uses the .NET Framework 4.8 compiler included with Windows; the driver uses MSVC 14.44 and SDK/WDK 10.0.26100.0 headers/libraries from NuGet package version 10.0.26100.6584.

The acquisition script downloads the selected Microsoft packages from their published endpoints and verifies the pinned SHA-256 values in `tools/manifests`. It does not install Visual Studio globally. Compiler/SDK licensing remains Microsoft's.

```powershell
pwsh -File tools/Acquire-Toolchain.ps1 -Part vc
pwsh -File tools/Acquire-Toolchain.ps1 -Part kits
pwsh -File tools/Build-Driver.ps1
pwsh -File tools/Build-Console.ps1
```

The unsigned kernel output is `build/driver/EchoLayla.sys`; the console is `build/ui/EchoConsole.exe`. Each driver build snapshots the exact source and records hashes so an old binary cannot be mistaken for a newly successful build. Review `build/driver/LAST-BUILD.json` and the attempt log if compilation fails.

`src/hardware/Patch-Generic.ps1` verifies upstream hashes and creates the patched core under `build`. The original firmware and reference files remain unchanged. No proprietary 8.6 binary is needed to compile the new driver or console.

To make the experimental release package after a successful build:

```powershell
pwsh -File tools/Package-Release.ps1
```

Packaging creates a local development certificate and signs the driver/catalog. It does not add the certificate to any store, install a driver, enable test mode or change Secure Boot/HVCI. Private signing material stays under the ignored `build` directory and is never included in release ZIPs. Test signatures are not production approval.

Run the reproducible hardware-free test aggregate with:

```powershell
pwsh -File tools/Test-Project.ps1
```

It compiles the WDK hardware adapter and all 19 generic core units, checks PortCls/Console structure sizes, and runs DMA-address boundary, format-policy and Console-buffer tests. It writes `build/validation/host-tests.json` and ignored test artifacts. It does not rebuild or modify an existing driver; when a successful driver build exists, it verifies the source snapshot and image hash still match. Run `Build-Driver.ps1` explicitly if those checks report a stale build.

UI self-test runs automatically during `Build-Console.ps1`; it verifies byte layouts and rejects malformed capabilities without accessing hardware. These checks do not replace Driver Verifier, power/PnP testing, audio loopback measurement or testing on the target bridge.
