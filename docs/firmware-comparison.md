# Public firmware arrays versus Echo 8.6

Two complete public firmware arrays are byte-identical to sequences in the
original x64 Echo 8.6 driver: the resident DSP loader and the 3G ASIC image.
The complete public main DSP array has **no exact contiguous match** in that
driver. Therefore the release must not claim that all of its firmware is
identical to Echo 8.6 or that firmware compatibility has been established.

This is a static comparison. No original executable was run, no driver was
installed for the comparison, and no proprietary firmware payload was extracted
into this repository. Only public array constants were converted in memory;
results below contain lengths, hashes and offsets.

## Compared versions

Public sources come from the Haiku repository, commit
`c74fbe2f662010fd3731f14d8fcd306ba0ffe78c`, under
`src/add-ons/kernel/drivers/audio/echo/generic`.

The original file is `echo3g.sys` from the 8.6 x64 package:

- File length: **223,528 bytes**.
- SHA-256: `7c2fce62477cf65f8642821a0c77f250214df5dd1eeda852edf54044e910aed8`.
- PE preferred image base: `0x10000`.

The original file is not distributed with this project. Offsets below apply
only to the file with that exact hash.

## Whole-array results

| Public source / array | Elements | Encoded bytes | Exact whole-array result |
| --- | ---: | ---: | --- |
| `DSP/LoaderDSP.c` / `pwLoaderDSP` | 317 × 16-bit | 634 | One match: file offset `0xDC70`, preferred VA `0x1F270` |
| `ASIC/3G_ASIC.c` / `pb3g_asic` | 78,761 × 8-bit | 78,761 | One match: file offset `0x16AD0`, preferred VA `0x280D0` |
| `DSP/Echo3gDSP.c` / `pwEcho3gDSP` | 17,919 × 16-bit | 35,838 | No complete contiguous match, in little-endian or big-endian word encoding |

For `WORD` arrays, little-endian encoding is the ordinary Windows x86/x64
in-memory representation. The `BYTE` array has no word-endianness conversion.
Matches cover **every element of the array**, including any metadata or
terminators, not just a header, common prefix or short sample.

## Array hashes

SHA-256 of the entire packed little-endian array, or raw byte array:

| Array | SHA-256 |
| --- | --- |
| `pwLoaderDSP` | `d24510653f6b0f56815f20924aaf2bb7b5bd7aaa8556bac450f5ac9122162e0b` |
| `pb3g_asic` | `5abe568ccaf6a3c89202e67b2f2af6f0fa6c137aaec7202d32a91024c166ec64` |
| `pwEcho3gDSP` | `79cd1014281cf961dcbed4d137285844e0e5a2c294c74bb8fddf72469b895072` |

SHA-256 of each original public C source file, including its notices:

| Source file | SHA-256 |
| --- | --- |
| `DSP/LoaderDSP.c` | `dc39cefb762d6d6176e8f878859886f9c31fb4dbbfcfe01e67ba44818210a2fa` |
| `ASIC/3G_ASIC.c` | `b14911978dc2238edfbaea0a1423d8412f67a7f597295560096595c325fc1c14` |
| `DSP/Echo3gDSP.c` | `2d7158169e9bc00426c7681f79cd6ff8871715f4b94f324d06d9122064bb4e76` |

## Method and limits

The comparison removed C comments, parsed the single `WORD` or `BYTE` array
initializer in each public file, checked that every token was a numeric
constant, encoded all elements at their declared width, computed SHA-256,
and searched the complete original `.sys` file for the resulting byte sequence.
PE section mapping converted matching file offsets to preferred virtual
addresses. The original driver hash was verified before using these offsets.

The main DSP non-match establishes that the public array is not present as
the same complete contiguous word sequence. It does **not** by itself identify
which DSP instructions changed, exclude alternative packaging or metadata, or
prove a functional incompatibility. No proprietary replacement DSP array is
included or used to resolve that difference.

Byte identity of the loader and ASIC images also does not verify driver DMA,
interrupt/timer handling, clocking, live audio or operation through an ASM1083
PCIe-to-PCI bridge. Those require the attached-card tests described in the
project testing documentation. Original notices and firmware-specific terms
remain preserved in the public source files.
