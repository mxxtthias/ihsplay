#include "backend/input_manager.h"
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
    lv_obj_t *quality_dot;
    lv_obj_t *quality_label;
    lv_obj_t *bars[STREAM_HISTORY_MAX];
    lv_obj_t *resume_btn;
    lv_obj_t *mouse_btn;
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

static void mouse_clicked_cb(lv_event_t *e);

static void action_key_cb(lv_event_t *e);

static void disconnect_confirm_cb(lv_event_t *e);

static void disconnect_closed_cb(lv_event_t *e);

static void stats_timer_cb(lv_timer_t *timer);

static bool format_stats(streaming_overlay_fragment_t *fragment, char *out, size_t size);

static void update_info(streaming_overlay_fragment_t *fragment);

static void update_quality(streaming_overlay_fragment_t *fragment);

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

static uint32_t quality_color(uint8_t quality) {
    switch (quality) {
        case STREAM_QUALITY_GOOD:
            return APP_COLOR_PLAY_HOVER;
        case STREAM_QUALITY_FAIR:
            return 0xf0b429;
        case STREAM_QUALITY_POOR:
            return 0xe5484d;
        default:
            return APP_COLOR_TEXT_MUTED;
    }
}

static const char *quality_text(uint8_t quality) {
    switch (quality) {
        case STREAM_QUALITY_GOOD:
            return "Good connection";
        case STREAM_QUALITY_FAIR:
            return "Fair connection";
        case STREAM_QUALITY_POOR:
            return "Poor connection";
        default:
            return "Measuring...";
    }
}

