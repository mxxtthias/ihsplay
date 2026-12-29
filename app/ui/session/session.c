#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "session.h"
#include "ihslib.h"
#include "ui/app_ui.h"
#include "app.h"
#include "ui/common/progress_dialog.h"
#include "array_list.h"
#include "backend/stream_manager.h"
#include "streaming_overlay.h"
#include "mouse_mode.h"
#include "backend/host_manager.h"
#include "connection_progress.h"
#include "backend/input_manager.h"
#include "logging.h"
#include "config.h"
#include "ui/connection/connection_fragment.h"
#include "lvgl/theme.h"
#include "lvgl/ext/msgbox_ext.h"

/* What the "Disconnected" dialog needs to start a new session with the same host once the fragment is gone. */
typedef struct reconnect_data_t {
    app_t *app;
    IHS_HostInfo host;
    bool used; // a second click before the dialog closes must not push a second connection
    /* Automatic reconnection after a dropped connection: counts down in the dialog and then reconnects. */
    lv_obj_t *msgbox;
    lv_timer_t *timer;
    int remaining;
    char base_text[384];
} reconnect_data_t;

/* A dropped connection (host silent) is retried by itself up to this many times in a row. The count starts over once a
 * stream has lasted AUTO_RECONNECT_STABLE_MS, so a connection that keeps failing doesn't loop forever. */
#define AUTO_RECONNECT_MAX 3
#define AUTO_RECONNECT_DELAY_S 5
#define AUTO_RECONNECT_STABLE_MS 60000

static int auto_reconnect_attempts = 0;
static uint32_t stream_connected_ticks = 0;

typedef struct session_fragment_t {
    lv_fragment_t base;
    app_t *app;
    session_fragment_args_t args;

    array_list_t *cursors;
    SDL_Cursor *blank_cursor;
    uint64_t cursor_id;
    bool cursor_visible;

    lv_fragment_t *overlay;
    mouse_mode_t *mouse_mode;

    lv_obj_t *overlay_hint;
    lv_obj_t *overlay_progress;

    lv_timer_t *start_timer;
    int start_tries;

    struct {
        lv_style_t overlay;
    } styles;
} session_fragment_t;

typedef struct cursor_t {
    uint64_t id;
    SDL_Cursor *cursor;
} cursor_t;

static void constructor(lv_fragment_t *self, void *args);

static void destructor(lv_fragment_t *self);

static lv_obj_t *create_obj(lv_fragment_t *self, lv_obj_t *container);

static void obj_created(lv_fragment_t *self, lv_obj_t *obj);

static void obj_will_delete(lv_fragment_t *self, lv_obj_t *obj);

static bool event_cb(lv_fragment_t *self, int code, void *userdata);

const lv_fragment_class_t session_fragment_class = {
        .constructor_cb = constructor,
        .destructor_cb = destructor,
        .create_obj_cb = create_obj,
        .obj_created_cb = obj_created,
        .obj_will_delete_cb = obj_will_delete,
        .event_cb = event_cb,
        .instance_size = sizeof(session_fragment_t)
};

static void session_controller_input(const SDL_Event *event, void *context);

static void session_connected_main(const IHS_SessionInfo *info, void *context);

static void session_disconnected_main(const IHS_SessionInfo *info, bool requested, bool timed_out, void *context);

static void session_overlay_progress(int percentage, void *context);

static void session_overlay_progress_finished(bool requested, void *context);

const static stream_manager_listener_t stream_manager_listener = {
        .connected = session_connected_main,
        .disconnected = session_disconnected_main,
        .overlay_progress = session_overlay_progress,
        .overlay_progress_finished = session_overlay_progress_finished,
        .controller_input = session_controller_input,
};


static void session_show_cursor(IHS_Session *session, float x, float y, void *context);

static void session_hide_cursor(IHS_Session *session, void *context);

static bool session_set_cursor(IHS_Session *session, uint64_t cursorId, void *context);

static void session_cursor_image(IHS_Session *session, const IHS_StreamInputCursorImage *image, void *context);

static const cursor_t *session_current_cursor(session_fragment_t *fragment);

static void disconnected_dialog_cb(lv_event_t *e);

#define START_RETRY_MS 200
#define START_RETRY_MAX 25 // 5 s

