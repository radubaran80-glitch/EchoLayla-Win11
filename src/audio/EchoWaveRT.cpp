// SPDX-License-Identifier: GPL-2.0-or-later
// Windows PortCls projection of the real Echo DSP backend.
// Position and transport are exclusively supplied by the backend, never simulated.
#include <ntddk.h>
#include <initguid.h>
#include <portcls.h>
#include "../EchoBackend.h"
#include "FormatPolicy.h"

namespace {
constexpr ULONG PoolTag = 'AwLE';
constexpr ULONG StreamPin = 0;
constexpr ULONG BridgePin = 1;

struct ParsedFormat {
    ULONG rate;
    USHORT bits;
    USHORT channels;
    USHORT blockAlign;
};

bool GuidMatches(REFGUID requested, REFGUID actual)
{
    return IsEqualGUID(requested, actual) || IsEqualGUID(requested, GUID_NULL);
}

NTSTATUS ParseFormat(PKSDATAFORMAT data, ParsedFormat* output)
{
    if (!data || !output || data->FormatSize < sizeof(KSDATAFORMAT_WAVEFORMATEX))
        return STATUS_INVALID_PARAMETER;
    if (!IsEqualGUID(data->MajorFormat, KSDATAFORMAT_TYPE_AUDIO) ||
        !IsEqualGUID(data->SubFormat, KSDATAFORMAT_SUBTYPE_PCM) ||
        !IsEqualGUID(data->Specifier, KSDATAFORMAT_SPECIFIER_WAVEFORMATEX))
        return STATUS_NO_MATCH;

    const auto* wave = &reinterpret_cast<PKSDATAFORMAT_WAVEFORMATEX>(data)->WaveFormatEx;
    ULONG validBits = wave->wBitsPerSample;
    ULONG channelMask = 0;
    if (wave->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
        if (wave->cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX) ||
            data->FormatSize < sizeof(KSDATAFORMAT_WAVEFORMATEXTENSIBLE))
            return STATUS_INVALID_PARAMETER;
        const auto* extended = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wave);
        if (!IsEqualGUID(extended->SubFormat, KSDATAFORMAT_SUBTYPE_PCM))
            return STATUS_NO_MATCH;
        validBits = extended->Samples.wValidBitsPerSample;
        channelMask = extended->dwChannelMask;
    } else if (wave->wFormatTag != WAVE_FORMAT_PCM || wave->cbSize != 0) {
        return STATUS_NO_MATCH;
    }
    if (!EchoAudioPolicy::PcmValid(wave->nSamplesPerSec, wave->wBitsPerSample,
            validBits, wave->nChannels, wave->nBlockAlign, wave->nAvgBytesPerSec,
            channelMask))
        return STATUS_NO_MATCH;
    if (data->SampleSize != 0 && data->SampleSize != wave->nBlockAlign)
        return STATUS_NO_MATCH;
    output->rate = wave->nSamplesPerSec;
    output->bits = wave->wBitsPerSample;
    output->channels = wave->nChannels;
    output->blockAlign = wave->nBlockAlign;
    return STATUS_SUCCESS;
}

// Discrete ranges deliberately avoid advertising unsupported intermediate rates
// and 24-bit packed formats. The DSP's 24-bit samples use a 32-bit container.
#define ECHO_RANGE(bits, rate) { {sizeof(KSDATARANGE_AUDIO), 0, 0, 0, \
    STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO), STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM), \
    STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)}, 2, bits, bits, rate, rate }
KSDATARANGE_AUDIO AudioRanges[] = {
    ECHO_RANGE(16, 44100), ECHO_RANGE(16, 48000),
    ECHO_RANGE(32, 44100), ECHO_RANGE(32, 48000)
};
#undef ECHO_RANGE
PKSDATARANGE AudioRangePointers[] = {
    &AudioRanges[0].DataRange, &AudioRanges[1].DataRange,
    &AudioRanges[2].DataRange, &AudioRanges[3].DataRange
};
KSDATARANGE AnalogRange = {
    sizeof(KSDATARANGE), 0, 0, 0, STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
    STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG), STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE)
};
PKSDATARANGE AnalogRanges[] = { &AnalogRange };

