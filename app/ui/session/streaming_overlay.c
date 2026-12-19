#include "streaming_overlay.h"
#include "lvgl/fonts/bootstrap-icons/symbols.h"

#include <stdio.h>
#include <string.h>

#include "app.h"
#include "ui/app_ui.h"
#include "lvgl/theme.h"
#include "lvgl/ext/msgbox_ext.h"
#include "backend/stream_manager.h"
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

/* Vertical distance (px) between the middle of a glyph's drawn shape and the middle of its line box. Flex centers
 * boxes, so fonts whose glyphs sit high/low in the box (the icon font vs Motiva) look crooked next to each other. */
static lv_coord_t glyph_ink_offset_y(const lv_font_t *font, uint32_t letter, lv_font_glyph_dsc_t *out) {
    lv_font_glyph_dsc_t g;
    if (font == NULL || !lv_font_get_glyph_dsc(font, &g, letter, 0)) {
        return 0;
    }
    if (out != NULL) {
        *out = g;
    }
    return (lv_coord_t) ((lv_font_get_line_height(font) - 2 * font->base_line - 2 * g.ofs_y - g.box_h) / 2);
}

static uint32_t first_codepoint(const char *utf8) {
    const unsigned char *s = (const unsigned char *) utf8;
    if (s[0] < 0x80) {
        return s[0];
    } else if ((s[0] & 0xE0) == 0xC0) {
        return ((uint32_t) (s[0] & 0x1F) << 6) | (s[1] & 0x3F);
    } else if ((s[0] & 0xF0) == 0xE0) {
        return ((uint32_t) (s[0] & 0x0F) << 12) | ((uint32_t) (s[1] & 0x3F) << 6) | (s[2] & 0x3F);
    }
    return ((uint32_t) (s[0] & 0x07) << 18) | ((uint32_t) (s[1] & 0x3F) << 12) | ((uint32_t) (s[2] & 0x3F) << 6) |
           (s[3] & 0x3F);
}

static void center_icon_ink(lv_obj_t *label, const lv_font_t *font, const char *symbol) {
    lv_font_glyph_dsc_t g = {0};
    lv_coord_t dy = glyph_ink_offset_y(font, first_codepoint(symbol), &g);
    lv_coord_t dx = (lv_coord_t) (g.ofs_x + g.box_w / 2 - g.adv_w / 2);
    lv_obj_set_style_translate_y(label, -dy, 0);
    lv_obj_set_style_translate_x(label, -dx, 0);
}

static void center_text_ink(lv_obj_t *label, const lv_font_t *font) {
    /* Capital and lower-case middles averaged: button labels are mostly lower case with a capital first letter. */
    lv_coord_t dy = (glyph_ink_offset_y(font, 'H', NULL) + glyph_ink_offset_y(font, 'x', NULL)) / 2;
    lv_obj_set_style_translate_y(label, -dy, 0);
}

static void quit_clicked_cb(lv_event_t *e);

static void action_key_cb(lv_event_t *e);

static void disconnect_confirm_cb(lv_event_t *e);

static void disconnect_closed_cb(lv_event_t *e);

static void stats_timer_cb(lv_timer_t *timer);

static bool format_stats(streaming_overlay_fragment_t *fragment, char *out, size_t size);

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

