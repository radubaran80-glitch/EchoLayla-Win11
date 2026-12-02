# Third-party notices

The source under `reference/haiku/generic` is Echo Digital Audio's generic driver library, preserved from the Haiku repository at commit `c74fbe2f662010fd3731f14d8fcd306ba0ffe78c`. Copyright notices and LGPL-2.1-or-later terms remain in the original files. The full LGPL text is included in `licenses/LGPL-2.1.txt` and in the reference tree.

`generic/DSP/Echo3gDSP.c`, `generic/DSP/LoaderDSP.c` and `generic/ASIC/3G_ASIC.c` contain firmware images. Their headers state that Echo does not disclose the source from which the firmware is derived, and grant permission to distribute the images as part of Linux or another GPL project in text or binary form as required. That firmware permission is preserved; this project does not claim that the original firmware source is available.

The Windows port builds a generated copy of the reference tree with the explicit changes recorded by `src/hardware/Patch-Generic.ps1`. It does not silently alter the pinned originals. Source and build scripts accompany public releases so the linked library and Windows adapter can be modified and rebuilt.

Microsoft MSVC, SDK, WDK and .NET tools are external build prerequisites under Microsoft's terms. The repository records download URLs and checksums, not copies of those tools. Running the acquisition script downloads them from Microsoft/NuGet. Ensure you accept the applicable Microsoft terms before using them.

Echo's proprietary Windows installer, original console, Windows driver and ASIO DLLs are excluded from this repository and release assets. Their local use as compatibility references does not change their ownership or licensing.