PCPIN_DESCRIPTOR RenderWavePins[] = {
    {1, 1, 0, nullptr, {0, nullptr, 0, nullptr, RTL_NUMBER_OF(AudioRangePointers),
        AudioRangePointers, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK,
        &KSCATEGORY_AUDIO, nullptr, 0}},
    {0, 0, 0, nullptr, {0, nullptr, 0, nullptr, 1, AnalogRanges,
        KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE, &KSCATEGORY_AUDIO, nullptr, 0}}
};
PCPIN_DESCRIPTOR CaptureWavePins[] = {
    {1, 1, 0, nullptr, {0, nullptr, 0, nullptr, RTL_NUMBER_OF(AudioRangePointers),
        AudioRangePointers, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SINK,
        &KSCATEGORY_AUDIO, nullptr, 0}},
    {0, 0, 0, nullptr, {0, nullptr, 0, nullptr, 1, AnalogRanges,
        KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_NONE, &KSCATEGORY_AUDIO, nullptr, 0}}
};
PCCONNECTION_DESCRIPTOR RenderWaveConnections[] = {{PCFILTER_NODE, 0, PCFILTER_NODE, 1}};
PCCONNECTION_DESCRIPTOR CaptureWaveConnections[] = {{PCFILTER_NODE, 1, PCFILTER_NODE, 0}};
const GUID RenderCategories[] = {
    STATICGUIDOF(KSCATEGORY_AUDIO), STATICGUIDOF(KSCATEGORY_RENDER),
    STATICGUIDOF(KSCATEGORY_REALTIME)
};
const GUID CaptureCategories[] = {
    STATICGUIDOF(KSCATEGORY_AUDIO), STATICGUIDOF(KSCATEGORY_CAPTURE),
    STATICGUIDOF(KSCATEGORY_REALTIME)
};
const GUID TopologyCategories[] = {
    STATICGUIDOF(KSCATEGORY_AUDIO), STATICGUIDOF(KSCATEGORY_TOPOLOGY)
};
PCFILTER_DESCRIPTOR RenderWaveFilter = {
    0, nullptr, sizeof(PCPIN_DESCRIPTOR), 2, RenderWavePins,
    sizeof(PCNODE_DESCRIPTOR), 0, nullptr, 1, RenderWaveConnections,
    RTL_NUMBER_OF(RenderCategories), RenderCategories
};
PCFILTER_DESCRIPTOR CaptureWaveFilter = {
    0, nullptr, sizeof(PCPIN_DESCRIPTOR), 2, CaptureWavePins,
    sizeof(PCNODE_DESCRIPTOR), 0, nullptr, 1, CaptureWaveConnections,
    RTL_NUMBER_OF(CaptureCategories), CaptureCategories
};

PCPIN_DESCRIPTOR RenderTopologyPins[] = {
    {0, 0, 0, nullptr, {0, nullptr, 0, nullptr, 1, AnalogRanges,
        KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_NONE, &KSCATEGORY_AUDIO, nullptr, 0}},
    {0, 0, 0, nullptr, {0, nullptr, 0, nullptr, 1, AnalogRanges,
        KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE, &KSNODETYPE_SPEAKER, nullptr, 0}}
};
PCPIN_DESCRIPTOR CaptureTopologyPins[] = {
    {0, 0, 0, nullptr, {0, nullptr, 0, nullptr, 1, AnalogRanges,
        KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_NONE, &KSNODETYPE_LINE_CONNECTOR,
        &KSAUDFNAME_LINE_IN, 0}},
    {0, 0, 0, nullptr, {0, nullptr, 0, nullptr, 1, AnalogRanges,
        KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE, &KSCATEGORY_AUDIO, nullptr, 0}}
};
PCCONNECTION_DESCRIPTOR TopologyConnections[] = {{PCFILTER_NODE, 0, PCFILTER_NODE, 1}};
PCFILTER_DESCRIPTOR RenderTopologyFilter = {
    0, nullptr, sizeof(PCPIN_DESCRIPTOR), 2, RenderTopologyPins,
    sizeof(PCNODE_DESCRIPTOR), 0, nullptr, 1, TopologyConnections,
    RTL_NUMBER_OF(TopologyCategories), TopologyCategories
};
PCFILTER_DESCRIPTOR CaptureTopologyFilter = {
    0, nullptr, sizeof(PCPIN_DESCRIPTOR), 2, CaptureTopologyPins,
    sizeof(PCNODE_DESCRIPTOR), 0, nullptr, 1, TopologyConnections,
    RTL_NUMBER_OF(TopologyCategories), TopologyCategories
};

