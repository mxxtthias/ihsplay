#include <stdio.h>
#include <stdlib.h>

#include "app.h"
#include "basic.h"
#include "widgets.h"

#include "settings/app_settings.h"
#include "ui/app_ui.h"
#include "lvgl/theme.h"
#include "lvgl/ext/lv_dir_focus.h"
#include "lvgl/ext/msgbox_ext.h"
#include "util/speedtest.h"

/*
 * Streaming settings. Each row is a button: OK changes the value, UP/DOWN moves between rows and LEFT returns to the
 * category list. The values are saved on every change and apply from the next stream (the session is configured
 * when it starts). "Test connection speed" measures the TV's download speed and picks the bitrate from it.
 */

enum {
    ROW_BITRATE,
    ROW_RESOLUTION,
    ROW_FPS,
    ROW_CODEC,
    ROW_QUALITY,
    ROW_KEEP_PLAYING,
    ROW_SMOOTH_VIDEO,
    ROW_SPEED_TEST,
    ROW_RESET,
    ROW_COUNT,
};

/* Steam's quality preference in the order it is cycled through. */
static const struct {
    int value;
    const char *name;
} quality_choices[] = {{-1, "Automatic"}, {1, "Fast"}, {2, "Balanced"}, {3, "Beautiful"}};
#define QUALITY_CHOICE_COUNT ((int) (sizeof(quality_choices) / sizeof(quality_choices[0])))

static int quality_index(int value) {
    for (int i = 0; i < QUALITY_CHOICE_COUNT; i++) {
        if (quality_choices[i].value == value) {
            return i;
        }
    }
    return 2;
}

