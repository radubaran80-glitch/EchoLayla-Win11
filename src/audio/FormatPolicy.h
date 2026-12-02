// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace EchoAudioPolicy {
constexpr unsigned MaxBufferBytes = 256u * 1024u;
constexpr bool RateSupported(unsigned rate) { return rate == 44100 || rate == 48000; }
constexpr bool PcmValid(unsigned rate, unsigned containerBits, unsigned validBits,
                        unsigned channels, unsigned blockAlign,
                        unsigned bytesPerSecond, unsigned channelMask)
{
    return RateSupported(rate) && channels == 2 &&
        ((containerBits == 16 && validBits == 16) ||
         (containerBits == 32 && validBits == 24)) &&
        blockAlign == channels * (containerBits / 8) &&
        bytesPerSecond == rate * blockAlign &&
        (channelMask == 0 || channelMask == 3);
}
constexpr bool BufferRequestValid(unsigned requested, unsigned blockAlign)
{
    return blockAlign != 0 && requested >= blockAlign && requested <= MaxBufferBytes;
}
}