NTSTATUS AnalogIntersection(PKSDATARANGE requested, PKSDATARANGE matching,
    ULONG bytes, PVOID output, PULONG required)
{
    if (!required) return STATUS_INVALID_PARAMETER;
    *required = 0;
    if (!requested || !matching || requested->FormatSize < sizeof(KSDATARANGE) ||
        matching->FormatSize < sizeof(KSDATARANGE)) return STATUS_INVALID_PARAMETER;
    if (!GuidMatches(requested->MajorFormat, AnalogRange.MajorFormat) ||
        !GuidMatches(requested->SubFormat, AnalogRange.SubFormat) ||
        !GuidMatches(requested->Specifier, AnalogRange.Specifier) ||
        !IsEqualGUID(matching->SubFormat, AnalogRange.SubFormat)) return STATUS_NO_MATCH;
    *required = sizeof(KSDATAFORMAT);
    if (bytes == 0) return STATUS_BUFFER_OVERFLOW;
    if (bytes < *required) return STATUS_BUFFER_TOO_SMALL;
    if (!output) return STATUS_INVALID_PARAMETER;
    RtlCopyMemory(output, &AnalogRange, sizeof(AnalogRange));
    return STATUS_SUCCESS;
}

NTSTATUS AudioIntersection(PKSDATARANGE requested, PKSDATARANGE matching,
    ULONG bytes, PVOID output, PULONG required)
{
    if (!required) return STATUS_INVALID_PARAMETER;
    *required = 0;
    if (!requested || !matching || requested->FormatSize < sizeof(KSDATARANGE) ||
        matching->FormatSize < sizeof(KSDATARANGE_AUDIO)) return STATUS_INVALID_PARAMETER;
    if (!GuidMatches(requested->MajorFormat, KSDATAFORMAT_TYPE_AUDIO) ||
        !GuidMatches(requested->SubFormat, KSDATAFORMAT_SUBTYPE_PCM) ||
        !GuidMatches(requested->Specifier, KSDATAFORMAT_SPECIFIER_WAVEFORMATEX))
        return STATUS_NO_MATCH;
    const auto* driverRange = reinterpret_cast<PKSDATARANGE_AUDIO>(matching);
    ULONG minimumRate = driverRange->MinimumSampleFrequency;
    ULONG maximumRate = driverRange->MaximumSampleFrequency;
    ULONG minimumBits = driverRange->MinimumBitsPerSample;
    ULONG maximumBits = driverRange->MaximumBitsPerSample;
    if (requested->FormatSize >= sizeof(KSDATARANGE_AUDIO)) {
        const auto* client = reinterpret_cast<PKSDATARANGE_AUDIO>(requested);
        if (client->MaximumChannels < 2) return STATUS_NO_MATCH;
        minimumRate = max(minimumRate, client->MinimumSampleFrequency);
        maximumRate = min(maximumRate, client->MaximumSampleFrequency);
        minimumBits = max(minimumBits, client->MinimumBitsPerSample);
        maximumBits = min(maximumBits, client->MaximumBitsPerSample);
    } else if (requested->FormatSize != sizeof(KSDATARANGE)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (minimumRate > maximumRate || minimumBits > maximumBits) return STATUS_NO_MATCH;
    const ULONG rate = minimumRate <= 48000 && maximumRate >= 48000 ? 48000 :
        (minimumRate <= 44100 && maximumRate >= 44100 ? 44100 : 0);
    const USHORT bits = minimumBits <= 32 && maximumBits >= 32 ? 32 :
        (minimumBits <= 16 && maximumBits >= 16 ? 16 : 0);
    if (!rate || !bits) return STATUS_NO_MATCH;
    *required = sizeof(KSDATAFORMAT_WAVEFORMATEXTENSIBLE);
    if (!bytes) return STATUS_BUFFER_OVERFLOW;
    if (bytes < *required) return STATUS_BUFFER_TOO_SMALL;
    if (!output) return STATUS_INVALID_PARAMETER;
    auto* result = reinterpret_cast<PKSDATAFORMAT_WAVEFORMATEXTENSIBLE>(output);
    RtlZeroMemory(result, sizeof(*result));
    result->DataFormat.FormatSize = sizeof(*result);
    result->DataFormat.SampleSize = 2 * (bits / 8);
    result->DataFormat.MajorFormat = KSDATAFORMAT_TYPE_AUDIO;
    result->DataFormat.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    result->DataFormat.Specifier = KSDATAFORMAT_SPECIFIER_WAVEFORMATEX;
    auto& wave = result->WaveFormatExt;
    wave.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    wave.Format.nChannels = 2;
    wave.Format.nSamplesPerSec = rate;
    wave.Format.nBlockAlign = static_cast<USHORT>(2 * bits / 8);
    wave.Format.nAvgBytesPerSec = rate * wave.Format.nBlockAlign;
    wave.Format.wBitsPerSample = bits;
    wave.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    wave.Samples.wValidBitsPerSample = bits == 32 ? 24 : bits;
    wave.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    wave.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    return STATUS_SUCCESS;
}

#define ECHO_ALLOCATION_MEMBERS \
    void* operator new(size_t bytes) noexcept { \
        return ExAllocatePool2(POOL_FLAG_NON_PAGED, bytes, PoolTag); } \
    void operator delete(void* pointer) noexcept { if (pointer) ExFreePoolWithTag(pointer, PoolTag); }

class WaveStream final : public IMiniportWaveRTStream {
public:
    ECHO_ALLOCATION_MEMBERS
    explicit WaveStream(EchoBackend* backend) : backend_(backend) { EchoBackendAddRef(backend_); }
    ~WaveStream() { if (stream_) EchoCloseStream(stream_); EchoBackendRelease(backend_); }
    NTSTATUS Initialize(bool capture, PKSDATAFORMAT format) {
        auto status = ParseFormat(format, &format_);
        if (!NT_SUCCESS(status)) return status;
        return EchoOpenStream(backend_, capture, format_.rate, format_.bits,
                              format_.channels, &stream_);
    }
    STDMETHODIMP_(NTSTATUS) QueryInterface(REFIID iid, PVOID* object) override {
        if (!object) return STATUS_INVALID_PARAMETER;
        *object = nullptr;
        if (!IsEqualGUID(iid, IID_IUnknown) && !IsEqualGUID(iid, IID_IMiniportWaveRTStream))
            return STATUS_NOINTERFACE;
        *object = static_cast<IMiniportWaveRTStream*>(this); AddRef(); return STATUS_SUCCESS;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&references_); }
    STDMETHODIMP_(ULONG) Release() override {
        const auto remaining = InterlockedDecrement(&references_);
        if (!remaining) delete this;
        return remaining;
    }
    STDMETHODIMP_(NTSTATUS) SetFormat(PKSDATAFORMAT data) override {
        ParsedFormat proposed{};
        const auto status = ParseFormat(data, &proposed);
        if (!NT_SUCCESS(status)) return status;
        // Reopening, rather than silently changing a live device clock, is required.
        if (proposed.rate != format_.rate || proposed.bits != format_.bits ||
            proposed.channels != format_.channels) return STATUS_NOT_SUPPORTED;
        return STATUS_SUCCESS;
    }
    STDMETHODIMP_(NTSTATUS) SetState(KSSTATE state) override {
        if (state < KSSTATE_STOP || state > KSSTATE_RUN || !stream_) return STATUS_INVALID_PARAMETER;
        if ((state == KSSTATE_PAUSE || state == KSSTATE_RUN) && !mdl_)
            return STATUS_INVALID_DEVICE_STATE;
        return EchoSetState(stream_, state);
    }
    STDMETHODIMP_(NTSTATUS) GetPosition(PKSAUDIO_POSITION position) override {
        if (!position || !stream_) return STATUS_INVALID_PARAMETER;
        RtlZeroMemory(position, sizeof(*position));
        return EchoGetPosition(stream_, position);
    }
    STDMETHODIMP_(NTSTATUS) AllocateAudioBuffer(ULONG requested, PMDL* mdl,
        ULONG* actual, ULONG* offset, MEMORY_CACHING_TYPE* cache) override {
        if (!mdl || !actual || !offset || !cache) return STATUS_INVALID_PARAMETER;
        *mdl = nullptr; *actual = 0; *offset = 0; *cache = MmCached;
        if (!stream_ || mdl_) return STATUS_INVALID_DEVICE_STATE;
        if (!EchoAudioPolicy::BufferRequestValid(requested, format_.blockAlign))
            return STATUS_INVALID_PARAMETER;
        PMDL allocated = nullptr;
        ULONG allocatedSize = 0;
        MEMORY_CACHING_TYPE cacheType = MmCached;
        auto status = EchoAllocateBuffer(stream_, requested, &allocated, &allocatedSize, &cacheType);
        if (!NT_SUCCESS(status)) return status;
        // A broken backend allocation must not be exposed as a user mapping.
        if (!allocated || allocatedSize < requested || allocatedSize > EchoAudioPolicy::MaxBufferBytes ||
            allocatedSize % format_.blockAlign != 0 || MmGetMdlByteOffset(allocated) != 0 ||
            MmGetMdlByteCount(allocated) < allocatedSize) {
            EchoFreeBuffer(stream_); return STATUS_INVALID_BUFFER_SIZE;
        }
        mdl_ = allocated; bufferBytes_ = allocatedSize;
        *mdl = allocated; *actual = allocatedSize; *cache = cacheType;
        return STATUS_SUCCESS;
    }
    STDMETHODIMP_(VOID) FreeAudioBuffer(PMDL mdl, ULONG bytes) override {
        UNREFERENCED_PARAMETER(bytes);
        if (!stream_ || !mdl_) return;
        // PortCls returns the MDL we allocated. A mismatched MDL is never freed.
        if (mdl && mdl != mdl_) return;
        EchoFreeBuffer(stream_); mdl_ = nullptr; bufferBytes_ = 0;
    }
    STDMETHODIMP_(VOID) GetHWLatency(KSRTAUDIO_HWLATENCY* latency) override {
        if (!latency) return;
        RtlZeroMemory(latency, sizeof(*latency));
        if (stream_) EchoGetHardwareLatency(stream_, latency);
    }
    STDMETHODIMP_(NTSTATUS) GetPositionRegister(KSRTAUDIO_HWREGISTER* reg) override {
        if (!reg) return STATUS_INVALID_PARAMETER;
        RtlZeroMemory(reg, sizeof(*reg)); return STATUS_NOT_SUPPORTED;
    }
    STDMETHODIMP_(NTSTATUS) GetClockRegister(KSRTAUDIO_HWREGISTER* reg) override {
        if (!reg) return STATUS_INVALID_PARAMETER;
        RtlZeroMemory(reg, sizeof(*reg)); return STATUS_NOT_SUPPORTED;
    }
private:
    volatile LONG references_ = 1;
    EchoBackend* backend_ = nullptr;
    EchoStream* stream_ = nullptr;
    ParsedFormat format_{};
    PMDL mdl_ = nullptr;
    ULONG bufferBytes_ = 0;
};

