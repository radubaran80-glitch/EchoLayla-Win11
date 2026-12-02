// SPDX-License-Identifier: LGPL-2.1-or-later
// Compile-only check: PortCls and the generic core must share Windows ABI types.
#include <portcls.h>
#include "C3g.h"
#include "C3gDco.h"
static_assert(sizeof(BOOL) == 4, "Windows BOOL");
static_assert(sizeof(ECHOSTATUS) == 4, "Echo status ABI");
static_assert(sizeof(ECHOGALS_CAPS) == 0x2a8, "Echo 8.6 capabilities ABI");
static_assert(sizeof(MIXER_FUNCTION) == 0x420, "Echo 8.6 function stride");
static_assert(sizeof(DUCKENTRY) == 8, "32-bit DSP DMA descriptor");