typedef struct basic_fragment {
    lv_fragment_t base;
    app_t *app;
    lv_obj_t *rows[ROW_COUNT];
    lv_obj_t *status;
    lv_timer_t *timer;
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

/* The bitrate being edited: the one of the computer picked in the launcher (or the general one if none is). */
static int current_bitrate(const app_settings_t *settings) {
    return app_settings_bitrate_for_host(settings, settings->selected_host_id);
}

static void update_labels(basic_fragment *fragment) {
    const app_settings_t *settings = fragment->app->settings;
    settings_kv_row_set_value(fragment->rows[ROW_BITRATE], bitrate_choices[bitrate_index(current_bitrate(settings))].name);
    settings_kv_row_set_value(fragment->rows[ROW_RESOLUTION], settings->max_height == 720 ? "720p" : "1080p");
    settings_kv_row_set_value(fragment->rows[ROW_FPS], settings->max_fps == 30 ? "30 fps" : "60 fps");
    settings_kv_row_set_value(fragment->rows[ROW_CODEC], settings->codec_mode == 1 ? "H.264 only" : "Automatic");
    settings_kv_row_set_value(fragment->rows[ROW_QUALITY], quality_choices[quality_index(settings->quality)].name);
    settings_kv_row_set_value(fragment->rows[ROW_KEEP_PLAYING],
                              settings->keep_playing_after_loss ? "Keep playing" : "Freeze");
    settings_kv_row_set_value(fragment->rows[ROW_SMOOTH_VIDEO],
                              !settings->smooth_video ? "Off" : (settings->max_fps == 30 ? "Needs 60 fps" : "On"));
}

static void set_status(basic_fragment *fragment, const char *text) {
    lv_label_set_text(fragment->status, text);
    /* Long results (speed test) can be taller than the pane: bring the whole box into view. */
    lv_obj_scroll_to_view(lv_obj_get_parent(fragment->status), LV_ANIM_ON);
}

static void change_bitrate(basic_fragment *fragment, int step) {
    app_settings_t *settings = fragment->app->settings;
    int index = (bitrate_index(current_bitrate(settings)) + step + BITRATE_CHOICE_COUNT) % BITRATE_CHOICE_COUNT;
    app_settings_set_bitrate_for_host(settings, settings->selected_host_id, bitrate_choices[index].kbps);
}

static void change_keep_playing(basic_fragment *fragment) {
    app_settings_t *settings = fragment->app->settings;
    settings->keep_playing_after_loss = !settings->keep_playing_after_loss;
}

static int row_index(basic_fragment *fragment, lv_obj_t *obj) {
    for (int i = 0; i < ROW_COUNT; i++) {
        if (fragment->rows[i] == obj) {
            return i;
        }
    }
    return -1;
}

static void speed_poll(lv_timer_t *timer) {
    basic_fragment *fragment = timer->user_data;
    speedtest_state_t state = speedtest_state();
    char text[384];
    if (state == SPEEDTEST_RUNNING) {
        snprintf(text, sizeof(text), "Testing the connection... %.0f Mbps. Press Back to cancel.",
                 speedtest_live_mbps());
        set_status(fragment, text);
        return;
    }
    lv_timer_del(timer);
    fragment->timer = NULL;
    if (state == SPEEDTEST_DONE) {
        char server[128];
        double mbps = speedtest_result(server, sizeof(server));
        app_settings_t *settings = fragment->app->settings;
        app_settings_set_bitrate_for_host(settings, settings->selected_host_id, speedtest_recommend_bitrate_kbps(mbps));
        app_settings_save_streaming(settings);
        update_labels(fragment);
        if (current_bitrate(settings) == -2) {
            snprintf(text, sizeof(text), "The TV downloaded at %.0f Mbps (from %s). Bitrate set to Adaptive: the line "
                                         "can carry more, but Adaptive lets Steam reach up to 30 Mbps and lower the rate "
                                         "when packets are lost. This measures the internet connection, not the link "
                                         "between the TV and the PC: if it still stutters, pick a lower fixed value.",
                     mbps, server);
        } else {
            snprintf(text, sizeof(text), "The TV downloaded at %.0f Mbps (from %s). Bitrate set to %s: about half of "
                                         "that, up to 20 Mbps fixed. This measures the internet connection, not the link "
                                         "between the TV and the PC: if the picture still breaks up, choose Adaptive or "
                                         "a lower value.",
                     mbps, server, bitrate_choices[bitrate_index(current_bitrate(settings))].name);
        }
        set_status(fragment, text);
    } else if (state == SPEEDTEST_FAILED) {
        set_status(fragment, "Couldn't reach a test server. Check that the TV is online. The bitrate was not changed.");
    }
    speedtest_reset();
}

static void start_speed_test(basic_fragment *fragment) {
    if (fragment->timer != NULL) {
        return;
    }
    speedtest_reset();
    if (!speedtest_start()) {
        set_status(fragment, "The last test is still stopping. Try again in a moment.");
        return;
    }
    set_status(fragment, "Testing the connection... The TV downloads a test file for about 7 seconds.");
    fragment->timer = lv_timer_create(speed_poll, 250, fragment);
}

/* "Reset settings?" dialog: Reset puts everything in Settings back to its defaults; paired computers are kept. */
static void reset_answer_cb(lv_event_t *e) {
    basic_fragment *fragment = lv_event_get_user_data(e);
    lv_obj_t *msgbox = lv_event_get_current_target(e);
    if (lv_msgbox_get_active_btn(msgbox) == 0) {
        app_settings_reset_streaming(fragment->app->settings);
        app_settings_save_streaming(fragment->app->settings);
        update_labels(fragment);
        set_status(fragment, "Settings are back to their defaults.");
    }
    lv_msgbox_close_async(msgbox);
}

static void ask_reset(basic_fragment *fragment) {
    static const char *btn_txts[] = {"Reset", "Cancel", ""};
    lv_obj_t *mbox = lv_msgbox_create(NULL, "Reset settings?",
                                      "Bitrate, picture, input and interface settings go back to their defaults. Paired "
                                      "computers are kept.", btn_txts, false);
    msgbox_fix_sizes(mbox, btn_txts);
    lv_obj_add_event_cb(mbox, reset_answer_cb, LV_EVENT_VALUE_CHANGED, fragment);
    lv_obj_center(mbox);
}

static void row_clicked(lv_event_t *e) {
    basic_fragment *fragment = lv_event_get_user_data(e);
    app_settings_t *settings = fragment->app->settings;
    switch (row_index(fragment, lv_event_get_target(e))) {
        case ROW_BITRATE:
            change_bitrate(fragment, 1);
            break;
        case ROW_RESOLUTION:
            settings->max_height = settings->max_height == 1080 ? 720 : 1080;
            break;
        case ROW_FPS:
            settings->max_fps = settings->max_fps == 60 ? 30 : 60;
            break;
        case ROW_CODEC:
            settings->codec_mode = settings->codec_mode == 0 ? 1 : 0;
            break;
        case ROW_QUALITY:
            settings->quality = quality_choices[(quality_index(settings->quality) + 1) % QUALITY_CHOICE_COUNT].value;
            break;
        case ROW_RESET:
            ask_reset(fragment);
            return;
        case ROW_KEEP_PLAYING:
            change_keep_playing(fragment);
            break;
        case ROW_SMOOTH_VIDEO:
            settings->smooth_video = !settings->smooth_video;
            break;
        case ROW_SPEED_TEST:
            start_speed_test(fragment);
            return;
        default:
            return;
    }
    app_settings_save_streaming(fragment->app->settings);
    update_labels(fragment);
}

static void list_key(lv_event_t *e) {
    basic_fragment *fragment = lv_event_get_user_data(e);
    lv_obj_t *target = lv_event_get_target(e);
    int index = row_index(fragment, target);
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
            if (index < ROW_COUNT - 1 && group != NULL) {
                lv_group_focus_next(group);
            } else {
                // Last row: DOWN scrolls the pane so the note below it can be read in full.
                lv_obj_t *list = lv_event_get_current_target(e);
                lv_coord_t remaining = lv_obj_get_scroll_bottom(list);
                if (remaining > 0) {
                    lv_obj_scroll_by(list, 0, -remaining, LV_ANIM_ON);
                }
            }
            break;
        case LV_KEY_LEFT:
            // Values change only with OK; LEFT goes back to the category list so the other menus are reachable.
            lv_obj_focus_dir(target, LV_DIR_LEFT);
            break;
        case LV_KEY_RIGHT:
            break;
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
    lv_obj_set_style_pad_ver(list, LV_DPX(16), 0);
    lv_obj_set_style_pad_hor(list, LV_DPX(24), 0);
    lv_obj_set_style_pad_row(list, LV_DPX(12), 0);
    lv_obj_add_event_cb(list, list_key, LV_EVENT_KEY, fragment);
    lv_obj_add_event_cb(list, row_clicked, LV_EVENT_CLICKED, fragment);

    lv_obj_t *title = lv_label_create(list);
    lv_obj_set_style_text_font(title, fragment->app->ui->font.heading3, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(APP_COLOR_ACCENT), 0);
    lv_label_set_text_static(title, "Streaming");

    const app_settings_t *current = fragment->app->settings;
    char bitrate_label[96] = "Bitrate";
    if (current->selected_host_name[0] != '\0') {
        snprintf(bitrate_label, sizeof(bitrate_label), "Bitrate for %s", current->selected_host_name);
    }
    fragment->rows[ROW_BITRATE] = settings_kv_row_create(list, bitrate_label, "");
    fragment->rows[ROW_RESOLUTION] = settings_kv_row_create(list, "Resolution", "");
    fragment->rows[ROW_FPS] = settings_kv_row_create(list, "Frame rate", "");
    fragment->rows[ROW_CODEC] = settings_kv_row_create(list, "Video codec", "");
    fragment->rows[ROW_QUALITY] = settings_kv_row_create(list, "Picture quality", "");
    fragment->rows[ROW_KEEP_PLAYING] = settings_kv_row_create(list, "After packet loss", "");
    fragment->rows[ROW_SMOOTH_VIDEO] = settings_kv_row_create(list, "Smooth video (adds delay)", "");
    fragment->rows[ROW_SPEED_TEST] = settings_kv_row_create(list, "Connection speed test", "Run test");
    fragment->rows[ROW_RESET] = settings_kv_row_create(list, "Reset settings", "Reset");
    update_labels(fragment);

    lv_obj_t *status_box = lv_obj_create(list);
    lv_obj_remove_style_all(status_box);
    lv_obj_clear_flag(status_box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(status_box, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(status_box, lv_color_hex(APP_COLOR_BG_DEEP), 0);
    lv_obj_set_style_bg_opa(status_box, LV_OPA_50, 0);
    lv_obj_set_style_border_width(status_box, LV_DPX(1), 0);
    lv_obj_set_style_border_color(status_box, lv_color_white(), 0);
    lv_obj_set_style_border_opa(status_box, LV_OPA_10, 0);
    lv_obj_set_style_radius(status_box, LV_DPX(APP_RADIUS_TILE), 0);
    lv_obj_set_style_pad_all(status_box, LV_DPX(10), 0);

    fragment->status = lv_label_create(status_box);
    lv_obj_set_width(fragment->status, LV_PCT(100));
    lv_label_set_long_mode(fragment->status, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(fragment->status, fragment->app->ui->font.small, 0);
    lv_obj_set_style_text_color(fragment->status, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_label_set_text(fragment->status, "Changes apply the next time you start streaming. The bitrate is remembered "
                                        "for each computer. A lower bitrate, 720p or 30 fps is more stable on weak Wi-Fi; "
                                        "higher values look sharper but need a clean connection. H.264 only is for TVs "
                                        "or PCs that struggle with HEVC. If the picture breaks up or the stream ends, "
                                        "try a lower value.");
    return list;
}

static void obj_will_delete(lv_fragment_t *self, lv_obj_t *obj) {
    LV_UNUSED(obj);
    basic_fragment *fragment = (basic_fragment *) self;
    if (fragment->timer != NULL) {
        lv_timer_del(fragment->timer);
        fragment->timer = NULL;
    }
    // Leaving the screen stops a test that is running
    speedtest_cancel();
}

const lv_fragment_class_t settings_basic_fragment_class = {
        .constructor_cb = constructor,
        .create_obj_cb = create_obj,
        .obj_will_delete_cb = obj_will_delete,
        .instance_size = sizeof(basic_fragment),
};