class WaveMiniport final : public IMiniportWaveRT {
public:
    ECHO_ALLOCATION_MEMBERS
    WaveMiniport(EchoBackend* backend, bool capture) : backend_(backend), capture_(capture) {
        EchoBackendAddRef(backend_);
    }
    ~WaveMiniport() { EchoBackendRelease(backend_); }
    STDMETHODIMP_(NTSTATUS) QueryInterface(REFIID iid, PVOID* object) override {
        if (!object) return STATUS_INVALID_PARAMETER;
        *object = nullptr;
        if (!IsEqualGUID(iid, IID_IUnknown) && !IsEqualGUID(iid, IID_IMiniport) &&
            !IsEqualGUID(iid, IID_IMiniportWaveRT)) return STATUS_NOINTERFACE;
        *object = static_cast<IMiniportWaveRT*>(this); AddRef(); return STATUS_SUCCESS;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&references_); }
    STDMETHODIMP_(ULONG) Release() override {
        const auto remaining = InterlockedDecrement(&references_);
        if (!remaining) delete this;
        return remaining;
    }
    STDMETHODIMP_(NTSTATUS) GetDescription(PPCFILTER_DESCRIPTOR* description) override {
        if (!description) return STATUS_INVALID_PARAMETER;
        *description = capture_ ? &CaptureWaveFilter : &RenderWaveFilter;
        return STATUS_SUCCESS;
    }
    STDMETHODIMP_(NTSTATUS) DataRangeIntersection(ULONG pin, PKSDATARANGE requested,
        PKSDATARANGE matching, ULONG bytes, PVOID output, PULONG required) override {
        if (pin == StreamPin) return AudioIntersection(requested, matching, bytes, output, required);
        if (pin == BridgePin) return AnalogIntersection(requested, matching, bytes, output, required);
        if (required) *required = 0;
        return STATUS_INVALID_PARAMETER;
    }
    STDMETHODIMP_(NTSTATUS) Init(PUNKNOWN unknown, PRESOURCELIST resources, PPORTWAVERT port) override {
        UNREFERENCED_PARAMETER(unknown); UNREFERENCED_PARAMETER(resources);
        if (!port) return STATUS_INVALID_PARAMETER;
        if (initialized_) return STATUS_INVALID_DEVICE_STATE;
        initialized_ = true;
        return STATUS_SUCCESS;
    }
    STDMETHODIMP_(NTSTATUS) NewStream(PMINIPORTWAVERTSTREAM* result,
        PPORTWAVERTSTREAM portStream, ULONG pin, BOOLEAN capture, PKSDATAFORMAT format) override {
        if (!result) return STATUS_INVALID_PARAMETER;
        *result = nullptr;
        if (!initialized_ || !portStream) return STATUS_INVALID_DEVICE_STATE;
        if (pin != StreamPin || (capture != FALSE) != capture_) return STATUS_INVALID_PARAMETER;
        auto* stream = new WaveStream(backend_);
        if (!stream) return STATUS_INSUFFICIENT_RESOURCES;
        const auto status = stream->Initialize(capture_, format);
        if (!NT_SUCCESS(status)) { stream->Release(); return status; }
        *result = stream;
        return STATUS_SUCCESS;
    }
    STDMETHODIMP_(NTSTATUS) GetDeviceDescription(PDEVICE_DESCRIPTION description) override {
        if (!description) return STATUS_INVALID_PARAMETER;
        RtlZeroMemory(description, sizeof(*description));
        description->Version = DEVICE_DESCRIPTION_VERSION3;
        description->Master = TRUE;
        description->ScatterGather = TRUE;
        description->InterfaceType = PCIBus;
        description->DmaWidth = Width32Bits;
        description->DmaSpeed = Compatible;
        description->MaximumLength = EchoAudioPolicy::MaxBufferBytes;
        description->DmaAddressWidth = 32;
        return STATUS_SUCCESS;
    }
