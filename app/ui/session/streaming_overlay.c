#include "streaming_overlay.h"
#include "lvgl/fonts/bootstrap-icons/symbols.h"

#include <stdio.h>
#include <string.h>

#include "app.h"
#include "ui/app_ui.h"
#include "lvgl/theme.h"
#include "backend/stream_manager.h"
#include "util/applog.h"
#include "session.h"

#define OVERLAY_REFRESH_MS 1000

typedef struct streaming_overlay_fragment_t {
    lv_fragment_t base;
    app_t *app;
    lv_obj_t *title_label;
    lv_obj_t *format_label;
    lv_obj_t *stats_label;
    lv_obj_t *resume_btn;
    lv_obj_t *quit_btn;
    lv_timer_t *timer;
} streaming_overlay_fragment_t;

static void constructor_cb(lv_fragment_t *self, void *args);

static void destructor_cb(lv_fragment_t *self);

static lv_obj_t *create_obj_cb(lv_fragment_t *self, lv_obj_t *container);

static void obj_created_cb(lv_fragment_t *self, lv_obj_t *obj);

static void obj_will_delete_cb(lv_fragment_t *self, lv_obj_t *obj);

static void resume_clicked_cb(lv_event_t *e);

static void quit_clicked_cb(lv_event_t *e);

static void action_key_cb(lv_event_t *e);

static void disconnect_confirm_cb(lv_event_t *e);

static void stats_timer_cb(lv_timer_t *timer);

static bool format_stats(char *out, size_t size);

static void update_info(streaming_overlay_fragment_t *fragment);

const lv_fragment_class_t streaming_overlay_class = {
        .constructor_cb = constructor_cb,
        .destructor_cb = destructor_cb,
        .create_obj_cb = create_obj_cb,
        .obj_created_cb = obj_created_cb,
        .obj_will_delete_cb = obj_will_delete_cb,
        .instance_size = sizeof(streaming_overlay_fragment_t),
};

static void constructor_cb(lv_fragment_t *self, void *args) {
    streaming_overlay_fragment_t *fragment = (streaming_overlay_fragment_t *) self;
    fragment->app = args;
}

static void destructor_cb(lv_fragment_t *self) {
}

/* Build a readable summary from the last STATS log line (matching moonlight-tv style). */
static bool format_stats(char *out, size_t size) {
    char raw[320];
    if (size == 0 || applog_last_stats(raw, sizeof(raw)) <= 0) {
        return false;
    }
    unsigned fps = 0, kbps = 0, dropped = 0, lost = 0, rec = 0, rexmit = 0, gave_up = 0;
    double rtt = 0;
    sscanf(raw, "fps=%u kbps=%u dropped=%u", &fps, &kbps, &dropped);
    const char *p = strstr(raw, "lost=");
    if (p != NULL) {
        sscanf(p, "lost=%u", &lost);
    }
    p = strstr(raw, "rec=");
    if (p != NULL) {
        sscanf(p, "rec=%u", &rec);
    }
    p = strstr(raw, "rtt=");
    if (p != NULL) {
        sscanf(p, "rtt=%lf", &rtt);
    }
    p = strstr(raw, "rexmit=");
    if (p != NULL) {
        sscanf(p, "rexmit=%u", &rexmit);
    }
    p = strstr(raw, "gaveUp=");
    if (p != NULL) {
        sscanf(p, "gaveUp=%u", &gave_up);
    }
    if (gave_up > 0) {
        snprintf(out, size, "%u fps  ·  %.1f Mbps  ·  RTT %.0f ms\nLost %u  ·  FEC %u  ·  Rexmit %u  ·  Gave up %u  ·  Dropped %u",
                 fps, kbps / 1000.0, rtt, lost, rec, rexmit, gave_up, dropped);
    } else {
        snprintf(out, size, "%u fps  ·  %.1f Mbps  ·  RTT %.0f ms\nLost %u  ·  FEC %u  ·  Rexmit %u  ·  Dropped %u",
                 fps, kbps / 1000.0, rtt, lost, rec, rexmit, dropped);
    }
    return true;
}

static void update_info(streaming_overlay_fragment_t *fragment) {
    if (fragment->title_label == NULL || fragment->stats_label == NULL || fragment->format_label == NULL) {
        return;
    }
    lv_fragment_t *session_fragment = lv_fragment_get_parent(&fragment->base);
    const char *host = session_fragment != NULL ? session_fragment_get_host_name(session_fragment) : NULL;
    lv_label_set_text_fmt(fragment->title_label, "%s", host != NULL ? host : "Stream info");

    stream_media_info_t info;
    if (stream_manager_get_info(fragment->app->stream_manager, &info) && info.width > 0 && info.height > 0) {
        const char *codec = info.video_codec != NULL && info.video_codec[0] != '\0' ? info.video_codec : "Video";
        if (info.audio_sample_rate > 0 && info.audio_channels > 0) {
            lv_label_set_text_fmt(fragment->format_label, "%d × %d  ·  %s  ·  Opus %d Hz %dch",
                                  info.width, info.height, codec, info.audio_sample_rate, info.audio_channels);
        } else {
            lv_label_set_text_fmt(fragment->format_label, "%d × %d  ·  %s", info.width, info.height, codec);
        }
    } else {
        lv_label_set_text_static(fragment->format_label, "Active stream");
    }

    char stats[256];
    if (format_stats(stats, sizeof(stats))) {
        lv_label_set_text(fragment->stats_label, stats);
    } else {
        lv_label_set_text_static(fragment->stats_label, "Waiting for the first statistics line...");
    }
}

