#include <stdio.h>
#include <stdlib.h>

#include "app.h"
#include "basic.h"
#include "widgets.h"

#include "settings/app_settings.h"
#include "ui/app_ui.h"

/*
 * Streaming settings. Each row is a button: OK (or LEFT/RIGHT) changes the value and UP/DOWN moves between rows.
 * The values are saved on every change and apply from the next stream (the session is configured when it starts).
 */

typedef struct basic_fragment {
    lv_fragment_t base;
    app_t *app;
    lv_obj_t *bitrate_btn;
    lv_obj_t *keep_playing_btn;
} basic_fragment;

typedef struct bitrate_choice_t {
    int kbps;
    const char *name;
} bitrate_choice_t;

static const bitrate_choice_t bitrate_choices[] = {
        {5000,  "5 Mbps"},
        {8000,  "8 Mbps"},
        {12000, "12 Mbps"},
        {16000, "16 Mbps"},
        {20000, "20 Mbps"},
        {30000, "30 Mbps"},
        {-2,    "Adaptive"},
        {-1,    "Steam decides"},
};
#define BITRATE_CHOICE_COUNT ((int) (sizeof(bitrate_choices) / sizeof(bitrate_choices[0])))

static void constructor(lv_fragment_t *self, void *arg) {
    basic_fragment *fragment = (basic_fragment *) self;
    fragment->app = arg;
}

/** The choice that is the value, or the closest fixed one if the saved value isn't in the list. */
static int bitrate_index(int kbps) {
    int best = 0, best_diff = -1;
    for (int i = 0; i < BITRATE_CHOICE_COUNT; i++) {
        if (bitrate_choices[i].kbps == kbps) {
            return i;
        }
        if (kbps > 0 && bitrate_choices[i].kbps > 0) {
            int diff = abs(bitrate_choices[i].kbps - kbps);
            if (best_diff < 0 || diff < best_diff) {
                best = i;
                best_diff = diff;
            }
        }
    }
    return best;
}

static void update_labels(basic_fragment *fragment) {
    const app_settings_t *settings = fragment->app->settings;
    lv_obj_t *label = lv_obj_get_child(fragment->bitrate_btn, 0);
    lv_label_set_text_fmt(label, "Bitrate: %s", bitrate_choices[bitrate_index(settings->bitrate_kbps)].name);
    label = lv_obj_get_child(fragment->keep_playing_btn, 0);
    lv_label_set_text_fmt(label, "Keep playing after packet loss: %s", settings->keep_playing_after_loss ? "On" : "Off");
}

static void change_bitrate(basic_fragment *fragment, int step) {
    app_settings_t *settings = fragment->app->settings;
    int index = (bitrate_index(settings->bitrate_kbps) + step + BITRATE_CHOICE_COUNT) % BITRATE_CHOICE_COUNT;
    settings->bitrate_kbps = bitrate_choices[index].kbps;
}

static void change_keep_playing(basic_fragment *fragment) {
    app_settings_t *settings = fragment->app->settings;
    settings->keep_playing_after_loss = !settings->keep_playing_after_loss;
}

static void row_clicked(lv_event_t *e) {
    basic_fragment *fragment = lv_event_get_user_data(e);
    lv_obj_t *target = lv_event_get_target(e);
    if (target == fragment->bitrate_btn) {
        change_bitrate(fragment, 1);
    } else if (target == fragment->keep_playing_btn) {
        change_keep_playing(fragment);
    } else {
        return;
    }
    app_settings_save_streaming(fragment->app->settings);
    update_labels(fragment);
}

static void list_key(lv_event_t *e) {
    basic_fragment *fragment = lv_event_get_user_data(e);
    lv_obj_t *target = lv_event_get_target(e);
    if (!lv_obj_check_type(target, &lv_btn_class)) {
        return;
    }
    lv_group_t *group = lv_obj_get_group(target);
    switch (lv_event_get_key(e)) {
        case LV_KEY_UP:
            if (target != fragment->bitrate_btn) {
                lv_group_focus_prev(group);
            }
            break;
        case LV_KEY_DOWN:
            if (target != fragment->keep_playing_btn) {
                lv_group_focus_next(group);
            }
            break;
        case LV_KEY_LEFT:
        case LV_KEY_RIGHT: {
            if (target == fragment->bitrate_btn) {
                change_bitrate(fragment, lv_event_get_key(e) == LV_KEY_RIGHT ? 1 : -1);
            } else if (target == fragment->keep_playing_btn) {
                change_keep_playing(fragment);
            } else {
                break;
            }
            app_settings_save_streaming(fragment->app->settings);
            update_labels(fragment);
            break;
        }
        default:
            break;
    }
}

static lv_obj_t *create_obj(lv_fragment_t *self, lv_obj_t *container) {
    basic_fragment *fragment = (basic_fragment *) self;
    lv_obj_t *list = lv_obj_create(container);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, LV_PCT(100), LV_PCT(100));
    lv_obj_set_layout(list, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_ver(list, LV_DPX(15), 0);
    lv_obj_set_style_pad_hor(list, LV_DPX(20), 0);
    lv_obj_set_style_pad_row(list, LV_DPX(10), 0);
    lv_obj_add_event_cb(list, list_key, LV_EVENT_KEY, fragment);
    lv_obj_add_event_cb(list, row_clicked, LV_EVENT_CLICKED, fragment);

    fragment->bitrate_btn = settings_row_create(list);
    fragment->keep_playing_btn = settings_row_create(list);
    update_labels(fragment);

    lv_obj_t *hint = lv_label_create(list);
    lv_obj_set_width(hint, LV_PCT(100));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    lv_label_set_text(hint, "Changes apply the next time you start streaming. A lower bitrate is more stable on "
                            "Wi-Fi; a higher one looks sharper but needs a clean connection. If the picture breaks "
                            "up, or the stream ends, try a lower value.");
    return list;
}

const lv_fragment_class_t settings_basic_fragment_class = {
        .constructor_cb = constructor,
        .create_obj_cb = create_obj,
        .instance_size = sizeof(basic_fragment),
};
