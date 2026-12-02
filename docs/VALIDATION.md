# Validation of 0.1.0-alpha.1

Validation date: 2026-12-02. Host suite completed: 12/02/2026 19:14:45.

| Check | Result | Scope |
| --- | --- | --- |
| Driver compilation/linking | PASS | 24 C++ translation units, warnings treated as errors, real MSVC/WDK |
| Image inspection | PASS | AMD64 native image, NX/ASLR/CFG, no writable executable section, kernel-only imports |
| DMA arithmetic | PASS | Bounds including 4 GiB edges and all 4096 offsets in the last addressable page |
| Audio format policy | PASS | Supported PCM formats/rates, rejected mismatches and invalid sizes |
| Legacy mixer ABI | PASS | Scalar/structure widths and rejected malformed buffer envelopes |
| Modern console self-test | PASS | 8 serialization/parser checks, no device access |
| Console device discovery | PASS | Actual SetupAPI enumeration returned an empty device list with card disconnected |
| Console rendering | Reviewed | Disconnected view rendered by WPF; red ECHO wordmark/accents and yellow 3G |
| INF verification | PASS | infverif /w; package valid |
| Catalog generation | PASS | Inf2Cat, no errors or warnings for configured Windows 11 targets |
| Development signing | Created | SYS and CAT signed; self-signed root deliberately not enrolled/trusted |
| Device startup / live mixer / audio | NOT TESTED | Hardware not connected |
| Kernel runtime / HVCI / PnP / sleep | NOT TESTED | No driver was loaded |

Unsigned driver SHA-256: 3bed0e655304ae97482690bf3b84d6d385343fea1d6f295a5067d10e494166c3

Test-signed release driver SHA-256: 9817729f26fbd6e767fc947dc9bfd7c2eb494609d14511194c711262e099769b

Portable console SHA-256: f8447c10c08e7b5c5016b174165a23fc2299ca9013d4b9d8be0ce6c6c5bb8d46

The host suite checked source correspondence against the successful build with zero source drift. Local compiler paths, exact snapshots, PDBs and detailed reports stay under the ignored build directory. The kernel signature has an untrusted development root on the build PC, as expected; it is not Microsoft attestation, WHQL certification or production signing.

No driver was installed, no certificate was enrolled and no Secure Boot, HVCI or test-signing setting was changed. The private development key is excluded from all public source and release archives. Compilation and these checks cannot establish that the driver fixes the reported distortion.
