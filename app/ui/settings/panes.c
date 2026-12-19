#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "panes.h"

#include "app.h"
#include "config.h"
#include "ss4s.h"
#include "lvgl/theme.h"
#include "settings/app_settings.h"
#include "ui/app_ui.h"
#include "lvgl/ext/lv_dir_focus.h"
#include "util/applog.h"
#include "widgets.h"

/*
 * Settings panes that sit in the right-hand detail area next to the category list, moonlight-tv style:
 *  - Input: what reaches the host (input forwarding and LG Magic Remote pointer mode).
 *  - Decoder: active SS4S video/audio modules and streaming profile.
 *  - About: version, system and log information.
 * The Streaming pane lives in basic.c.
 */

enum {
    INPUT_ROW_FORWARDING,
    INPUT_ROW_POINTER,
    INPUT_ROW_COUNT,
};

typedef struct input_fragment {
    lv_fragment_t base;
    app_t *app;
    lv_obj_t *rows[INPUT_ROW_COUNT];
} input_fragment;

static void input_ctor(lv_fragment_t *self, void *arg);

static lv_obj_t *input_create_obj(lv_fragment_t *self, lv_obj_t *container);

static void input_update_labels(input_fragment *fragment) {
    app_settings_t *settings = fragment->app->settings;
    settings_kv_row_set_value(fragment->rows[INPUT_ROW_FORWARDING], settings->enable_input ? "On" : "Off");
    settings_kv_row_set_value(fragment->rows[INPUT_ROW_POINTER],
                              settings->relmouse ? "Relative mouse" : "Direct (Magic Remote)");
}

static int input_row_index(input_fragment *fragment, lv_obj_t *obj) {
    for (int i = 0; i < INPUT_ROW_COUNT; i++) {
        if (fragment->rows[i] == obj) {
            return i;
        }
    }
    return -1;
}

static void input_toggle(input_fragment *fragment, int index) {
    app_settings_t *settings = fragment->app->settings;
    if (index == INPUT_ROW_FORWARDING) {
        settings->enable_input = !settings->enable_input;
    } else if (index == INPUT_ROW_POINTER) {
        settings->relmouse = !settings->relmouse;
    } else {
        return;
    }
    app_settings_save_streaming(settings);
    input_update_labels(fragment);
}

static void input_row_clicked(lv_event_t *e) {
    input_fragment *fragment = lv_event_get_user_data(e);
    int index = input_row_index(fragment, lv_event_get_target(e));
    if (index >= 0) {
        input_toggle(fragment, index);
    }
}

static void input_list_key(lv_event_t *e) {
    input_fragment *fragment = lv_event_get_user_data(e);
    lv_obj_t *target = lv_event_get_target(e);
    int index = input_row_index(fragment, target);
    if (index < 0) {
        return;
    }
    lv_group_t *group = lv_obj_get_group(target);
    uint32_t key = lv_event_get_key(e);
    switch (key) {
        case LV_KEY_UP:
            if (index == 0) {
                // From the first row this moves back to the highlighted category on the left
                if (!lv_obj_focus_dir(target, LV_DIR_TOP) && group != NULL) {
                    lv_group_focus_prev(group);
                }
            } else if (group != NULL) {
                lv_group_focus_prev(group);
            }
            break;
        case LV_KEY_DOWN:
            if (index < INPUT_ROW_COUNT - 1 && group != NULL) {
                lv_group_focus_next(group);
            }
            break;
        case LV_KEY_LEFT:
            // Toggles change only with OK; LEFT returns to the category list.
            lv_obj_focus_dir(target, LV_DIR_LEFT);
            break;
        case LV_KEY_RIGHT:
            break;
        default:
            break;
    }
}

static void input_ctor(lv_fragment_t *self, void *arg) {
    input_fragment *fragment = (input_fragment *) self;
    fragment->app = arg;
}

