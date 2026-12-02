#pragma once
#include <ntddk.h>
#include "EchoLegacyAbi.h"
class C3g;

// Original Console4.exe uses this SetupAPI interface (not KSCATEGORY_AUDIO).
extern const GUID GUID_ECHO_LEGACY_CONTROL;
struct EchoLegacyHandleContext {
    ULONG_PTR MixerCookie;
    BOOLEAN MixerOpen;
};

// Caller owns a zero-initialized, nonpaged context per file handle; calls below
// run at PASSIVE_LEVEL under the backend's card mutex, with a live C3g object.
// Close before freeing context/card on CLEANUP, removal, or failed creation.
NTSTATUS EchoLegacyOpen(C3g* card, EchoLegacyHandleContext* context);
NTSTATUS EchoLegacyClose(C3g* card, EchoLegacyHandleContext* context);
NTSTATUS EchoLegacyDispatch(C3g* card, void* perHandleContext, ULONG code,
    void* systemBuffer, ULONG inLen, ULONG outLen, ULONG_PTR* information);
