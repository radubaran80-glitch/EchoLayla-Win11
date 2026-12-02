# Experimental build: read before installation

This alpha has not been loaded on a physical Layla 3G. The driver is real kernel-mode code and can crash a test machine. Use a recoverable test installation; keep the original Echo 8.6 installer and an independent route to remove the experimental driver. Do not select this build for a recording or editing session that matters.

The portable console can be inspected without driver installation: run `EchoConsole.exe`. It displays an absent-device state when the card is not connected. It does not enable phantom power or change mixer settings on startup. It requires the device interface supplied by a compatible Echo driver.

## Signing and installation boundaries

`EchoLayla.sys` and its catalog are signed with a development certificate included as a public `.cer` file. The certificate is not trusted by default and is not Microsoft attestation/WHQL signing. The package does not change boot settings or install certificates automatically.

Windows normally rejects test-signed kernel drivers. Preparing a dedicated test system involves administrator-controlled certificate trust and the Windows test-signing configuration; Secure Boot policy and BitLocker can affect that process. Follow Microsoft's [test-signing instructions](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/the-testsigning-boot-configuration-option) and [test certificate instructions](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/installing-a-test-certificate-on-a-test-computer). Do not assume disabling Memory Integrity is required; HVCI compatibility has not been tested.

Only after deliberately preparing the test environment and mounting the card, an administrator can stage/install the extracted driver with:

```powershell
pnputil /add-driver .\driver\EchoLayla.inf /install
```

PnP ranking may retain another matching driver. Confirm the selected provider is `EchoLayla Community`, version `0.1.0.0`, and service `EchoLaylaW11`; do not infer installation success only from the package being added to the driver store. Do not run both competing drivers on the same device.

Rollback: identify the **experimental** package's published `oemNN.inf` with `pnputil /enum-drivers`, then remove that exact package using `pnputil /delete-driver oemNN.inf /uninstall` and restore the original Echo package. Never copy a guessed OEM INF number. Reboot when Windows requests it. Keep the saved recovery path available before testing.

## First hardware session

1. Mount/connect the PCI card, breakout box and powered PCIe bridge with the PC powered off. Keep monitoring volume low for initial output tests.
2. Record Windows build, card and bridge hardware IDs, selected driver and Device Manager status. Run `tools/Collect-EchoDiagnostics.ps1` from the source checkout if useful. Keep raw diagnostics private until reviewed.
3. Open the modern console. Verify it reads the hardware identity and sample rate. Test gain/mute only on the intended output channels. Test the original Echo Console separately; its complete compatibility is not established.
4. Test Windows/WASAPI playback and capture through analog 1–2 at 48 kHz, then 44.1 kHz. Start with PCM16. Test 24-bit audio in a 32-bit container separately. The two directions share one hardware sample rate.
5. Record a loopback signal and check dropouts, repeats, clipping, channel order and long-duration drift. Compare with the original driver under the same conditions. The new driver does not implement native Echo ASIO yet.
6. Only after basic streaming works, test stop/start, reopening applications, simultaneous capture/playback, sleep/resume and device disable/enable. Streams must be reopened after sleep. Do not hot-unplug this internal PCI arrangement.

Known scope limits: stereo analog 1–2; internal clock; polling WaveRT; no ASIO/MIDI/digital streaming; no production signing. Distortion through ASM1083 is an unresolved problem, not a confirmed fix. Use [GitHub issues](https://github.com/radubaran80-glitch/EchoLayla-Win11/issues) for sanitized measurements and reproduction steps.