static lv_obj_t *input_create_obj(lv_fragment_t *self, lv_obj_t *container) {
    input_fragment *fragment = (input_fragment *) self;
    lv_obj_t *list = lv_obj_create(container);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, LV_PCT(100), LV_PCT(100));
    lv_obj_set_layout(list, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_ver(list, LV_DPX(20), 0);
    lv_obj_set_style_pad_hor(list, LV_DPX(24), 0);
    lv_obj_set_style_pad_row(list, LV_DPX(12), 0);
    lv_obj_add_event_cb(list, input_list_key, LV_EVENT_KEY, fragment);
    lv_obj_add_event_cb(list, input_row_clicked, LV_EVENT_CLICKED, fragment);

    lv_obj_t *title = lv_label_create(list);
    lv_obj_set_style_text_font(title, fragment->app->ui->font.heading3, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(APP_COLOR_ACCENT), 0);
    lv_label_set_text_static(title, "Input");

    fragment->rows[INPUT_ROW_FORWARDING] = settings_kv_row_create(list, "Input forwarding", "");
    fragment->rows[INPUT_ROW_POINTER] = settings_kv_row_create(list, "Pointer mode", "");
    input_update_labels(fragment);

    lv_obj_t *note = lv_label_create(list);
    lv_obj_set_width(note, LV_PCT(100));
    lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(note, fragment->app->ui->font.small, 0);
    lv_obj_set_style_text_color(note, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_label_set_text_static(note, "Direct pointer maps the LG Magic Remote pointer straight to the PC cursor "
                                    "(recommended on webOS). Relative mouse sends movement deltas and suits games that "
                                    "capture the mouse. Input forwarding must be on for the remote or a gamepad to "
                                    "control the host. Changes apply from the next stream.");
    return list;
}

const lv_fragment_class_t settings_input_fragment_class = {
        .constructor_cb = input_ctor,
        .create_obj_cb = input_create_obj,
        .instance_size = sizeof(input_fragment),
};

/* Decoder pane */

typedef struct decoder_fragment {
    lv_fragment_t base;
    app_t *app;
} decoder_fragment;

static void decoder_ctor(lv_fragment_t *self, void *arg) {
    decoder_fragment *fragment = (decoder_fragment *) self;
    fragment->app = arg;
}

static lv_obj_t *decoder_create_obj(lv_fragment_t *self, lv_obj_t *container) {
    decoder_fragment *fragment = (decoder_fragment *) self;
    app_t *app = fragment->app;
    lv_obj_t *list = lv_obj_create(container);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, LV_PCT(100), LV_PCT(100));
    lv_obj_set_layout(list, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_ver(list, LV_DPX(20), 0);
    lv_obj_set_style_pad_hor(list, LV_DPX(24), 0);
    lv_obj_set_style_pad_row(list, LV_DPX(12), 0);

    lv_obj_t *title = lv_label_create(list);
    lv_obj_set_style_text_font(title, app->ui->font.heading3, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(APP_COLOR_ACCENT), 0);
    lv_label_set_text_static(title, "Decoder");

    const char *video_mod = SS4S_GetVideoModuleName();
    const char *audio_mod = SS4S_GetAudioModuleName();
    settings_info_row_create(list, "Video module", video_mod != NULL ? video_mod : "auto");
    settings_info_row_create(list, "Audio module", audio_mod != NULL ? audio_mod : "auto");
    settings_info_row_create(list, "Target stream", "1920 × 1080 @ 60 fps");
    settings_info_row_create(list, "FEC & quality", "FEC On · Quality 2");

    lv_obj_t *note = lv_label_create(list);
    lv_obj_set_width(note, LV_PCT(100));
    lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(note, app->ui->font.small, 0);
    lv_obj_set_style_text_color(note, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_label_set_text_static(note, "Modules are selected automatically by SS4S for this TV. HEVC (H.265) is enabled "
                                    "automatically when supported by the video decoder. Press Back during a stream to "
                                    "inspect live codec, resolution, fps and network statistics.");
    return list;
}

const lv_fragment_class_t settings_decoder_fragment_class = {
        .constructor_cb = decoder_ctor,
        .create_obj_cb = decoder_create_obj,
        .instance_size = sizeof(decoder_fragment),
};

/* About pane with live terminal/console tail */

#define ABOUT_LOG_TAIL_SIZE 2560
#define ABOUT_LOG_MAX_LINES 14
#define ABOUT_LOG_REFRESH_MS 1000

typedef struct about_fragment {
    lv_fragment_t base;
    app_t *app;
    lv_obj_t *console_box;
    lv_obj_t *console_text;
    lv_timer_t *timer;
    char *tail;
    char *shown;
    bool initialized;
} about_fragment;

static void about_ctor(lv_fragment_t *self, void *arg) {
    about_fragment *fragment = (about_fragment *) self;
    fragment->app = arg;
}

static size_t about_keep_last_lines(char *text, size_t len, int max_lines) {
    if (len > 0 && text[len - 1] == '\n') {
        text[--len] = '\0';
    }
    int lines = 0;
    size_t start = 0;
    for (size_t i = len; i > 0; i--) {
        if (text[i - 1] == '\n') {
            lines++;
            if (lines >= max_lines) {
                start = i;
                break;
            }
        }
    }
    if (start > 0) {
        memmove(text, text + start, len - start + 1);
        len -= start;
    }
    return len;
}

static void about_refresh_console(about_fragment *fragment) {
    if (fragment->tail == NULL || fragment->shown == NULL || fragment->console_text == NULL) {
        return;
    }
    size_t len = applog_snapshot(fragment->tail, ABOUT_LOG_TAIL_SIZE);
    len = about_keep_last_lines(fragment->tail, len, ABOUT_LOG_MAX_LINES);
    const char *text = len > 0 ? fragment->tail : "$ waiting for log output...";
    if (strcmp(fragment->shown, text) == 0) {
        return;
    }
    snprintf(fragment->shown, ABOUT_LOG_TAIL_SIZE, "%s", text);
    bool stick_to_bottom = !fragment->initialized;
    if (fragment->console_box != NULL && !stick_to_bottom) {
        stick_to_bottom = lv_obj_get_scroll_bottom(fragment->console_box) <= LV_DPX(36);
    }
    lv_label_set_text(fragment->console_text, text);
    if (fragment->console_box != NULL && stick_to_bottom) {
        lv_obj_update_layout(fragment->console_box);
        lv_obj_scroll_by(fragment->console_box, 0, -lv_obj_get_scroll_bottom(fragment->console_box), LV_ANIM_OFF);
    }
    fragment->initialized = true;
}

static void about_console_timer_cb(lv_timer_t *timer) {
    about_refresh_console(timer->user_data);
}

static void about_console_key_cb(lv_event_t *e) {
    lv_obj_t *target = lv_event_get_current_target(e);
    uint32_t key = lv_event_get_key(e);
    if (key == LV_KEY_LEFT) {
        lv_obj_focus_dir(target, LV_DIR_LEFT);
    }
}

static lv_obj_t *about_term_dot(lv_obj_t *parent, uint32_t hex_color) {
    lv_obj_t *dot = lv_obj_create(parent);
    lv_obj_remove_style_all(dot);
    lv_obj_clear_flag(dot, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(dot, LV_DPX(10), LV_DPX(10));
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, lv_color_hex(hex_color), 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_90, 0);
    return dot;
}

static lv_obj_t *about_create_obj(lv_fragment_t *self, lv_obj_t *container) {
    about_fragment *fragment = (about_fragment *) self;
    app_t *app = fragment->app;
    lv_obj_t *list = lv_obj_create(container);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, LV_PCT(100), LV_PCT(100));
    lv_obj_set_layout(list, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_ver(list, LV_DPX(20), 0);
    lv_obj_set_style_pad_hor(list, LV_DPX(24), 0);
    lv_obj_set_style_pad_row(list, LV_DPX(12), 0);

    lv_obj_t *title = lv_label_create(list);
    lv_obj_set_style_text_font(title, app->ui->font.heading3, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(APP_COLOR_ACCENT), 0);
    lv_label_set_text_static(title, "About");

    char version_str[96];
    snprintf(version_str, sizeof(version_str), "%s (%s)", IHSPLAY_VERSION_STRING, IHSPLAY_GIT_COMMIT);
    settings_info_row_create(list, "IHSplay", version_str);

    char *os_str = os_info_str(&app->os_info);
    settings_info_row_create(list, "System", os_str != NULL ? os_str : "unknown");
    if (os_str != NULL) {
        free(os_str);
    }

    /* Live terminal / console window (only the newest lines from the in-memory ring buffer). */
    lv_obj_t *term = lv_obj_create(list);
    lv_obj_remove_style_all(term);
    lv_obj_clear_flag(term, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_width(term, LV_PCT(100));
    lv_obj_set_flex_grow(term, 1);
    lv_obj_set_layout(term, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(term, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_color(term, lv_color_hex(0x050911), 0);
    lv_obj_set_style_bg_opa(term, LV_OPA_90, 0);
    lv_obj_set_style_radius(term, LV_DPX(APP_RADIUS_CARD), 0);
    lv_obj_set_style_border_width(term, LV_DPX(1), 0);
    lv_obj_set_style_border_color(term, lv_color_white(), 0);
    lv_obj_set_style_border_opa(term, LV_OPA_20, 0);
    lv_obj_set_style_pad_all(term, 0, 0);

    lv_obj_t *term_bar = lv_obj_create(term);
    lv_obj_remove_style_all(term_bar);
    lv_obj_clear_flag(term_bar, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(term_bar, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_layout(term_bar, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(term_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(term_bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_color(term_bar, lv_color_hex(APP_COLOR_GLASS_BG), 0);
    lv_obj_set_style_bg_opa(term_bar, LV_OPA_60, 0);
    lv_obj_set_style_border_side(term_bar, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(term_bar, LV_DPX(1), 0);
    lv_obj_set_style_border_color(term_bar, lv_color_white(), 0);
    lv_obj_set_style_border_opa(term_bar, LV_OPA_10, 0);
    lv_obj_set_style_pad_hor(term_bar, LV_DPX(16), 0);
    lv_obj_set_style_pad_ver(term_bar, LV_DPX(8), 0);

    lv_obj_t *term_left = lv_obj_create(term_bar);
    lv_obj_remove_style_all(term_left);
    lv_obj_clear_flag(term_left, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(term_left, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_layout(term_left, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(term_left, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(term_left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(term_left, LV_DPX(7), 0);
    about_term_dot(term_left, 0xff5f57);
    about_term_dot(term_left, 0xfebc2e);
    about_term_dot(term_left, 0x28c840);
    lv_obj_t *term_title = lv_label_create(term_left);
    lv_obj_set_style_text_font(term_title, app->ui->font.small, 0);
    lv_obj_set_style_text_color(term_title, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_obj_set_style_pad_left(term_title, LV_DPX(8), 0);
    lv_label_set_text_static(term_title, "console  ·  live tail");

    lv_obj_t *term_badge = lv_label_create(term_bar);
    lv_obj_set_style_text_font(term_badge, app->ui->font.small, 0);
    lv_obj_set_style_text_color(term_badge, lv_color_hex(applog_is_debug() ? APP_COLOR_PLAY_OUTLINE : APP_COLOR_ACCENT), 0);
    lv_label_set_text_fmt(term_badge, "LIVE · %s", applog_is_debug() ? "DEBUG" : "INFO");

    lv_obj_t *box = lv_obj_create(term);
    lv_obj_remove_style_all(box);
    lv_obj_set_width(box, LV_PCT(100));
    lv_obj_set_flex_grow(box, 1);
    lv_obj_set_style_pad_all(box, LV_DPX(14), 0);
    lv_obj_set_style_radius(box, LV_DPX(APP_RADIUS_CARD), 0);
    lv_obj_set_style_outline_width(box, LV_DPX(2), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_color(box, lv_color_hex(APP_COLOR_ACCENT), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_opa(box, LV_OPA_80, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_pad(box, -LV_DPX(2), LV_STATE_FOCUS_KEY);
    lv_obj_add_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_WITH_ARROW);
    lv_obj_set_scroll_dir(box, LV_DIR_VER);
    lv_obj_add_event_cb(box, about_console_key_cb, LV_EVENT_KEY, fragment);

    lv_obj_t *text = lv_label_create(box);
    lv_obj_set_width(text, LV_PCT(100));
    lv_label_set_long_mode(text, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(text, app->ui->font.small, 0);
    lv_obj_set_style_text_color(text, lv_color_hex(0xd0e6fa), 0);
    lv_obj_set_style_text_line_space(text, LV_DPX(3), 0);

    fragment->console_box = box;
    fragment->console_text = text;
    fragment->tail = malloc(ABOUT_LOG_TAIL_SIZE);
    fragment->shown = calloc(1, ABOUT_LOG_TAIL_SIZE);
    fragment->initialized = false;
    about_refresh_console(fragment);

    lv_group_t *group = lv_group_get_default();
    if (group != NULL) {
        lv_group_add_obj(group, box);
    }
    fragment->timer = lv_timer_create(about_console_timer_cb, ABOUT_LOG_REFRESH_MS, fragment);
    return list;
}

static void about_free(about_fragment *fragment) {
    if (fragment->timer != NULL) {
        lv_timer_del(fragment->timer);
        fragment->timer = NULL;
    }
    free(fragment->tail);
    fragment->tail = NULL;
    free(fragment->shown);
    fragment->shown = NULL;
    fragment->console_box = NULL;
    fragment->console_text = NULL;
}

static void about_obj_will_delete(lv_fragment_t *self, lv_obj_t *obj) {
    LV_UNUSED(obj);
    about_free((about_fragment *) self);
}

static void about_destructor(lv_fragment_t *self) {
    about_free((about_fragment *) self);
}

const lv_fragment_class_t settings_about_fragment_class = {
        .constructor_cb = about_ctor,
        .destructor_cb = about_destructor,
        .create_obj_cb = about_create_obj,
        .obj_will_delete_cb = about_obj_will_delete,
        .instance_size = sizeof(about_fragment),
};
