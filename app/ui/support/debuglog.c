#include "debuglog.h"

#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "lvgl/theme.h"
#include "ui/app_ui.h"
#include "util/applog.h"

/*
 * The log, on screen: a live tail of the last lines the app logged (the same lines the log file gets), newest at the
 * bottom. Only the newest part of the log is shown and refreshed in place, so opening the page stays fast even on a
 * long run. The box can take focus, and with it the remote or gamepad scrolls it: the plain objects of a page can't, so
 * a page with nothing to focus can't be scrolled. Press RIGHT on the "Detailed log" button to get into it.
 * The file path is shown on top, and so is the marker file that turns the detailed (debug) log on.
 */

#define DEBUGLOG_TAIL_SIZE (6 * 1024)
#define DEBUGLOG_MAX_LINES 36
#define DEBUGLOG_REFRESH_MS 1000

typedef struct debuglog_fragment_t {
    lv_fragment_t base;
    app_t *app;
    lv_obj_t *box;
    lv_obj_t *text;
    lv_timer_t *timer;
    char *tail;
    char *shown;
    bool initialized;
} debuglog_fragment_t;

static void constructor(lv_fragment_t *self, void *args);

static lv_obj_t *create_obj(lv_fragment_t *self, lv_obj_t *parent);

static void obj_will_delete(lv_fragment_t *self, lv_obj_t *obj);

static void destructor(lv_fragment_t *self);

const lv_fragment_class_t debuglog_fragment_class = {
        .constructor_cb = constructor,
        .destructor_cb = destructor,
        .create_obj_cb = create_obj,
        .obj_will_delete_cb = obj_will_delete,
        .instance_size = sizeof(debuglog_fragment_t)
};

static void constructor(lv_fragment_t *self, void *args) {
    debuglog_fragment_t *fragment = (debuglog_fragment_t *) self;
    fragment->app = args;
}

static lv_obj_t *add_label(lv_obj_t *parent, const lv_font_t *font) {
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_size(label, LV_PCT(100), LV_SIZE_CONTENT);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    if (font != NULL) {
        lv_obj_set_style_text_font(label, font, 0);
    }
    return label;
}

