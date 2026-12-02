#include "../../src/compat/EchoLegacyAbi.h"
using namespace EchoLegacyAbi;
static_assert(ValidMixerEnvelope(1060,1060,1), "one operation");
static_assert(ValidMixerEnvelope(2116,2116,2), "two operations");
static_assert(!ValidMixerEnvelope(1060,1060,2), "reject overrun");
static_assert(!ValidMixerEnvelope(1060,1060,-1), "reject signed count");
static_assert(!ValidMixerEnvelope(0xffffffff,0xffffffff,1), "reject overflow-sized buffer");
static_assert(!ValidMixerEnvelope(1060,1059,1), "reject asymmetric buffers");
static_assert(!ValidMixerEnvelope(4,4,0), "generic needs first operation");
static_assert(!ValidMixerEnvelope(4 + (MaxBatch+1)*FunctionBytes,4 + (MaxBatch+1)*FunctionBytes,1), "reject unused oversized batch capacity");
static_assert(ValidNotifyEnvelope(16,16,1), "one notification");
static_assert(ValidNotifyEnvelope(16,16,0), "empty queue allowed");
static_assert(!ValidNotifyEnvelope(16,16,2), "reject notification overrun");
static_assert(!ValidNotifyEnvelope(15,15,1), "reject truncated notification");
static_assert(!ValidNotifyEnvelope(8 + (MaxBatch+1)*NotifyBytes,8 + (MaxBatch+1)*NotifyBytes,1), "reject unused oversized notification capacity");
int main() { return 0; }