static void start_retry_cb(lv_timer_t *timer);

static void disconnected_dialog_free_cb(lv_event_t *e);

static void update_reconnect_countdown(reconnect_data_t *reconnect);

static void auto_reconnect_timer_cb(lv_timer_t *timer);

static void screen_clicked_cb(lv_event_t *e);

static void set_overlay_visible(session_fragment_t *fragment, bool visible);

static void constructor(lv_fragment_t *self, void *args) {
    session_fragment_t *fragment = (session_fragment_t *) self;
    const app_ui_fragment_args_t *fargs = args;
    fragment->app = fargs->app;
#if IHSPLAY_IS_DEBUG
    if (fargs->data == NULL) {
        memset(&fragment->args, 0, sizeof(fragment->args));
    } else {
        fragment->args = *(session_fragment_args_t *) fargs->data;
    }
#else
    assert (fargs->data != NULL);
    fragment->args = *(session_fragment_args_t *) fargs->data;
#endif
    fragment->cursors = array_list_create(sizeof(cursor_t), 16);
    const static Uint8 blank_pixel[1] = {0};
    fragment->blank_cursor = SDL_CreateCursor(blank_pixel, blank_pixel, 1, 1, 0, 0);

    /* Docked bar: spans the full width and sits flush on the bottom edge, like the Steam client's bottom bar.
     * Square outer corners, one thin accent line on top, no floating shadow. */
    lv_coord_t overlay_height = LV_DPX(164);

    lv_style_init(&fragment->styles.overlay);
    lv_style_set_border_side(&fragment->styles.overlay, LV_BORDER_SIDE_TOP);
    lv_style_set_border_width(&fragment->styles.overlay, LV_DPX(2));
    lv_style_set_border_color(&fragment->styles.overlay, lv_color_hex(APP_COLOR_FOCUS));
    lv_style_set_border_opa(&fragment->styles.overlay, LV_OPA_COVER);
    lv_style_set_bg_color(&fragment->styles.overlay, lv_color_hex(APP_COLOR_SURFACE));
    lv_style_set_bg_opa(&fragment->styles.overlay, LV_OPA_COVER);
    lv_style_set_radius(&fragment->styles.overlay, 0);
    lv_style_set_pad_ver(&fragment->styles.overlay, LV_DPX(14));
    lv_style_set_pad_hor(&fragment->styles.overlay, LV_DPX(32));
    lv_style_set_width(&fragment->styles.overlay, LV_PCT(100));
    lv_style_set_height(&fragment->styles.overlay, overlay_height);
    lv_style_set_align(&fragment->styles.overlay, LV_ALIGN_BOTTOM_MID);

    stream_manager_set_overlay_height(fragment->app->stream_manager, overlay_height);
}

static void destructor(lv_fragment_t *self) {
    session_fragment_t *fragment = (session_fragment_t *) self;
    lv_style_reset(&fragment->styles.overlay);
    array_list_destroy(fragment->cursors);
    SDL_FreeCursor(fragment->blank_cursor);
}

