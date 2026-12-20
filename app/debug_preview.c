#include "debug_preview.h"

#include "config.h"

#if IHSPLAY_IS_DEBUG

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "ui/app_ui.h"
#include "ui/session/session.h"
#include "ui/connection/pin_fragment.h"
#include "ui/connection/conn_error_fragment.h"
#include "ui/common/error_messages.h"
#include "backend/stream_manager.h"

static void open_overlay_cb(lv_timer_t *timer) {
    app_t *app = timer->user_data;
    app_post_event(app, APP_UI_REQUEST_OVERLAY, NULL, NULL);
    lv_timer_del(timer);
}

/* Two minutes of sample history: a steady stream, a dip, and, depending on the mode, a rough patch. */
static void fake_stream(app_t *app, stream_quality_t last_quality) {
    stream_manager_history_t history = {.count = STREAM_HISTORY_MAX};
    for (int i = 0; i < STREAM_HISTORY_MAX; i++) {
        history.kbps[i] = 9000 + (uint32_t) ((i * 7919) % 5000);
        history.rtt_ms[i] = 3 + (uint16_t) (i % 4);
        history.quality[i] = STREAM_QUALITY_GOOD;
    }
    for (int i = 9; i <= 11; i++) {
        history.kbps[i] = 3500;
        history.quality[i] = STREAM_QUALITY_FAIR;
    }
    stream_manager_stats_t stats = {
            .valid = true, .fps = 59, .kbps = 12400, .dropped = 0, .lost = 3, .fec_recovered = 2, .rtt_ms = 4.0,
            .rexmit = 6, .gave_up = 0,
    };
    if (last_quality == STREAM_QUALITY_FAIR) {
        stats.rtt_ms = 38;
        stats.lost_delta = 6;
        stats.dropped = 1;
    } else if (last_quality == STREAM_QUALITY_POOR) {
        stats.rtt_ms = 95;
        stats.lost_delta = 41;
        stats.dropped = 12;
        stats.kbps = 4100;
        for (int i = 20; i < STREAM_HISTORY_MAX; i++) {
            history.kbps[i] = 4000;
            history.quality[i] = i < 22 ? STREAM_QUALITY_FAIR : STREAM_QUALITY_POOR;
        }
    }
    history.quality[STREAM_HISTORY_MAX - 1] = (uint8_t) last_quality;
    stream_manager_debug_set_stats(app->stream_manager, &stats, &history);
}

void debug_preview_run(app_t *app) {
    const char *mode = getenv("IHSPLAY_PREVIEW");
    if (mode == NULL || mode[0] == '\0') {
        return;
    }
    if (strncmp(mode, "overlay", 7) == 0 || strcmp(mode, "connecting") == 0) {
        session_fragment_args_t args;
        memset(&args, 0, sizeof(args));
        snprintf(args.host.hostname, sizeof(args.host.hostname), "matthias");
        if (strcmp(mode, "connecting") != 0) {
            fake_stream(app, strcmp(mode, "overlay-poor") == 0 ? STREAM_QUALITY_POOR :
                             strcmp(mode, "overlay-fair") == 0 ? STREAM_QUALITY_FAIR : STREAM_QUALITY_GOOD);
            lv_timer_create(open_overlay_cb, 700, app);
        }
        app_ui_push_fragment(app->ui, &session_fragment_class, &args);
    } else if (strcmp(mode, "pin") == 0) {
        static char pin[8] = "4632";
        app_ui_push_fragment(app->ui, &pin_fragment_class, pin);
    } else if (strcmp(mode, "error") == 0) {
        conn_error_fragment_data data = {
                .message = streaming_result_str(IHS_StreamingTimeout),
                .hint = streaming_result_hint(IHS_StreamingTimeout),
        };
        app_ui_push_fragment(app->ui, &conn_error_fragment_class, &data);
    }
}

#else

typedef int debug_preview_unused_in_release;

void debug_preview_run(app_t *app) {
    (void) app;
}

#endif
