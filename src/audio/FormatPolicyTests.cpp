// SPDX-License-Identifier: GPL-2.0-or-later
// Build with cl /std:c++17 /EHsc FormatPolicyTests.cpp; no driver is loaded.
#include "FormatPolicy.h"
using namespace EchoAudioPolicy;
static_assert(PcmValid(48000, 16, 16, 2, 4, 192000, 3));
static_assert(PcmValid(44100, 32, 24, 2, 8, 352800, 0));
static_assert(!PcmValid(48000, 32, 32, 2, 8, 384000, 3));
static_assert(!PcmValid(48000, 24, 24, 2, 6, 288000, 3));
static_assert(!PcmValid(48000, 16, 16, 1, 2, 96000, 1));
static_assert(!PcmValid(96000, 16, 16, 2, 4, 384000, 3));
static_assert(!PcmValid(48000, 16, 16, 2, 8, 384000, 3));
static_assert(!PcmValid(48000, 16, 16, 2, 4, 0, 3));
static_assert(!PcmValid(48000, 16, 16, 2, 4, 192000, 4));
static_assert(BufferRequestValid(4, 4));
static_assert(BufferRequestValid(MaxBufferBytes, 8));
static_assert(!BufferRequestValid(0, 4));
static_assert(!BufferRequestValid(3, 4));
static_assert(!BufferRequestValid(MaxBufferBytes + 1, 4));
static_assert(!BufferRequestValid(1024, 0));
int main() { return 0; }
