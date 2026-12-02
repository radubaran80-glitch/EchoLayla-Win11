#include "EchoLegacyIoctl.h"
#include "C3g.h"

const GUID GUID_ECHO_LEGACY_CONTROL =
    {0x9781a3c4, 0xffb1, 0x45ac, {0xb4, 0x7c, 0x96, 0x5c, 0xa3, 0x48, 0x2c, 0x90}};

static_assert(sizeof(BOOL) == 4 && sizeof(ECHOSTATUS) == 4, "Windows wire scalar widths");
static_assert(sizeof(ECHOGALS_CAPS) == EchoLegacyAbi::CapsBytes, "8.6 capabilities ABI");
static_assert(sizeof(MIXER_FUNCTION) == EchoLegacyAbi::FunctionBytes, "8.6 mixer ABI");
static_assert(sizeof(ECHO_POLLED_STUFF) == EchoLegacyAbi::PollBytes, "8.6 polling ABI");
static_assert(sizeof(MIXER_NOTIFY) == EchoLegacyAbi::NotifyBytes, "8.6 notification ABI");
static_assert(FIELD_OFFSET(MIXER_MULTI_FUNCTION, MixerFunction) == 4, "batch offset");
static_assert(FIELD_OFFSET(MIXER_MULTI_NOTIFY, Notifies) == 8, "notification offset");

static NTSTATUS EchoStatus(ECHOSTATUS status) {
    switch (status) {
    case ECHOSTATUS_OK: return STATUS_SUCCESS;
    case ECHOSTATUS_NO_MEM: return STATUS_INSUFFICIENT_RESOURCES;
    case ECHOSTATUS_NOT_SUPPORTED: return STATUS_NOT_SUPPORTED;
    case ECHOSTATUS_DSP_DEAD:
    case ECHOSTATUS_NO_3G_BOX:
    case ECHOSTATUS_MIXER_DISABLED: return STATUS_DEVICE_NOT_READY;
    case ECHOSTATUS_DSP_TIMEOUT: return STATUS_IO_TIMEOUT;
    case ECHOSTATUS_BUSY: return STATUS_DEVICE_BUSY;
    default: return STATUS_INVALID_PARAMETER;
    }
}

NTSTATUS EchoLegacyOpen(C3g* card, EchoLegacyHandleContext* context) {
    if (!card || !context) return STATUS_INVALID_PARAMETER;
    if (context->MixerOpen) return STATUS_SUCCESS;
    NUINT cookie = reinterpret_cast<NUINT>(context);
    const ECHOSTATUS result = card->OpenMixer(cookie);
    if (result == ECHOSTATUS_OK) {
        context->MixerCookie = cookie;
        context->MixerOpen = TRUE;
    }
    return EchoStatus(result);
}

NTSTATUS EchoLegacyClose(C3g* card, EchoLegacyHandleContext* context) {
    if (!context) return STATUS_INVALID_PARAMETER;
    if (!context->MixerOpen) return STATUS_SUCCESS;
    if (!card) return STATUS_DEVICE_NOT_READY;
    const ECHOSTATUS result = card->CloseMixer(context->MixerCookie);
    if (result == ECHOSTATUS_OK) {
        context->MixerCookie = 0;
        context->MixerOpen = FALSE;
    }
    return EchoStatus(result);
}

static bool IsBool(BOOL value) { return value == 0 || value == 1; }
static bool InRange(INT32 value, INT32 lo, INT32 hi) { return value >= lo && value <= hi; }
static bool IsBus(const MIXER_FUNCTION& f, const ECHOGALS_CAPS& c) {
    return (f.Channel.dwType == ECHO_BUS_OUT && f.Channel.wChannel < c.wNumBussesOut) ||
           (f.Channel.dwType == ECHO_BUS_IN && f.Channel.wChannel < c.wNumBussesIn);
}
static bool BusHasControl(const MIXER_FUNCTION& f, const ECHOGALS_CAPS& c, DWORD control) {
    if (!IsBus(f,c)) return false;
    const DWORD capabilities = f.Channel.dwType == ECHO_BUS_OUT ?
        c.dwBusOutCaps[f.Channel.wChannel] : c.dwBusInCaps[f.Channel.wChannel];
    return (capabilities & control) != 0;
}
static bool IsPipeOut(const MIXER_FUNCTION& f, const ECHOGALS_CAPS& c) {
    return f.Channel.dwType == ECHO_PIPE_OUT && f.Channel.wChannel < c.wNumPipesOut &&
        f.Data.PipeOut.wBusOut < c.wNumBussesOut &&
        (c.fHasVmixer || f.Channel.wChannel == f.Data.PipeOut.wBusOut);
}
static bool IsMonitor(const MIXER_FUNCTION& f, const ECHOGALS_CAPS& c) {
    return f.Channel.dwType == ECHO_MONITOR && f.Channel.wChannel < c.wNumBussesIn &&
        f.Data.Monitor.wBusOut < c.wNumBussesOut;
}

