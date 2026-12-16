#include "debuglog.h"

#include <stdlib.h>

#include "app.h"
#include "ui/app_ui.h"
#include "util/applog.h"

/*
 * The log, on screen: the last lines the app logged (the same lines the log file gets), newest at the bottom. The box
 * can take focus, and with it the remote or gamepad scrolls it: the plain objects of a page can't, so a page with
 * nothing to focus can't be scrolled. Press RIGHT on the "Detailed log" button to get into it.
 * The file path is shown on top, and so is the marker file that turns the detailed (debug) log on.
 */

#define DEBUGLOG_BUFFER_SIZE (40 * 1024)

typedef struct debuglog_fragment_t {
    lv_fragment_t base;
    app_t *app;
} debuglog_fragment_t;

static void constructor(lv_fragment_t *self, void *args);

static lv_obj_t *create_obj(lv_fragment_t *self, lv_obj_t *parent);

const lv_fragment_class_t debuglog_fragment_class = {
        .constructor_cb = constructor,
        .create_obj_cb = create_obj,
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

static lv_obj_t *create_obj(lv_fragment_t *self, lv_obj_t *parent) {
    debuglog_fragment_t *fragment = (debuglog_fragment_t *) self;
    const lv_font_t *small = fragment->app != NULL && fragment->app->ui != NULL ? fragment->app->ui->font.small : NULL;

    lv_obj_t *content = lv_obj_create(parent);
    lv_obj_set_size(content, LV_PCT(100), LV_PCT(100));
    lv_obj_set_layout(content, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(content, LV_DPX(8), 0);

    const char *log_path = applog_path();
    const char *marker = applog_debug_marker_path();
    if (log_path == NULL || marker == NULL) {
        lv_label_set_text(add_label(content, small), "No log file could be opened. The lines below are kept in memory.");
    } else {
        lv_label_set_text_fmt(add_label(content, small), "Log file: %s\nDetailed log: %s (%s). Create that file, empty, "
                                                          "and restart the app to turn it on.",
                              log_path, marker, applog_is_debug() ? "ON" : "OFF");
    }
    lv_label_set_text(add_label(content, small), "UP/DOWN scrolls, BACK leaves. Newest lines are at the bottom.");

    lv_obj_t *box = lv_obj_create(content);
    lv_obj_set_width(box, LV_PCT(100));
    lv_obj_set_flex_grow(box, 1);
    lv_obj_add_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_WITH_ARROW);
    lv_obj_set_scroll_dir(box, LV_DIR_VER);
    lv_obj_t *text = add_label(box, small);

    char *buffer = malloc(DEBUGLOG_BUFFER_SIZE);
    if (buffer != NULL) {
        applog_snapshot(buffer, DEBUGLOG_BUFFER_SIZE);
        lv_label_set_text(text, buffer[0] != '\0' ? buffer : "(nothing logged yet)");
        free(buffer);
    }
    // Only a focused object gets the arrow keys, and plain objects don't join the group by themselves
    lv_group_t *group = lv_group_get_default();
    if (group != NULL) {
        lv_group_add_obj(group, box);
    }
    // Start at the newest line
    lv_obj_update_layout(box);
    lv_obj_scroll_by(box, 0, -lv_obj_get_scroll_bottom(box), LV_ANIM_OFF);
    return content;
}
