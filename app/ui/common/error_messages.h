#pragma once

#include "ihslib.h"

const char *authorization_result_str(IHS_AuthorizationResult result);

const char *streaming_result_str(IHS_StreamingResult result);

/** Likely causes and what to try, one or two sentences, for the error page under the short message. */
const char *authorization_result_hint(IHS_AuthorizationResult result);

const char *streaming_result_hint(IHS_StreamingResult result);
