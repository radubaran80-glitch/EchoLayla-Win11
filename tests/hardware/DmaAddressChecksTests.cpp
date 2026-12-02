// SPDX-License-Identifier: LGPL-2.1-or-later
// Tests actual adapter arithmetic only; no simulated or claimed hardware test.
#include "../../src/hardware/DmaAddressChecks.h"
#include <stdio.h>

static unsigned failures = 0;
#define CHECK(expression) do { if (!(expression)) { \
    printf("FAIL line %u: %s\n", __LINE__, #expression); ++failures; } } while (0)

int main()
{
    uint32_t rounded = 99;
    CHECK(!EchoDma::RoundToPages(0, 4096, 262144, rounded) && rounded == 0);
    CHECK(EchoDma::RoundToPages(1, 4096, 262144, rounded) && rounded == 4096);
    CHECK(EchoDma::RoundToPages(4096, 4096, 262144, rounded) && rounded == 4096);
    CHECK(EchoDma::RoundToPages(4097, 4096, 262144, rounded) && rounded == 8192);
    CHECK(EchoDma::RoundToPages(262144, 4096, 262144, rounded) && rounded == 262144);
    CHECK(!EchoDma::RoundToPages(262145, 4096, 262144, rounded) && rounded == 0);
    CHECK(!EchoDma::RoundToPages(UINT32_MAX, 4096, UINT32_MAX, rounded) && rounded == 0);
    CHECK(!EchoDma::RoundToPages(16, 0, 262144, rounded));
    CHECK(!EchoDma::RoundToPages(16, 4095, 262144, rounded));
    CHECK(EchoDma::RoundToPages(0xfffff000u, 4096, UINT32_MAX, rounded)
          && rounded == 0xfffff000u);
    CHECK(EchoDma::IsDeviceRange32(0xfffff000ull, 4096));
    CHECK(!EchoDma::IsDeviceRange32(0xfffff000ull, 4097));
    CHECK(EchoDma::IsDeviceRange32(UINT32_MAX, 1));
    CHECK(!EchoDma::IsDeviceRange32(UINT32_MAX, 2));
    CHECK(!EchoDma::IsDeviceRange32(0x100000000ull, 1));
    CHECK(!EchoDma::IsDeviceRange32(UINT64_MAX, 2));
    CHECK(!EchoDma::IsDeviceRange32(0, 4096));
    CHECK(!EchoDma::IsDeviceRange32(4096, 0));
    uint32_t address = 99, remaining = 99;
    CHECK(EchoDma::GetSegment32(0xfffff000ull, 4096, 4095, address, remaining)
          && address == UINT32_MAX && remaining == 1);
    CHECK(EchoDma::GetSegment32(0x1000, 100, 0, address, remaining)
          && address == 0x1000 && remaining == 100);
    CHECK(!EchoDma::GetSegment32(0x1000, 100, 100, address, remaining)
          && address == 0 && remaining == 0);
    CHECK(!EchoDma::GetSegment32(0x1000, 100, UINT32_MAX, address, remaining));
    CHECK(!EchoDma::GetSegment32(UINT64_MAX, 100, 0, address, remaining));
    // Check every offset in a full last-addressable page, including end exclusion.
    for (uint32_t offset = 0; offset < 4096; ++offset) {
        CHECK(EchoDma::GetSegment32(0xfffff000ull, 4096, offset, address, remaining));
        CHECK(address == 0xfffff000u + offset && remaining == 4096 - offset);
    }
    printf("DMA arithmetic boundary tests: %s (%u failures)\n",
           failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
