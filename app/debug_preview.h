#pragma once

#include "app.h"

/**
 * Debug builds only (a no-op in release builds): if the environment variable IHSPLAY_PREVIEW is set, open one screen
 * with sample data so it can be looked at (and screenshotted by tools/dev/ui-preview.sh) without a PC or a stream.
 * Values: overlay, overlay-fair, overlay-poor, connecting, pin, error.
 */
void debug_preview_run(app_t *app);