// Validate the WHOLE batch before calling the old library: some of its setters
// index arrays directly. No unknown tag or out-of-range channel reaches it.
static NTSTATUS ValidateFunction(const MIXER_FUNCTION& f, const ECHOGALS_CAPS& c) {
    bool valid = true;
    switch (f.iFunction) {
    case MXF_GET_LEVEL: case MXF_GET_MUTE:
        valid = IsBus(f,c) || IsPipeOut(f,c); break;
    case MXF_SET_LEVEL: {
        valid = BusHasControl(f,c,ECHOCAPS_GAIN) || IsPipeOut(f,c);
        const bool input = f.Channel.dwType == ECHO_BUS_IN;
        const INT32 level = f.Channel.dwType == ECHO_PIPE_OUT ? f.Data.PipeOut.Data.iLevel : f.Data.iLevel;
        valid = valid && InRange(level, input ? -25*256 : -128*256, input ? 25*256 : 6*256);
        break;
    }
    case MXF_SET_MUTE:
        valid = (BusHasControl(f,c,ECHOCAPS_MUTE) || IsPipeOut(f,c)) &&
            IsBool(f.Channel.dwType == ECHO_PIPE_OUT ? f.Data.PipeOut.Data.bMuteOn : f.Data.bMuteOn); break;
    case MXF_GET_NOMINAL: valid = IsBus(f,c); break;
    case MXF_SET_NOMINAL:
        valid = BusHasControl(f,c,ECHOCAPS_NOMINAL_LEVEL) && (f.Data.iNominal == -10 || f.Data.iNominal == 4); break;
    case MXF_GET_MONITOR: case MXF_GET_MONITOR_MUTE: case MXF_GET_MONITOR_PAN:
        valid = IsMonitor(f,c); break;
    case MXF_SET_MONITOR:
        valid = IsMonitor(f,c) && InRange(f.Data.Monitor.Data.iLevel, -128*256, 6*256); break;
    case MXF_SET_MONITOR_MUTE:
        valid = IsMonitor(f,c) && IsBool(f.Data.Monitor.Data.bMuteOn); break;
    case MXF_SET_MONITOR_PAN:
        valid = IsMonitor(f,c) && InRange(f.Data.Monitor.Data.iPan, 0, MAX_MIXER_PAN); break;
    case MXF_GET_PAN: valid = c.fHasVmixer && IsPipeOut(f,c); break;
    case MXF_SET_PAN:
        valid = c.fHasVmixer && IsPipeOut(f,c) && InRange(f.Data.PipeOut.Data.iPan,0,MAX_MIXER_PAN); break;
    case MXF_SET_INPUT_CLOCK:
        // Initial WaveRT backend has no MIDI/MTC transport support. Do not arm
        // MTC or switch to an unvalidated external clock from the legacy UI.
        valid = f.Data.wClock == ECHO_CLOCK_INTERNAL; break;
    case MXF_SET_OUTPUT_CLOCK:
        valid = f.Data.wClock < 32 && (c.dwOutClockTypes & (1UL << f.Data.wClock)); break;
    case MXF_SET_DIGITAL_MODE:
        valid = f.Data.iDigMode >= 0 && f.Data.iDigMode < 32 && (c.dwDigitalModes & (1UL << f.Data.iDigMode)); break;
    case MXF_SET_METERS_ON: valid = IsBool(f.Data.bMetersOn); break;
    case MXF_SET_PROF_SPDIF: valid = IsBool(f.Data.bProfSpdif); break;
    case MXF_SET_FLAGS:
        // The old core silently ignores SetAudioSampleRate when locked. The
        // initial WaveRT backend has no locked-rate negotiation, so do not let
        // a console leave it accepting a stream at the wrong hardware rate.
        return STATUS_NOT_SUPPORTED;
    case MXF_CLEAR_FLAGS:
        valid = !(f.Data.wFlags & ~ECHOGALS_FLAG_SAMPLE_RATE_LOCKED); break;
    case MXF_SET_SAMPLERATE_LOCK:
        return STATUS_NOT_SUPPORTED;
    case MXF_GET_AUDIO_LATENCY:
        valid = f.Data.Latency.wIsInput <= 1 && f.Data.Latency.wPipe <
            (f.Data.Latency.wIsInput ? c.wNumPipesIn : c.wNumPipesOut); break;
#ifdef MIDI_SUPPORT
    case MXF_GET_MIDI_IN_ACTIVITY: case MXF_GET_MIDI_OUT_ACTIVITY: break;
#endif
#ifdef DIGITAL_INPUT_AUTO_MUTE_SUPPORT
    case MXF_GET_DIG_IN_AUTO_MUTE: break;
    case MXF_SET_DIG_IN_AUTO_MUTE: valid = IsBool(f.Data.fDigitalInAutoMute); break;
#endif
#ifdef PHANTOM_POWER_CONTROL
    case MXF_GET_PHANTOM_POWER: break;
    case MXF_SET_PHANTOM_POWER: valid = IsBool(f.Data.fPhantomPower); break;
#endif
    case MXF_GET_CAPS: case MXF_GET_INPUT_CLOCK: case MXF_GET_OUTPUT_CLOCK:
    case MXF_GET_METERS: case MXF_GET_METERS_ON: case MXF_GET_PROF_SPDIF:
    case MXF_GET_FLAGS: case MXF_GET_SAMPLERATE_LOCK: case MXF_GET_SAMPLERATE:
    case MXF_GET_DIGITAL_MODE: case MXF_GET_CLOCK_DETECT: break;
    default: return STATUS_NOT_SUPPORTED;
    }
    return valid ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

NTSTATUS EchoLegacyDispatch(C3g* card, void* perHandleContext, ULONG code,
    void* buffer, ULONG inLen, ULONG outLen, ULONG_PTR* information) {
    if (!information) return STATUS_INVALID_PARAMETER;
    *information = 0;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if (!card || !perHandleContext) return STATUS_DEVICE_NOT_READY;
    if ((inLen || outLen) && !buffer) return STATUS_INVALID_USER_BUFFER;
    auto* context = static_cast<EchoLegacyHandleContext*>(perHandleContext);
    using namespace EchoLegacyAbi;
    switch (code) {
    case GetVersion:
        if (inLen != 0 || outLen != 4) return STATUS_INVALID_BUFFER_SIZE;
        *static_cast<ULONG*>(buffer) = Version;
        *information = 4; return STATUS_SUCCESS;
    case GetCapabilities: {
        if (inLen != 0 || (outLen != CapsBytes && outLen != 8)) return STATUS_INVALID_BUFFER_SIZE;
        RtlZeroMemory(buffer, outLen);
        if (outLen == 8) {
            auto* values = static_cast<DWORD*>(buffer);
            card->Get3gBoxType(values, values + 1);
        } else {
            const NTSTATUS status = EchoStatus(card->GetCapabilities(static_cast<PECHOGALS_CAPS>(buffer)));
            if (!NT_SUCCESS(status)) return status;
        }
        *information = outLen; return STATUS_SUCCESS;
    }
    case OpenMixer: {
        if (inLen != 0 || outLen != 4) return STATUS_INVALID_BUFFER_SIZE;
        *static_cast<ULONG*>(buffer) = 0;
        const NTSTATUS status = EchoLegacyOpen(card, context);
        if (!NT_SUCCESS(status)) return status;
        // The field is an opaque nonzero token. Never expose a kernel pointer.
        *static_cast<ULONG*>(buffer) = 1;
        *information = 4; return STATUS_SUCCESS;
    }
    case CloseMixer:
        if (inLen != 4 || outLen != 0) return STATUS_INVALID_BUFFER_SIZE;
        return EchoLegacyClose(card, context);
    case PollMixer: {
        if (inLen != 0 || outLen != PollBytes) return STATUS_INVALID_BUFFER_SIZE;
        RtlZeroMemory(buffer, outLen);
        const NTSTATUS status = EchoStatus(card->GetPolledStuff(static_cast<ECHO_POLLED_STUFF*>(buffer), context->MixerCookie));
        if (NT_SUCCESS(status)) *information = outLen;
        return status;
    }
    case GetNotifications: {
        if (inLen < 16 || outLen < 16) return STATUS_INVALID_BUFFER_SIZE;
        auto* request = static_cast<PMIXER_MULTI_NOTIFY>(buffer);
        if (!ValidNotifyEnvelope(inLen,outLen,request->dwCount)) return STATUS_INVALID_BUFFER_SIZE;
        if (!context->MixerOpen) return STATUS_INVALID_DEVICE_STATE;
        const ULONG capacity = request->dwCount;
        RtlZeroMemory(request->Notifies, outLen - 8);
        request->dwUnused = 0;
        const NTSTATUS status = EchoStatus(card->GetControlChanges(request,context->MixerCookie));
        if (!NT_SUCCESS(status)) return status;
        if (request->dwCount > capacity) return STATUS_DATA_ERROR;
        *information = outLen; return STATUS_SUCCESS;
    }
    case MixerMulti: {
        if (inLen < 4 || outLen < 4) return STATUS_INVALID_BUFFER_SIZE;
        auto* request = static_cast<PMIXER_MULTI_FUNCTION>(buffer);
        if (!ValidMixerEnvelope(inLen,outLen,request->iCount)) return STATUS_INVALID_BUFFER_SIZE;
        ECHOGALS_CAPS caps = {};
        NTSTATUS status = EchoStatus(card->GetCapabilities(&caps));
        if (!NT_SUCCESS(status)) return status;
        if (caps.wNumBussesIn > ECHO_MAXAUDIOINPUTS || caps.wNumBussesOut > ECHO_MAXAUDIOOUTPUTS ||
            caps.wNumPipesIn > ECHO_MAXAUDIOINPUTS || caps.wNumPipesOut > ECHO_MAXAUDIOOUTPUTS)
            return STATUS_DATA_ERROR;
        for (INT32 i = 0; i < request->iCount; ++i) {
            auto& f = request->MixerFunction[i];
            if (f.Channel.wCardId != request->MixerFunction[0].Channel.wCardId) return STATUS_INVALID_PARAMETER;
            status = ValidateFunction(f,caps);
            if (!NT_SUCCESS(status)) return status;
            f.RtnStatus = ECHOSTATUS_NOT_SUPPORTED;
        }
        // METHOD_BUFFERED copied the entire equal-length input, so untouched
        // union bytes are caller data, never uninitialized kernel memory.
        // Clear unused capacity nevertheless; only counted functions are live.
        const ULONG used = 4 + static_cast<ULONG>(request->iCount) * FunctionBytes;
        if (used < outLen) RtlZeroMemory(static_cast<PUCHAR>(buffer) + used, outLen - used);
        INT32 returned = 0;
        // Individual hardware errors remain in each RtnStatus as in Echo 8.6.
        const ECHOSTATUS result = card->ProcessMixerMultiFunction(request,returned);
        if (returned < 4 || static_cast<ULONG>(returned) > outLen) return EchoStatus(result) == STATUS_SUCCESS ? STATUS_DATA_ERROR : EchoStatus(result);
        *information = outLen;
        return STATUS_SUCCESS;
    }
    case GetName: {
        if (inLen != 0 || outLen < 256) return STATUS_INVALID_BUFFER_SIZE;
        RtlZeroMemory(buffer, outLen);
        const char* name = card->GetDeviceName();
        if (!name) return STATUS_DEVICE_NOT_READY;
        auto* target = static_cast<char*>(buffer);
        for (ULONG i = 0; i < ECHO_MAXNAMELEN - 1 && name[i]; ++i) target[i] = name[i];
        *information = outLen; return STATUS_SUCCESS;
    }
    case AsioQueryRate:
        if (inLen != 4 || outLen != 4) return STATUS_INVALID_BUFFER_SIZE;
        *static_cast<ULONG*>(buffer) = card->QueryAudioSampleRate(*static_cast<ULONG*>(buffer)) == ECHOSTATUS_OK ? 1 : 0;
        *information = 4; return STATUS_SUCCESS;
    // Streaming mappings, persistent settings and endpoint rebuilds need backend
    // implementations. Returning success here would mislead the old ASIO client.
    default: return STATUS_NOT_SUPPORTED;
    }
}
