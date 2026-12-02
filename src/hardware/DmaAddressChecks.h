// SPDX-License-Identifier: LGPL-2.1-or-later
// Arithmetic shared by the WDM DMA adapter and host-side boundary tests.
#pragma once

#include <stdint.h>

namespace EchoDma {

inline bool RoundToPages(uint32_t requested, uint32_t pageSize,
                         uint32_t maximum, uint32_t& rounded)
{
    rounded = 0;
    if (requested == 0 || pageSize == 0 || (pageSize & (pageSize - 1)) != 0)
        return false;
    const uint64_t value = (static_cast<uint64_t>(requested) + pageSize - 1)
        & ~static_cast<uint64_t>(pageSize - 1);
    if (value > maximum || value > UINT32_MAX)
        return false;
    rounded = static_cast<uint32_t>(value);
    return true;
}

// Echo descriptors reserve zero as a sentinel. Check the entire allocation,
// before any narrowing conversion, even if a DMA provider returns a bad range.
inline bool IsDeviceRange32(uint64_t base, uint32_t length)
{
    return base != 0 && base <= UINT32_MAX && length != 0
        && static_cast<uint64_t>(length - 1) <= UINT32_MAX - base;
}

inline bool GetSegment32(uint64_t base, uint32_t length, uint32_t offset,
                         uint32_t& address, uint32_t& remaining)
{
    address = 0;
    remaining = 0;
    if (!IsDeviceRange32(base, length) || offset >= length)
        return false;
    address = static_cast<uint32_t>(base + offset);
    remaining = length - offset;
    return true;
}

} // namespace EchoDma