/* Keep only the newest max_lines complete lines in the snapshot. */
static size_t keep_last_lines(char *text, size_t len, int max_lines) {
    if (len > 0 && text[len - 1] == '\n') {
        text[--len] = '\0';
    }
    int lines = 0;
    size_t start = 0;
    for (size_t i = len; i > 0; i--) {
        if (text[i - 1] == '\n') {
            lines++;
            if (lines > max_lines) {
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

static void refresh_log(debuglog_fragment_t *fragment) {
    if (fragment->tail == NULL || fragment->shown == NULL || fragment->text == NULL) {
        return;
    }
    size_t len = applog_snapshot(fragment->tail, DEBUGLOG_TAIL_SIZE);
    len = keep_last_lines(fragment->tail, len, DEBUGLOG_MAX_LINES);
    const char *text = len > 0 ? fragment->tail : "(nothing logged yet)";
    if (strcmp(fragment->shown, text) == 0) {
        return;
    }
    snprintf(fragment->shown, DEBUGLOG_TAIL_SIZE, "%s", text);
    bool stick_to_bottom = !fragment->initialized;
    if (fragment->box != NULL && !stick_to_bottom) {
        stick_to_bottom = lv_obj_get_scroll_bottom(fragment->box) <= LV_DPX(40);
    }
    lv_label_set_text(fragment->text, text);
    if (fragment->box != NULL && stick_to_bottom) {
        lv_obj_update_layout(fragment->box);
        lv_obj_scroll_by(fragment->box, 0, -lv_obj_get_scroll_bottom(fragment->box), LV_ANIM_OFF);
    }
    fragment->initialized = true;
}

static void refresh_timer_cb(lv_timer_t *timer) {
    refresh_log(timer->user_data);
}

static lv_obj_t *create_obj(lv_fragment_t *self, lv_obj_t *parent) {
    debuglog_fragment_t *fragment = (debuglog_fragment_t *) self;
    const lv_font_t *small = fragment->app != NULL && fragment->app->ui != NULL ? fragment->app->ui->font.small : NULL;

    lv_obj_t *content = lv_obj_create(parent);
    lv_obj_remove_style_all(content);
    lv_obj_set_size(content, LV_PCT(100), LV_PCT(100));
    lv_obj_set_layout(content, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(content, LV_DPX(10), 0);

    lv_obj_t *header = lv_obj_create(content);
    lv_obj_remove_style_all(header);
    lv_obj_set_size(header, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_layout(header, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(header, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(header, LV_DPX(10), 0);

    lv_obj_t *live_badge = lv_obj_create(header);
    lv_obj_remove_style_all(live_badge);
    lv_obj_clear_flag(live_badge, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(live_badge, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(live_badge, lv_color_hex(APP_COLOR_FOCUS), 0);
    lv_obj_set_style_bg_opa(live_badge, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(live_badge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(live_badge, LV_DPX(12), 0);
    lv_obj_set_style_pad_ver(live_badge, LV_DPX(4), 0);
    lv_obj_t *live_label = lv_label_create(live_badge);
    if (small != NULL) {
        lv_obj_set_style_text_font(live_label, small, 0);
    }
    lv_obj_set_style_text_color(live_label, lv_color_white(), 0);
    lv_label_set_text_fmt(live_label, "LIVE  ·  Last %d lines  ·  Debug: %s",
                          DEBUGLOG_MAX_LINES, applog_is_debug() ? "ON" : "OFF");

    lv_obj_t *hint = add_label(header, small);
    lv_obj_set_width(hint, LV_SIZE_CONTENT);
    lv_obj_set_style_text_color(hint, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_label_set_text_static(hint, "UP/DOWN scrolls  ·  BACK leaves");

    const char *log_path = applog_path();
    const char *marker = applog_debug_marker_path();
    lv_obj_t *meta = add_label(content, small);
    lv_obj_set_style_text_color(meta, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    if (log_path == NULL || marker == NULL) {
        lv_label_set_text_static(meta, "No log file could be opened. Showing live memory buffer only.");
    } else {
        lv_label_set_text_fmt(meta, "File: %s  |  Marker: %s", log_path, marker);
    }

    lv_obj_t *box = lv_obj_create(content);
    lv_obj_set_width(box, LV_PCT(100));
    lv_obj_set_flex_grow(box, 1);
    lv_obj_set_style_bg_color(box, lv_color_hex(APP_COLOR_BG_DEEP), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_70, 0);
    lv_obj_set_style_radius(box, LV_DPX(16), 0);
    lv_obj_set_style_border_width(box, LV_DPX(1), 0);
    lv_obj_set_style_border_color(box, lv_color_hex(APP_COLOR_BORDER), 0);
    lv_obj_set_style_border_opa(box, LV_OPA_40, 0);
    lv_obj_set_style_pad_all(box, LV_DPX(14), 0);
    lv_obj_add_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_WITH_ARROW);
    lv_obj_set_scroll_dir(box, LV_DIR_VER);
    lv_obj_t *text = add_label(box, small);
    lv_obj_set_style_text_color(text, lv_color_hex(APP_COLOR_TEXT), 0);
    fragment->box = box;
    fragment->text = text;
    fragment->tail = malloc(DEBUGLOG_TAIL_SIZE);
    fragment->shown = calloc(1, DEBUGLOG_TAIL_SIZE);
    fragment->initialized = false;
    refresh_log(fragment);

    // Only a focused object gets the arrow keys, and plain objects don't join the group by themselves
    lv_group_t *group = lv_group_get_default();
    if (group != NULL) {
        lv_group_add_obj(group, box);
    }
    fragment->timer = lv_timer_create(refresh_timer_cb, DEBUGLOG_REFRESH_MS, fragment);
    return content;
}

static void obj_will_delete(lv_fragment_t *self, lv_obj_t *obj) {
    LV_UNUSED(obj);
    debuglog_fragment_t *fragment = (debuglog_fragment_t *) self;
    if (fragment->timer != NULL) {
        lv_timer_del(fragment->timer);
        fragment->timer = NULL;
    }
    free(fragment->tail);
    fragment->tail = NULL;
    free(fragment->shown);
    fragment->shown = NULL;
    fragment->box = NULL;
    fragment->text = NULL;
}

static void destructor(lv_fragment_t *self) {
    debuglog_fragment_t *fragment = (debuglog_fragment_t *) self;
    if (fragment->timer != NULL) {
        lv_timer_del(fragment->timer);
        fragment->timer = NULL;
    }
    free(fragment->tail);
    fragment->tail = NULL;
    free(fragment->shown);
    fragment->shown = NULL;
}