static void update_quality(streaming_overlay_fragment_t *fragment) {
    if (fragment->quality_dot == NULL || fragment->quality_label == NULL) {
        return;
    }
    stream_manager_stats_t stats;
    stream_quality_t quality = STREAM_QUALITY_UNKNOWN;
    if (stream_manager_get_stats(fragment->app->stream_manager, &stats)) {
        quality = stream_manager_quality_of(&stats);
    }
    lv_obj_set_style_bg_color(fragment->quality_dot, lv_color_hex(quality_color(quality)), 0);
    lv_obj_set_style_text_color(fragment->quality_label, lv_color_hex(quality_color(quality)), 0);
    lv_label_set_text_static(fragment->quality_label, quality_text(quality));

    stream_manager_history_t history;
    stream_manager_get_history(fragment->app->stream_manager, &history);
    uint32_t peak = 1000;
    for (uint32_t i = 0; i < history.count; i++) {
        if (history.kbps[i] > peak) {
            peak = history.kbps[i];
        }
    }
    // Newest sample on the right: older bars shift left, unused ones on the left stay as faint stubs
    uint32_t first_used = STREAM_HISTORY_MAX - history.count;
    for (uint32_t i = 0; i < STREAM_HISTORY_MAX; i++) {
        lv_obj_t *bar = fragment->bars[i];
        if (bar == NULL) {
            continue;
        }
        if (i < first_used) {
            lv_obj_set_height(bar, LV_DPX(3));
            lv_obj_set_style_bg_color(bar, lv_color_hex(APP_COLOR_GLASS_LIGHT), 0);
            lv_obj_set_style_bg_opa(bar, LV_OPA_40, 0);
            continue;
        }
        uint32_t k = i - first_used;
        lv_obj_set_height(bar, LV_DPX(3 + (int) ((uint64_t) history.kbps[k] * 17 / peak)));
        lv_obj_set_style_bg_color(bar, lv_color_hex(quality_color(history.quality[k])), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    }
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
    update_quality(fragment);
}

/** Mouse mode is driven with a gamepad, so its button is only there while one is connected. */
static void update_mouse_button(streaming_overlay_fragment_t *fragment) {
    if (fragment->mouse_btn == NULL) {
        return;
    }
    if (input_manager_sdl_gamepad_count(fragment->app->input_manager) > 0) {
        lv_obj_clear_flag(fragment->mouse_btn, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_group_t *group = lv_group_get_default();
    if (group != NULL && lv_group_get_focused(group) == fragment->mouse_btn) {
        lv_group_focus_obj(fragment->resume_btn);
    }
    lv_obj_add_flag(fragment->mouse_btn, LV_OBJ_FLAG_HIDDEN);
}

static void stats_timer_cb(lv_timer_t *timer) {
    update_mouse_button(timer->user_data);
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

    lv_obj_t *title_row = lv_obj_create(info);
    lv_obj_remove_style_all(title_row);
    lv_obj_clear_flag(title_row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(title_row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_layout(title_row, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(title_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(title_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(title_row, LV_DPX(14), 0);

    lv_obj_t *title = lv_label_create(title_row);
    lv_obj_set_style_max_width(title, LV_PCT(62), 0);
    /* No LV_LABEL_LONG_DOT here: that mode edits the text buffer in place when the text doesn't fit, and at
     * creation time the parent column still has width 0, so it overwrote a read-only string literal and crashed
     * the app as soon as the overlay opened. Clip + a normal (copied) text is safe. */
    lv_label_set_long_mode(title, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(title, fragment->app->ui->font.heading2, 0);
    lv_obj_set_style_text_color(title, lv_color_white(), 0);
    lv_label_set_text(title, "Stream info");

    /* Connection quality: a colored dot and one word, from RTT, losses and dropped frames of the last sample. */
    lv_obj_t *chip = lv_obj_create(title_row);
    lv_obj_remove_style_all(chip);
    lv_obj_clear_flag(chip, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(chip, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_layout(chip, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(chip, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(chip, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(chip, LV_DPX(6), 0);
    lv_obj_t *quality_dot = lv_obj_create(chip);
    lv_obj_remove_style_all(quality_dot);
    lv_obj_clear_flag(quality_dot, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(quality_dot, LV_DPX(10), LV_DPX(10));
    lv_obj_set_style_radius(quality_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(quality_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(quality_dot, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_obj_t *quality_label = lv_label_create(chip);
    lv_obj_set_style_text_font(quality_label, fragment->app->ui->font.small, 0);
    lv_obj_set_style_text_color(quality_label, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_label_set_text_static(quality_label, "...");
    center_text_ink(quality_label, fragment->app->ui->font.small);
    fragment->quality_dot = quality_dot;
    fragment->quality_label = quality_label;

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

    /* Bitrate history, one bar per sample (about two minutes): its height is the bitrate, its color the quality
     * of that moment. A dip or a red bar shows when and for how long the link had trouble. */
    lv_obj_t *strip = lv_obj_create(info);
    lv_obj_remove_style_all(strip);
    lv_obj_clear_flag(strip, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(strip, LV_PCT(100), LV_DPX(20));
    lv_obj_set_layout(strip, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(strip, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(strip, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(strip, LV_DPX(3), 0);
    for (int i = 0; i < STREAM_HISTORY_MAX; i++) {
        lv_obj_t *bar = lv_obj_create(strip);
        lv_obj_remove_style_all(bar);
        lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(bar, LV_DPX(8), LV_DPX(3));
        lv_obj_set_style_radius(bar, LV_DPX(1), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(APP_COLOR_GLASS_LIGHT), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_40, 0);
        fragment->bars[i] = bar;
    }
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
    lv_obj_set_style_pad_gap(actions, LV_DPX(10), 0);
    /* Buttons sit at the edge of this shrink-wrapped row: let their focus glow spill out. */
    lv_obj_add_flag(actions, LV_OBJ_FLAG_OVERFLOW_VISIBLE);

    /* Both buttons size themselves from their content with the same left/right padding (and a minimum width),
     * so the icon + text pair is always centered, whatever the text width. */
    lv_obj_t *resume = lv_btn_create(actions);
    lv_obj_set_size(resume, LV_SIZE_CONTENT, LV_DPX(52));
    lv_obj_set_style_min_width(resume, 0, 0);
    lv_obj_set_style_radius(resume, LV_DPX(APP_RADIUS_BTN), 0);
    lv_obj_set_style_pad_hor(resume, LV_DPX(16), 0);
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

    lv_obj_t *mouse = lv_btn_create(actions);
    lv_obj_set_size(mouse, LV_SIZE_CONTENT, LV_DPX(52));
    lv_obj_set_style_min_width(mouse, 0, 0);
    lv_obj_set_style_radius(mouse, LV_DPX(APP_RADIUS_BTN), 0);
    lv_obj_set_style_pad_hor(mouse, LV_DPX(16), 0);
    lv_obj_set_style_pad_ver(mouse, 0, 0);
    lv_obj_set_style_pad_column(mouse, LV_DPX(10), 0);
    lv_obj_set_flex_flow(mouse, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(mouse, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(mouse, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(mouse, mouse_clicked_cb, LV_EVENT_CLICKED, self);
    lv_obj_add_event_cb(mouse, action_key_cb, LV_EVENT_KEY, self);
    lv_obj_t *mouse_icon = lv_label_create(mouse);
    lv_obj_set_style_text_font(mouse_icon, fragment->app->ui->iconfont.heading3, 0);
    lv_obj_set_style_text_color(mouse_icon, lv_color_white(), 0);
    lv_label_set_text_static(mouse_icon, BS_SYMBOL_WINDOW_DESKTOP);
    center_icon_ink(mouse_icon, fragment->app->ui->iconfont.heading3, BS_SYMBOL_WINDOW_DESKTOP);
    lv_obj_t *mouse_label = lv_label_create(mouse);
    lv_obj_set_style_text_font(mouse_label, fragment->app->ui->font.heading3, 0);
    lv_obj_set_style_text_color(mouse_label, lv_color_white(), 0);
    center_text_ink(mouse_label, fragment->app->ui->font.heading3);
    lv_label_set_text_static(mouse_label,
                             stream_manager_is_mouse_mode(fragment->app->stream_manager) ? "Gamepad" : "Mouse");
    fragment->mouse_btn = mouse;

    lv_obj_t *quit = lv_btn_create(actions);
    lv_obj_set_size(quit, LV_SIZE_CONTENT, LV_DPX(52));
    lv_obj_set_style_min_width(quit, 0, 0);
    lv_obj_set_style_radius(quit, LV_DPX(APP_RADIUS_BTN), 0);
    lv_obj_set_style_bg_color(quit, lv_color_hex(APP_COLOR_DANGER), 0);
    lv_obj_set_style_bg_opa(quit, LV_OPA_COVER, 0);
    lv_obj_set_style_border_opa(quit, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(quit, lv_color_hex(APP_COLOR_DANGER_FOCUS), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_bg_opa(quit, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_shadow_color(quit, lv_color_hex(APP_COLOR_DANGER_FOCUS), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_pad_hor(quit, LV_DPX(16), 0);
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
    update_mouse_button(fragment);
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
    fragment->mouse_btn = NULL;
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
    // Left to right: Resume, Mouse, Disconnect
    lv_obj_t *buttons[] = {fragment->resume_btn, fragment->mouse_btn, fragment->quit_btn};
    int step = key == LV_KEY_RIGHT ? 1 : (key == LV_KEY_LEFT ? -1 : 0);
    for (int i = 0; i < 3; i++) {
        if (step == 0 || target != buttons[i]) {
            continue;
        }
        // Skip the Mouse button while it is hidden
        for (int next = i + step; next >= 0 && next < 3; next += step) {
            if (buttons[next] != NULL && !lv_obj_has_flag(buttons[next], LV_OBJ_FLAG_HIDDEN)) {
                lv_group_focus_obj(buttons[next]);
                return;
            }
        }
        return;
    }
}

static void mouse_clicked_cb(lv_event_t *e) {
    streaming_overlay_fragment_t *fragment = lv_event_get_user_data(e);
    stream_manager_t *manager = fragment->app->stream_manager;
    stream_manager_set_mouse_mode(manager, !stream_manager_is_mouse_mode(manager));
    stream_manager_set_overlay_opened(manager, false);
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