static void stats_timer_cb(lv_timer_t *timer) {
    update_info(timer->user_data);
}

static lv_obj_t *create_obj_cb(lv_fragment_t *self, lv_obj_t *container) {
    streaming_overlay_fragment_t *fragment = (streaming_overlay_fragment_t *) self;
    lv_fragment_t *session_fragment = lv_fragment_get_parent(self);
    lv_obj_t *content = lv_obj_create(container);
    lv_obj_remove_style_all(content);
    lv_obj_add_style(content, session_fragment_get_overlay_style(session_fragment), 0);
    lv_obj_clear_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_hor(content, LV_DPX(30), 0);
    lv_obj_set_style_pad_gap(content, LV_DPX(20), 0);
    lv_obj_set_layout(content, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(content, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_flag(content, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *info = lv_obj_create(content);
    lv_obj_remove_style_all(info);
    lv_obj_set_width(info, 0);
    lv_obj_set_height(info, LV_PCT(100));
    lv_obj_set_flex_grow(info, 1);
    lv_obj_clear_flag(info, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_layout(info, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(info, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(info, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(info, LV_DPX(6), 0);

    lv_obj_t *title_row = lv_obj_create(info);
    lv_obj_remove_style_all(title_row);
    lv_obj_set_size(title_row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_clear_flag(title_row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_layout(title_row, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(title_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(title_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(title_row, LV_DPX(14), 0);

    lv_obj_t *title = lv_label_create(title_row);
    lv_obj_set_style_text_font(title, fragment->app->ui->font.heading3, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(APP_COLOR_ACCENT), 0);
    lv_label_set_text_static(title, "Stream info");

    lv_obj_t *badge = lv_obj_create(title_row);
    lv_obj_remove_style_all(badge);
    lv_obj_clear_flag(badge, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(badge, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(badge, lv_color_hex(APP_COLOR_GLASS_LIGHT), 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_30, 0);
    lv_obj_set_style_border_width(badge, LV_DPX(1), 0);
    lv_obj_set_style_border_color(badge, lv_color_white(), 0);
    lv_obj_set_style_border_opa(badge, LV_OPA_20, 0);
    lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(badge, LV_DPX(14), 0);
    lv_obj_set_style_pad_ver(badge, LV_DPX(4), 0);
    lv_obj_t *format_label = lv_label_create(badge);
    lv_obj_set_style_text_font(format_label, fragment->app->ui->font.small, 0);
    lv_obj_set_style_text_color(format_label, lv_color_hex(APP_COLOR_TEXT), 0);
    lv_label_set_text_static(format_label, "Active stream");

    lv_obj_t *stats = lv_label_create(info);
    lv_obj_set_width(stats, LV_PCT(100));
    lv_label_set_long_mode(stats, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(stats, fragment->app->ui->font.small, 0);
    lv_obj_set_style_text_color(stats, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_obj_set_style_text_line_space(stats, LV_DPX(4), 0);
    lv_label_set_text_static(stats, "Waiting for the first statistics line...");
    fragment->title_label = title;
    fragment->format_label = format_label;
    fragment->stats_label = stats;

    lv_obj_t *actions = lv_obj_create(content);
    lv_obj_remove_style_all(actions);
    lv_obj_clear_flag(actions, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(actions, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_layout(actions, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(actions, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(actions, LV_DPX(12), 0);

    lv_obj_t *resume = lv_btn_create(actions);
    lv_obj_set_style_radius(resume, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(resume, LV_DPX(22), 0);
    lv_obj_set_style_pad_ver(resume, LV_DPX(12), 0);
    lv_obj_set_style_pad_gap(resume, LV_DPX(10), 0);
    lv_obj_set_flex_flow(resume, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(resume, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(resume, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(resume, resume_clicked_cb, LV_EVENT_CLICKED, self);
    lv_obj_add_event_cb(resume, action_key_cb, LV_EVENT_KEY, self);
    lv_obj_t *resume_icon = lv_label_create(resume);
    lv_obj_add_style(resume_icon, &fragment->app->ui->styles.action_btn_label, 0);
    lv_obj_set_style_text_color(resume_icon, lv_color_hex(APP_COLOR_PLAY_OUTLINE), 0);
    lv_label_set_text_static(resume_icon, BS_SYMBOL_PLAY_CIRCLE_FILL);
    lv_obj_t *resume_label = lv_label_create(resume);
    lv_label_set_text_static(resume_label, "Resume");
    fragment->resume_btn = resume;

    lv_obj_t *quit = lv_btn_create(actions);
    lv_obj_set_style_radius(quit, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(quit, lv_color_hex(APP_COLOR_DANGER), 0);
    lv_obj_set_style_bg_opa(quit, LV_OPA_70, 0);
    lv_obj_set_style_border_color(quit, lv_color_hex(0xffa3b1), 0);
    lv_obj_set_style_border_opa(quit, LV_OPA_40, 0);
    lv_obj_set_style_bg_color(quit, lv_color_hex(APP_COLOR_DANGER_FOCUS), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_bg_opa(quit, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_shadow_color(quit, lv_color_hex(APP_COLOR_DANGER), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_pad_hor(quit, LV_DPX(22), 0);
    lv_obj_set_style_pad_ver(quit, LV_DPX(12), 0);
    lv_obj_set_style_pad_gap(quit, LV_DPX(10), 0);
    lv_obj_set_flex_flow(quit, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(quit, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(quit, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(quit, quit_clicked_cb, LV_EVENT_CLICKED, self);
    lv_obj_add_event_cb(quit, action_key_cb, LV_EVENT_KEY, self);
    lv_obj_t *quit_icon = lv_label_create(quit);
    lv_obj_add_style(quit_icon, &fragment->app->ui->styles.action_btn_label, 0);
    lv_obj_set_style_text_color(quit_icon, lv_color_white(), 0);
    lv_label_set_text_static(quit_icon, BS_SYMBOL_POWER);
    lv_obj_t *quit_label = lv_label_create(quit);
    lv_obj_set_style_text_color(quit_label, lv_color_white(), 0);
    lv_label_set_text_static(quit_label, "Disconnect");
    fragment->quit_btn = quit;

    return content;
}

static void obj_created_cb(lv_fragment_t *self, lv_obj_t *obj) {
    LV_UNUSED(obj);
    streaming_overlay_fragment_t *fragment = (streaming_overlay_fragment_t *) self;
    update_info(fragment);
    lv_group_t *group = lv_group_get_default();
    if (group != NULL && fragment->resume_btn != NULL) {
        // Start on Resume so an accidental OK closes the overlay; RIGHT moves to Disconnect.
        lv_group_focus_obj(fragment->resume_btn);
    }
    fragment->timer = lv_timer_create(stats_timer_cb, OVERLAY_REFRESH_MS, fragment);
}

static void obj_will_delete_cb(lv_fragment_t *self, lv_obj_t *obj) {
    LV_UNUSED(obj);
    streaming_overlay_fragment_t *fragment = (streaming_overlay_fragment_t *) self;
    if (fragment->timer != NULL) {
        lv_timer_del(fragment->timer);
        fragment->timer = NULL;
    }
    fragment->title_label = NULL;
    fragment->format_label = NULL;
    fragment->stats_label = NULL;
    fragment->resume_btn = NULL;
    fragment->quit_btn = NULL;
}

static void resume_clicked_cb(lv_event_t *e) {
    streaming_overlay_fragment_t *fragment = lv_event_get_user_data(e);
    stream_manager_set_overlay_opened(fragment->app->stream_manager, false);
}

static void action_key_cb(lv_event_t *e) {
    streaming_overlay_fragment_t *fragment = lv_event_get_user_data(e);
    lv_obj_t *target = lv_event_get_current_target(e);
    uint32_t key = lv_event_get_key(e);
    if (key == LV_KEY_RIGHT && target == fragment->resume_btn && fragment->quit_btn != NULL) {
        lv_group_focus_obj(fragment->quit_btn);
    } else if (key == LV_KEY_LEFT && target == fragment->quit_btn && fragment->resume_btn != NULL) {
        lv_group_focus_obj(fragment->resume_btn);
    }
}

static void quit_clicked_cb(lv_event_t *e) {
    streaming_overlay_fragment_t *fragment = lv_event_get_user_data(e);
    lv_fragment_t *session_fragment = lv_fragment_get_parent(&fragment->base);
    const char *host = session_fragment != NULL ? session_fragment_get_host_name(session_fragment) : NULL;
    char text[640];
    char stats[256];
    if (format_stats(stats, sizeof(stats))) {
        snprintf(text, sizeof(text), "Disconnect from %s?\n\n%s\n\nThe stream will end.", host != NULL ? host : "this host",
                 stats);
    } else {
        snprintf(text, sizeof(text), "Disconnect from %s?\n\nThe stream will end.", host != NULL ? host : "this host");
    }
    static const char *btn_txts[] = {"Disconnect", "Cancel", ""};
    lv_obj_t *mbox = lv_msgbox_create(NULL, NULL, text, btn_txts, false);
    lv_obj_add_event_cb(mbox, disconnect_confirm_cb, LV_EVENT_VALUE_CHANGED, fragment->app);
    lv_obj_center(mbox);
}

static void disconnect_confirm_cb(lv_event_t *e) {
    app_t *app = lv_event_get_user_data(e);
    lv_obj_t *mbox = lv_event_get_current_target(e);
    bool disconnect = lv_msgbox_get_active_btn(mbox) == 0;
    lv_msgbox_close_async(mbox);
    if (disconnect) {
        stream_manager_stop_active(app->stream_manager);
    }
}
