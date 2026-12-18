#include <stdio.h>
#include <stdlib.h>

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
        case LV_KEY_RIGHT:
            input_toggle(fragment, index);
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

/* About pane */

typedef struct about_fragment {
    lv_fragment_t base;
    app_t *app;
} about_fragment;

static void about_ctor(lv_fragment_t *self, void *arg) {
    about_fragment *fragment = (about_fragment *) self;
    fragment->app = arg;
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

    settings_info_row_create(list, "Detailed log", applog_is_debug() ? "On" : "Off");
    settings_info_row_create(list, "Log file", applog_path() != NULL ? applog_path() : "(none)");

    lv_obj_t *note = lv_label_create(list);
    lv_obj_set_width(note, LV_PCT(100));
    lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(note, app->ui->font.small, 0);
    lv_obj_set_style_text_color(note, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_label_set_text_static(note, "Steam Link-style streaming interface for LG webOS and desktop, built with "
                                    "ihslib, SS4S and LVGL. Layout inspired by Moonlight TV.");
    return list;
}

const lv_fragment_class_t settings_about_fragment_class = {
        .constructor_cb = about_ctor,
        .create_obj_cb = about_create_obj,
        .instance_size = sizeof(about_fragment),
};
