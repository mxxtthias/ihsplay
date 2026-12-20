#include "error_messages.h"

const char *authorization_result_str(IHS_AuthorizationResult result) {
    switch (result) {
        case IHS_AuthorizationDenied:
            return "Host denied authorization";
        case IHS_AuthorizationNotLoggedIn:
            return "Not logged in";
        case IHS_AuthorizationOffline:
            return "Host is offline";
        case IHS_AuthorizationBusy:
            return "Host is busy";
        case IHS_AuthorizationTimedOut:
            return "Authorization timed out";
        case IHS_AuthorizationCanceled:
            return "Authorization cancelled";
        case IHS_AuthorizationFailed:
            return "Pairing failed (wrong PIN?)";
        default:
            return "Unknown error";
    }
}

const char *streaming_result_str(IHS_StreamingResult result) {
    switch (result) {
        case IHS_StreamingUnauthorized: {
            return "Unauthorized";
        }
        case IHS_StreamingScreenLocked: {
            return "Screen is locked";
        }
        case IHS_StreamingBusy: {
            return "Host is busy";
        }
        case IHS_StreamingPINRequired: {
            return "PIN is not supported";
        }
        case IHS_StreamingTimeout: {
            return "Request timed out";
        }
        default: {
            return "Unknown error";
        }
    }
}

const char *authorization_result_hint(IHS_AuthorizationResult result) {
    switch (result) {
        case IHS_AuthorizationDenied:
            return "The PC refused the pairing request. Accept it on the PC, or try again and enter the PIN shown on "
                   "the TV.";
        case IHS_AuthorizationNotLoggedIn:
            return "Steam on the PC is not signed in. Sign in to Steam on the PC, then try again.";
        case IHS_AuthorizationOffline:
            return "The PC did not answer. Check that it is on and awake, that Steam is running, and that the TV and "
                   "the PC are on the same network.";
        case IHS_AuthorizationBusy:
            return "The PC is busy with another request or stream. Wait a moment and try again.";
        case IHS_AuthorizationTimedOut:
            return "No answer arrived in time. Check that the PC is awake and on the same network, then try again.";
        case IHS_AuthorizationCanceled:
            return "Pairing was cancelled. Try again whenever you are ready.";
        case IHS_AuthorizationFailed:
            return "The PIN did not match. Try again and type the PIN shown on the TV into the PC exactly.";
        default:
            return "Check that the PC is on, Steam is running and both devices are on the same network.";
    }
}

const char *streaming_result_hint(IHS_StreamingResult result) {
    switch (result) {
        case IHS_StreamingUnauthorized:
            return "This TV is not paired with the PC yet. Try again to start pairing.";
        case IHS_StreamingScreenLocked:
            return "The PC's screen is locked. Unlock it and try again.";
        case IHS_StreamingBusy:
            return "The PC is busy or already streaming to another device. End that stream and try again.";
        case IHS_StreamingPINRequired:
            return "The PC asks for a PIN to start streaming, which this app cannot enter. Turn that option off in "
                   "Steam's Remote Play settings.";
        case IHS_StreamingTimeout:
            return "The PC did not answer in time. Check that it is awake, that Steam is open and that the Wi-Fi is "
                   "working.";
        default:
            return "Check that the PC is on, Steam is running and both devices are on the same network.";
    }
}