/* Build a readable summary from the structured stats (matching moonlight-tv style). */
static bool format_stats(streaming_overlay_fragment_t *fragment, char *out, size_t size) {
    if (size == 0) {
        return false;
    }
    return stream_manager_format_stats(fragment->app->stream_manager, out, size);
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
    if (format_stats(fragment, stats, sizeof(stats))) {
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
    lv_obj_set_style_pad_gap(content, LV_DPX(32), 0);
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
    lv_obj_set_style_pad_row(info, LV_DPX(4), 0);

    lv_obj_t *title = lv_label_create(info);
    lv_obj_set_width(title, LV_PCT(100));
    /* No LV_LABEL_LONG_DOT here: that mode edits the text buffer in place when the text doesn't fit, and at
     * creation time the parent column still has width 0, so it overwrote a read-only string literal and crashed
     * the app as soon as the overlay opened. Clip + a normal (copied) text is safe. */
    lv_label_set_long_mode(title, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(title, fragment->app->ui->font.heading2, 0);
    lv_obj_set_style_text_color(title, lv_color_white(), 0);
    lv_label_set_text(title, "Stream info");

    /* Plain wrapping text instead of a fixed pill: a long "1920 x 1080 / HEVC / Opus" line can no longer
     * push past its column and run underneath the buttons. */
    lv_obj_t *format_label = lv_label_create(info);
    lv_obj_set_width(format_label, LV_PCT(100));
    lv_label_set_long_mode(format_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(format_label, fragment->app->ui->font.small, 0);
    lv_obj_set_style_text_color(format_label, lv_color_hex(APP_COLOR_ACCENT), 0);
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

    /* Fixed-size button column: its width never depends on the info text, so the buttons can't overlap. */
    lv_obj_t *actions = lv_obj_create(content);
    lv_obj_remove_style_all(actions);
    lv_obj_clear_flag(actions, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(actions, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(actions, 0);
    lv_obj_set_layout(actions, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(actions, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(actions, LV_DPX(16), 0);
    /* Buttons sit at the edge of this shrink-wrapped row: let their focus glow spill out. */
    lv_obj_add_flag(actions, LV_OBJ_FLAG_OVERFLOW_VISIBLE);

    /* Both buttons size themselves from their content with the same left/right padding (and a minimum width),
     * so the icon + text pair is always centered, whatever the text width. */
    lv_obj_t *resume = lv_btn_create(actions);
    lv_obj_set_size(resume, LV_SIZE_CONTENT, LV_DPX(52));
    lv_obj_set_style_min_width(resume, LV_DPX(170), 0);
    lv_obj_set_style_radius(resume, LV_DPX(APP_RADIUS_BTN), 0);
    lv_obj_set_style_pad_hor(resume, LV_DPX(26), 0);
    lv_obj_set_style_pad_ver(resume, 0, 0);
    lv_obj_set_style_pad_column(resume, LV_DPX(10), 0);
    lv_obj_set_flex_flow(resume, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(resume, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(resume, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(resume, resume_clicked_cb, LV_EVENT_CLICKED, self);
    lv_obj_add_event_cb(resume, action_key_cb, LV_EVENT_KEY, self);
    lv_obj_t *resume_icon = lv_label_create(resume);
    lv_obj_set_style_text_font(resume_icon, fragment->app->ui->iconfont.heading3, 0);
    lv_obj_set_style_text_color(resume_icon, lv_color_white(), 0);
    lv_label_set_text_static(resume_icon, BS_SYMBOL_PLAY_CIRCLE_FILL);
    center_icon_ink(resume_icon, fragment->app->ui->iconfont.heading3, BS_SYMBOL_PLAY_CIRCLE_FILL);
    lv_obj_t *resume_label = lv_label_create(resume);
    lv_obj_set_style_text_font(resume_label, fragment->app->ui->font.heading3, 0);
    lv_obj_set_style_text_color(resume_label, lv_color_white(), 0);
    center_text_ink(resume_label, fragment->app->ui->font.heading3);
    lv_label_set_text_static(resume_label, "Resume");
    fragment->resume_btn = resume;

    lv_obj_t *quit = lv_btn_create(actions);
    lv_obj_set_size(quit, LV_SIZE_CONTENT, LV_DPX(52));
    lv_obj_set_style_min_width(quit, LV_DPX(190), 0);
    lv_obj_set_style_radius(quit, LV_DPX(APP_RADIUS_BTN), 0);
    lv_obj_set_style_bg_color(quit, lv_color_hex(APP_COLOR_DANGER), 0);
    lv_obj_set_style_bg_opa(quit, LV_OPA_COVER, 0);
    lv_obj_set_style_border_opa(quit, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(quit, lv_color_hex(APP_COLOR_DANGER_FOCUS), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_bg_opa(quit, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_shadow_color(quit, lv_color_hex(APP_COLOR_DANGER_FOCUS), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_pad_hor(quit, LV_DPX(26), 0);
    lv_obj_set_style_pad_ver(quit, 0, 0);
    lv_obj_set_style_pad_column(quit, LV_DPX(10), 0);
    lv_obj_set_flex_flow(quit, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(quit, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(quit, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(quit, quit_clicked_cb, LV_EVENT_CLICKED, self);
    lv_obj_add_event_cb(quit, action_key_cb, LV_EVENT_KEY, self);
    lv_obj_t *quit_icon = lv_label_create(quit);
    lv_obj_set_style_text_font(quit_icon, fragment->app->ui->iconfont.heading3, 0);
    lv_obj_set_style_text_color(quit_icon, lv_color_white(), 0);
    lv_label_set_text_static(quit_icon, BS_SYMBOL_POWER);
    center_icon_ink(quit_icon, fragment->app->ui->iconfont.heading3, BS_SYMBOL_POWER);
    lv_obj_t *quit_label = lv_label_create(quit);
    lv_obj_set_style_text_font(quit_label, fragment->app->ui->font.heading3, 0);
    lv_obj_set_style_text_color(quit_label, lv_color_white(), 0);
    center_text_ink(quit_label, fragment->app->ui->font.heading3);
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
    /* Real title + body text (like the Steam "Exit game?" box) instead of one label with blank lines. */
    char title[192];
    snprintf(title, sizeof(title), "Disconnect from %s?", host != NULL ? host : "this host");
    static const char *btn_txts[] = {"Disconnect", "Cancel", ""};
    /* From here on the TV remote / pad only drives this dialog, never the stream behind it. */
    stream_manager_set_input_blocked(fragment->app->stream_manager, true);
    lv_obj_t *mbox = lv_msgbox_create(NULL, title, "The stream will end.", btn_txts, false);
    msgbox_fix_sizes(mbox, btn_txts);
    lv_obj_add_event_cb(mbox, disconnect_confirm_cb, LV_EVENT_VALUE_CHANGED, fragment->app);
    lv_obj_add_event_cb(mbox, disconnect_closed_cb, LV_EVENT_DELETE, fragment->app);
    lv_obj_center(mbox);
}

/* Dialog gone: Cancel/Back hands control back to the overlay; Disconnect keeps input blocked until the stream ends. */
static void disconnect_closed_cb(lv_event_t *e) {
    app_t *app = lv_event_get_user_data(e);
    if (!stream_manager_is_disconnecting(app->stream_manager)) {
        stream_manager_set_input_blocked(app->stream_manager, false);
    }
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
