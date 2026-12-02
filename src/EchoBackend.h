// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <portcls.h>

struct EchoBackend;
struct EchoStream;

NTSTATUS EchoCreateBackend(PDEVICE_OBJECT fdo, PRESOURCELIST resources,
                           EchoBackend** backend);
void EchoShutdownBackend(EchoBackend* backend, bool surpriseRemoval);
PUNKNOWN EchoBackendUnknown(EchoBackend* backend);
NTSTATUS EchoControlCreate(EchoBackend* backend, void** context);
void EchoControlCleanup(void* context);
void EchoControlClose(void* context);
NTSTATUS EchoControlIoctl(void* context, ULONG code, void* buffer,
                          ULONG inputBytes, ULONG outputBytes, ULONG_PTR* returned);

void EchoBackendAddRef(EchoBackend* backend);
void EchoBackendRelease(EchoBackend* backend);
NTSTATUS EchoOpenStream(EchoBackend* backend, bool capture, ULONG rate,
                        USHORT bits, USHORT channels, EchoStream** stream);
void EchoCloseStream(EchoStream* stream);
NTSTATUS EchoAllocateBuffer(EchoStream* stream, ULONG requested, PMDL* mdl,
                            ULONG* actual, MEMORY_CACHING_TYPE* cache);
void EchoFreeBuffer(EchoStream* stream);
NTSTATUS EchoSetState(EchoStream* stream, KSSTATE state);
NTSTATUS EchoGetPosition(EchoStream* stream, KSAUDIO_POSITION* position);
void EchoGetHardwareLatency(EchoStream* stream, KSRTAUDIO_HWLATENCY* latency);

// Polling WaveRT, stereo analog input/output 1-2, 44.1/48 kHz, PCM16/PCM32.
// Functions are implemented by the real Echo DSP transport, never a fake clock.
NTSTATUS EchoCreateWaveMiniport(EchoBackend* backend, bool capture,
                                PUNKNOWN* miniport);
NTSTATUS EchoCreateTopologyMiniport(EchoBackend* backend, bool capture,
                                    PUNKNOWN* miniport);
