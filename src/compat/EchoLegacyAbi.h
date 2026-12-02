// Recovered from the unmodified Echo 8.6 Windows binaries. See analysis/abi.
// Fixed-width ABI: the console is 32-bit even when the kernel is 64-bit.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace EchoLegacyAbi {
constexpr uint32_t Version = 0x00080600;
constexpr uint32_t GetVersion = 0x1D2000;
constexpr uint32_t GetCapabilities = 0x1D2004; // 680 bytes, or two box-type DWORDs
constexpr uint32_t OpenMixer = 0x1D2008;
constexpr uint32_t CloseMixer = 0x1D200C;
constexpr uint32_t MixerMulti = 0x1D2010;
constexpr uint32_t PollMixer = 0x1D2014;
constexpr uint32_t GetNotifications = 0x1D2018;
constexpr uint32_t GetName = 0x1D2020;
constexpr uint32_t GetEndpointFlag = 0x1D2028; // semantic name not proven
constexpr uint32_t SetEndpointFlag = 0x1D202C;
constexpr uint32_t SetName = 0x1D2030;
constexpr uint32_t Unknown2034 = 0x1D2034;
constexpr uint32_t AsioOpen = 0x1D2400;
constexpr uint32_t AsioClose = 0x1D2404;
constexpr uint32_t AsioMapBuffer = 0x1D2408;
constexpr uint32_t AsioSetEvent = 0x1D240C;
constexpr uint32_t AsioMapPosition = 0x1D2410;
constexpr uint32_t AsioStart = 0x1D2414;
constexpr uint32_t AsioStop = 0x1D2418;
constexpr uint32_t AsioPipe = 0x1D241C;
constexpr uint32_t AsioSetRate = 0x1D2420;
constexpr uint32_t AsioQueryRate = 0x1D2424;
constexpr uint32_t AsioChannelBusy = 0x1D2428;
constexpr uint32_t GetBufferSize = 0x1D242C;
constexpr uint32_t SetBufferSize = 0x1D2430;
constexpr uint32_t Unknown2434 = 0x1D2434;
constexpr uint32_t EndpointRate = 0x1D2438;

constexpr uint32_t CapsBytes = 0x2A8;
constexpr uint32_t MetersBytes = 0x410;
constexpr uint32_t FunctionBytes = 0x420;
constexpr uint32_t PollBytes = 0x41C;
constexpr uint32_t NotifyBytes = 8;
constexpr uint32_t MaxBatch = 1024; // local defensive bound, not an Echo constant

// These fields agree with Echo's published MixerXface.h, compiled with BOOL32.
struct Channel { uint16_t cardId; uint16_t channel; uint32_t type; };
struct MixerFunction {
    Channel channel;
    int32_t function;
    uint32_t status;
    uint8_t data[MetersBytes];
};
struct BoxTypes { uint32_t original; uint32_t current; };
struct AsioPipeRequest {
    uint32_t reserved; uint32_t open; uint32_t input;
    uint16_t pipe; uint16_t channels;
};
struct AsioBufferRequest {
    uint32_t reserved; uint32_t input; uint16_t pipe; uint16_t padding;
    uint32_t frames;
};
struct AsioPositionRequest {
    uint32_t reserved; uint32_t input; uint16_t pipe; uint16_t padding;
};
struct AsioChannelRequest { uint32_t input; uint16_t pipe; uint16_t channels; };
// Event requests have natural pointer alignment: x86 8 bytes, x64 16 bytes.
struct AsioEvent32 { uint32_t reserved; uint32_t handle; };
struct AsioEvent64 { uint64_t reserved; uint64_t handle; };

constexpr bool ValidMixerEnvelope(uint32_t input, uint32_t output, int32_t count) {
    return input == output && input >= 4 + FunctionBytes &&
        input <= 4 + MaxBatch * FunctionBytes &&
        (input - 4) % FunctionBytes == 0 && count > 0 &&
        static_cast<uint32_t>(count) <= MaxBatch &&
        static_cast<uint32_t>(count) <= (input - 4) / FunctionBytes;
}
constexpr bool ValidNotifyEnvelope(uint32_t input, uint32_t output, uint32_t count) {
    return input == output && input >= 16 && (input - 8) % NotifyBytes == 0 &&
        input <= 8 + MaxBatch * NotifyBytes &&
        count <= MaxBatch && count <= (input - 8) / NotifyBytes;
}
static_assert(sizeof(Channel) == 8, "Echo channel layout");
static_assert(sizeof(MixerFunction) == FunctionBytes, "Echo mixer layout");
static_assert(offsetof(MixerFunction, data) == 16, "Echo union offset");
static_assert(sizeof(AsioPipeRequest) == 16 && sizeof(AsioBufferRequest) == 16,
              "ASIO pipe/buffer requests");
static_assert(sizeof(AsioPositionRequest) == 12 && sizeof(AsioChannelRequest) == 8,
              "ASIO position/channel requests");
}