private:
    volatile LONG references_ = 1;
    EchoBackend* backend_;
    bool capture_;
    bool initialized_ = false;
};

class TopologyMiniport final : public IMiniportTopology {
public:
    ECHO_ALLOCATION_MEMBERS
    TopologyMiniport(EchoBackend* backend, bool capture) : backend_(backend), capture_(capture) {
        EchoBackendAddRef(backend_);
    }
    ~TopologyMiniport() { EchoBackendRelease(backend_); }
    STDMETHODIMP_(NTSTATUS) QueryInterface(REFIID iid, PVOID* object) override {
        if (!object) return STATUS_INVALID_PARAMETER;
        *object = nullptr;
        if (!IsEqualGUID(iid, IID_IUnknown) && !IsEqualGUID(iid, IID_IMiniport) &&
            !IsEqualGUID(iid, IID_IMiniportTopology)) return STATUS_NOINTERFACE;
        *object = static_cast<IMiniportTopology*>(this); AddRef(); return STATUS_SUCCESS;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&references_); }
    STDMETHODIMP_(ULONG) Release() override {
        const auto remaining = InterlockedDecrement(&references_);
        if (!remaining) delete this;
        return remaining;
    }
    STDMETHODIMP_(NTSTATUS) GetDescription(PPCFILTER_DESCRIPTOR* description) override {
        if (!description) return STATUS_INVALID_PARAMETER;
        *description = capture_ ? &CaptureTopologyFilter : &RenderTopologyFilter;
        return STATUS_SUCCESS;
    }
    STDMETHODIMP_(NTSTATUS) DataRangeIntersection(ULONG pin, PKSDATARANGE requested,
        PKSDATARANGE matching, ULONG bytes, PVOID output, PULONG required) override {
        if (pin > 1) { if (required) *required = 0; return STATUS_INVALID_PARAMETER; }
        return AnalogIntersection(requested, matching, bytes, output, required);
    }
    STDMETHODIMP_(NTSTATUS) Init(PUNKNOWN unknown, PRESOURCELIST resources, PPORTTOPOLOGY port) override {
        UNREFERENCED_PARAMETER(unknown); UNREFERENCED_PARAMETER(resources);
        if (!port) return STATUS_INVALID_PARAMETER;
        if (initialized_) return STATUS_INVALID_DEVICE_STATE;
        initialized_ = true;
        return STATUS_SUCCESS;
    }
private:
    volatile LONG references_ = 1;
    EchoBackend* backend_;
    bool capture_;
    bool initialized_ = false;
};
}

NTSTATUS EchoCreateWaveMiniport(EchoBackend* backend, bool capture, PUNKNOWN* miniport)
{
    if (!miniport) return STATUS_INVALID_PARAMETER;
    *miniport = nullptr;
    if (!backend) return STATUS_INVALID_PARAMETER;
    auto* result = new WaveMiniport(backend, capture);
    if (!result) return STATUS_INSUFFICIENT_RESOURCES;
    *miniport = static_cast<IMiniportWaveRT*>(result);
    return STATUS_SUCCESS;
}

NTSTATUS EchoCreateTopologyMiniport(EchoBackend* backend, bool capture, PUNKNOWN* miniport)
{
    if (!miniport) return STATUS_INVALID_PARAMETER;
    *miniport = nullptr;
    if (!backend) return STATUS_INVALID_PARAMETER;
    auto* result = new TopologyMiniport(backend, capture);
    if (!result) return STATUS_INSUFFICIENT_RESOURCES;
    *miniport = static_cast<IMiniportTopology*>(result);
    return STATUS_SUCCESS;
}