static lv_obj_t *create_obj(lv_fragment_t *self, lv_obj_t *container) {
    session_fragment_t *fragment = (session_fragment_t *) self;
    lv_obj_t *obj = lv_obj_create(container);
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, LV_PCT(100), LV_PCT(100));
    lv_obj_add_event_cb(obj, screen_clicked_cb, LV_EVENT_CLICKED, fragment);

    lv_obj_t *overlay_hint = lv_obj_create(obj);
    lv_obj_set_size(overlay_hint, LV_SIZE_CONTENT, LV_DPX(60));
    lv_obj_set_style_bg_opa(overlay_hint, LV_OPA_90, 0);
    lv_obj_set_style_bg_color(overlay_hint, lv_color_hex(APP_COLOR_SURFACE), 0);
    lv_obj_set_style_radius(overlay_hint, LV_DPX(APP_RADIUS_BTN), 0);
    lv_obj_set_style_border_width(overlay_hint, LV_DPX(1), 0);
    lv_obj_set_style_border_color(overlay_hint, lv_color_white(), 0);
    lv_obj_set_style_border_opa(overlay_hint, LV_OPA_10, 0);
    lv_obj_set_layout(overlay_hint, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(overlay_hint, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(overlay_hint, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_ver(overlay_hint, LV_DPX(15), 0);
    lv_obj_set_style_pad_hor(overlay_hint, LV_DPX(20), 0);
    lv_obj_set_style_pad_gap(overlay_hint, LV_DPX(15), 0);

    lv_obj_t *overlay_label = lv_label_create(overlay_hint);
    lv_label_set_text_static(overlay_label, "Long press to open the menu");

    lv_obj_t *overlay_progress = lv_arc_create(overlay_hint);
    lv_obj_set_size(overlay_progress, LV_DPX(30), LV_DPX(30));
    lv_arc_set_bg_angles(overlay_progress, 0, 360);
    lv_arc_set_angles(overlay_progress, 0, 360);
    lv_arc_set_rotation(overlay_progress, 270);
    lv_arc_set_range(overlay_progress, 0, 99);
    lv_arc_set_value(overlay_progress, 30);
    lv_obj_set_style_arc_width(overlay_progress, LV_DPX(5), 0);
    lv_obj_set_style_arc_width(overlay_progress, LV_DPX(5), LV_PART_INDICATOR);

    fragment->overlay_hint = overlay_hint;
    fragment->overlay_progress = overlay_progress;

    lv_obj_add_flag(overlay_hint, LV_OBJ_FLAG_HIDDEN);
    lv_obj_align(overlay_hint, LV_ALIGN_LEFT_MID, LV_DPX(12), LV_PCT(10));

    return obj;
}

static void obj_created(lv_fragment_t *self, lv_obj_t *obj) {
    LV_UNUSED(obj);
    session_fragment_t *fragment = (session_fragment_t *) self;

    fragment->mouse_mode = mouse_mode_create(fragment->app, fragment->base.obj);
    fragment->overlay = lv_fragment_create(&connection_progress_class, fragment->app);
    lv_fragment_manager_replace(fragment->base.child_manager, fragment->overlay, &fragment->base.obj);

    stream_manager_t *stream_manager = fragment->app->stream_manager;
    stream_manager_register_listener(stream_manager, &stream_manager_listener, fragment);
    if (fragment->args.host.clientId != 0) {
        // The bitrate remembered for this computer is read when the session is configured
        fragment->app->settings->selected_host_id = fragment->args.host.clientId;
    }
    if (fragment->args.session.sessionKeyLen > 0) {
        if (!stream_manager_start_session(stream_manager, &fragment->args.session)) {
            // The previous session is still shutting down (Reconnect right after a drop). Try again shortly.
            commons_log_warn("Session", "Stream manager busy, will retry");
            fragment->start_timer = lv_timer_create(start_retry_cb, START_RETRY_MS, fragment);
        }
    }

    app_ui_set_ignore_keys(fragment->app->ui, true);

    lv_obj_set_style_bg_opa(lv_scr_act(), LV_OPA_TRANSP, 0);
    if (fragment->app->ui->ambient != NULL) {
        lv_obj_add_flag(fragment->app->ui->ambient, LV_OBJ_FLAG_HIDDEN);
    }
}

static void obj_will_delete(lv_fragment_t *self, lv_obj_t *obj) {
    LV_UNUSED(obj);
    session_fragment_t *fragment = (session_fragment_t *) self;
    app_ui_set_ignore_keys(fragment->app->ui, false);

    stream_manager_unregister_listener(fragment->app->stream_manager, &stream_manager_listener);
    mouse_mode_destroy(fragment->mouse_mode);
    fragment->mouse_mode = NULL;
    if (fragment->start_timer != NULL) {
        lv_timer_del(fragment->start_timer);
        fragment->start_timer = NULL;
    }

    lv_obj_set_style_bg_opa(lv_scr_act(), LV_OPA_COVER, 0);
    if (fragment->app->ui->ambient != NULL) {
        lv_obj_clear_flag(fragment->app->ui->ambient, LV_OBJ_FLAG_HIDDEN);
    }
}

static bool event_cb(lv_fragment_t *self, int code, void *userdata) {
    LV_UNUSED(userdata);
    session_fragment_t *fragment = (session_fragment_t *) self;
    switch (code) {
        case APP_UI_REQUEST_OVERLAY: {
            set_overlay_visible(fragment, true);
            return true;
        }
        case APP_UI_CLOSE_OVERLAY: {
            set_overlay_visible(fragment, false);
            return true;
        }
        case APP_UI_NAV_BACK: {
            stream_manager_t *stream_manager = fragment->app->stream_manager;
            if (stream_manager_is_overlay_opened(stream_manager)) {
                // Ignore the release of the Back key/button that just opened the overlay.
                if (stream_manager_can_close_overlay(stream_manager)) {
                    stream_manager_set_overlay_opened(stream_manager, false);
                }
                return true;
            }
            return false;
        }
        case APP_UI_NAV_QUIT: {
            return true;
        }
        default:
            break;
    }
    return false;
}

static void session_controller_input(const SDL_Event *event, void *context) {
    session_fragment_t *fragment = (session_fragment_t *) context;
    if (fragment->mouse_mode != NULL) {
        mouse_mode_handle_controller(fragment->mouse_mode, event);
    }
}

static void session_connected_main(const IHS_SessionInfo *info, void *context) {
    LV_UNUSED(info);
    session_fragment_t *fragment = (session_fragment_t *) context;
    stream_connected_ticks = SDL_GetTicks();

    if (fragment->overlay != NULL) {
        lv_fragment_manager_remove(fragment->base.child_manager, fragment->overlay);
        fragment->overlay = NULL;
    }
}

static void session_disconnected_main(const IHS_SessionInfo *info, bool requested, bool timed_out, void *context) {
    LV_UNUSED(info);
    session_fragment_t *fragment = (session_fragment_t *) context;
    SDL_SetCursor(SDL_GetDefaultCursor());
    if (!requested) {
        static const char *btn_txts_ok[] = {"OK", ""};
        static const char *btn_txts_reconnect[] = {"Reconnect", "Close", ""};
        static const char *btn_txts_auto[] = {"Reconnect now", "Cancel", ""};
        const char *host_name = fragment->args.host.hostname;
        // A session without a key (debug builds only) has nothing to reconnect to
        bool can_reconnect = fragment->args.session.sessionKeyLen > 0;
        if (timed_out && stream_connected_ticks != 0 &&
            (uint32_t) (SDL_GetTicks() - stream_connected_ticks) > AUTO_RECONNECT_STABLE_MS) {
            auto_reconnect_attempts = 0;
        }
        bool auto_reconnect = timed_out && can_reconnect && auto_reconnect_attempts < AUTO_RECONNECT_MAX;

        char title[160];
        char text[384];
        if (timed_out) {
            snprintf(title, sizeof(title), "Lost the connection to %s", host_name);
            snprintf(text, sizeof(text), "The PC stopped responding. This is usually the Wi-Fi dropping, the PC going to "
                                         "sleep or Steam closing.");
        } else {
            // ihslib also ends the session itself (decoder error, data channel failure), and the app can't tell that
            // from the host closing it, so a generic message covers both.
            snprintf(title, sizeof(title), "The stream with %s ended", host_name);
            snprintf(text, sizeof(text), "The PC may have closed it (a game or Steam quit), or something failed on this "
                                         "TV. Reconnect to continue.");
        }
        const char **btns = auto_reconnect ? btn_txts_auto : (can_reconnect ? btn_txts_reconnect : btn_txts_ok);
        lv_obj_t *mbox = lv_msgbox_create(NULL, title, text, btns, false);
        msgbox_fix_sizes(mbox, btns);
        reconnect_data_t *reconnect = NULL;
        if (can_reconnect) {
            // The session fragment is popped right below, so the dialog keeps its own copy of the host.
            reconnect = calloc(1, sizeof(reconnect_data_t));
            reconnect->app = fragment->app;
            reconnect->host = fragment->args.host;
            reconnect->msgbox = mbox;
            if (auto_reconnect) {
                snprintf(reconnect->base_text, sizeof(reconnect->base_text), "%s", text);
                reconnect->remaining = AUTO_RECONNECT_DELAY_S;
                update_reconnect_countdown(reconnect);
                reconnect->timer = lv_timer_create(auto_reconnect_timer_cb, 1000, reconnect);
            }
            lv_obj_add_event_cb(mbox, disconnected_dialog_free_cb, LV_EVENT_DELETE, reconnect);
        }
        lv_obj_add_event_cb(mbox, disconnected_dialog_cb, LV_EVENT_VALUE_CHANGED, reconnect);
        lv_obj_center(mbox);
    }
    app_ui_pop_top_fragment(fragment->app->ui);
}

static void session_overlay_progress(int percentage, void *context) {
    session_fragment_t *fragment = (session_fragment_t *) context;
    if (lv_obj_has_flag(fragment->overlay_hint, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_clear_flag(fragment->overlay_hint, LV_OBJ_FLAG_HIDDEN);
    }
    lv_arc_set_value(fragment->overlay_progress, (int16_t) percentage);
}

static void session_overlay_progress_finished(bool requested, void *context) {
    session_fragment_t *fragment = (session_fragment_t *) context;
    lv_obj_add_flag(fragment->overlay_hint, LV_OBJ_FLAG_HIDDEN);
}

static void session_show_cursor(IHS_Session *session, float x, float y, void *context) {
    session_fragment_t *fragment = context;
    commons_log_info("Session", "show_cursor: x=%f, y=%f", x, y);

    if (!fragment->cursor_visible) {
        fragment->cursor_visible = true;
        const cursor_t *cursor = session_current_cursor(fragment);
        if (cursor != NULL) {
//            SDL_SetCursor(cursor->cursor);
        }
    }
}

static bool session_set_cursor(IHS_Session *session, uint64_t cursorId, void *context) {
    session_fragment_t *fragment = context;
    fragment->cursor_id = cursorId;
    const cursor_t *cursor = session_current_cursor(fragment);
    if (!cursor) {
        return false;
    }
    if (fragment->cursor_visible) {
        SDL_SetCursor(cursor->cursor);
    }
    return true;
}

static void session_hide_cursor(IHS_Session *session, void *context) {
    session_fragment_t *fragment = context;
    if (fragment->cursor_visible) {
        fragment->cursor_visible = false;
        SDL_SetCursor(fragment->blank_cursor);
    }
}

static const cursor_t *session_current_cursor(session_fragment_t *fragment) {
    cursor_t *cursor = NULL;
    for (int i = 0, j = array_list_size(fragment->cursors); i < j; ++i) {
        cursor_t *item = array_list_get(fragment->cursors, i);
        if (item->id == fragment->cursor_id) {
            cursor = item;
            break;
        }
    }
    return cursor;
}

static void session_cursor_image(IHS_Session *session, const IHS_StreamInputCursorImage *image, void *context) {
    session_fragment_t *fragment = context;
    cursor_t *cursor = NULL;
    for (int i = 0, j = array_list_size(fragment->cursors); i < j; ++i) {
        cursor_t *item = array_list_get(fragment->cursors, i);
        if (item->id == image->cursorId) {
            cursor = item;
            break;
        }
    }
    if (cursor == NULL) {
        cursor = array_list_add(fragment->cursors, -1);
    } else {
        SDL_FreeCursor(cursor->cursor);
    }
    SDL_Surface *surface = SDL_CreateRGBSurfaceFrom((void *) image->image, image->width, image->height, 32,
                                                    image->width * 4, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000);
    cursor->id = image->cursorId;
    cursor->cursor = SDL_CreateColorCursor(surface, image->hotX, image->hotY);
    SDL_FreeSurface(surface);

    if (fragment->cursor_visible && fragment->cursor_id == cursor->id) {
        SDL_SetCursor(cursor->cursor);
    }
}

/* Go through the same path as picking the host in the launcher: it asks the host for a fresh session, so a host that is
 * still unreachable ends in the usual connection error page (which has its own Try again). */
static void reconnect_now(reconnect_data_t *reconnect) {
    if (reconnect->used) {
        return;
    }
    reconnect->used = true;
    IHS_HostInfo *host = calloc(1, sizeof(IHS_HostInfo));
    *host = reconnect->host;
    app_ui_push_fragment(reconnect->app->ui, &connection_fragment_class, host);
}

static void disconnected_dialog_cb(lv_event_t *e) {
    lv_obj_t *msgbox = lv_event_get_current_target(e);
    reconnect_data_t *reconnect = lv_event_get_user_data(e);
    // Button 0 is "Reconnect" ("Reconnect now" while the countdown runs); anything else just closes the dialog.
    if (reconnect != NULL && lv_msgbox_get_active_btn(msgbox) == 0) {
        reconnect_now(reconnect);
    }
    lv_msgbox_close_async(msgbox);
}

static void update_reconnect_countdown(reconnect_data_t *reconnect) {
    lv_obj_t *text = lv_msgbox_get_text(reconnect->msgbox);
    if (text != NULL) {
        lv_label_set_text_fmt(text, "%s\n\nReconnecting in %d s...", reconnect->base_text, reconnect->remaining);
    }
}

static void auto_reconnect_timer_cb(lv_timer_t *timer) {
    reconnect_data_t *reconnect = timer->user_data;
    if (--reconnect->remaining > 0) {
        update_reconnect_countdown(reconnect);
        return;
    }
    // Done counting: connect, close the dialog, and stop this timer (the dialog's delete callback would too).
    lv_timer_del(timer);
    reconnect->timer = NULL;
    auto_reconnect_attempts++;
    commons_log_info("Session", "Automatic reconnect, attempt %d of %d", auto_reconnect_attempts, AUTO_RECONNECT_MAX);
    reconnect_now(reconnect);
    lv_msgbox_close_async(reconnect->msgbox);
}

static void start_retry_cb(lv_timer_t *timer) {
    session_fragment_t *fragment = timer->user_data;
    if (stream_manager_start_session(fragment->app->stream_manager, &fragment->args.session)) {
        lv_timer_del(timer);
        fragment->start_timer = NULL;
        return;
    }
    if (++fragment->start_tries < START_RETRY_MAX) {
        return;
    }
    lv_timer_del(timer);
    fragment->start_timer = NULL;
    commons_log_error("Session", "Stream manager never became idle, giving up");
    static const char *btn_txts[] = {"OK", ""};
    lv_obj_t *mbox = lv_msgbox_create(NULL, NULL, "Could not start the stream. Try again.", btn_txts, false);
    msgbox_fix_sizes(mbox, btn_txts);
    lv_obj_add_event_cb(mbox, disconnected_dialog_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_center(mbox);
    app_ui_pop_top_fragment(fragment->app->ui);
}

static void disconnected_dialog_free_cb(lv_event_t *e) {
    reconnect_data_t *reconnect = lv_event_get_user_data(e);
    if (reconnect->timer != NULL) {
        lv_timer_del(reconnect->timer);
    }
    free(reconnect);
}

static void screen_clicked_cb(lv_event_t *e) {
    session_fragment_t *fragment = lv_event_get_user_data(e);
    stream_manager_t *manager = fragment->app->stream_manager;
    if (!stream_manager_is_overlay_opened(manager)) {
        return;
    }
    stream_manager_set_overlay_opened(manager, false);
}

static void set_overlay_visible(session_fragment_t *fragment, bool visible) {
    if (visible == (fragment->overlay != NULL && fragment->overlay->cls == &streaming_overlay_class)) {
        return;
    }
    app_ui_set_ignore_keys(fragment->app->ui, !visible);
    if (visible) {
        if (fragment->overlay_hint != NULL) {
            lv_obj_add_flag(fragment->overlay_hint, LV_OBJ_FLAG_HIDDEN);
        }
        lv_fragment_t *overlay_fragment = lv_fragment_create(&streaming_overlay_class, fragment->app);
        lv_fragment_manager_replace(fragment->base.child_manager, overlay_fragment, &fragment->base.obj);
        if (overlay_fragment->obj != NULL) {
            lv_obj_move_foreground(overlay_fragment->obj);
        }
        fragment->overlay = overlay_fragment;
    } else {
        lv_fragment_manager_remove(fragment->base.child_manager, fragment->overlay);
        fragment->overlay = NULL;
    }
}

lv_style_t *session_fragment_get_overlay_style(lv_fragment_t *fragment) {
    return &((session_fragment_t *) fragment)->styles.overlay;
}

const char *session_fragment_get_host_name(lv_fragment_t *fragment) {
    return ((session_fragment_t *) fragment)->args.host.hostname;
}