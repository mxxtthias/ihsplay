#include "connection_progress.h"
#include "session.h"
#include "app.h"
#include "ui/app_ui.h"
#include "lvgl/theme.h"

typedef struct connection_progress_fragment {
    lv_fragment_t base;
    app_t *app;
} connection_progress_fragment;

void constructor(lv_fragment_t *self, void *args) {
    connection_progress_fragment *fragment = (connection_progress_fragment *) self;
    fragment->app = args;
}

lv_obj_t *create_obj_cb(lv_fragment_t *self, lv_obj_t *container) {
    connection_progress_fragment *fragment = (connection_progress_fragment *) self;
    lv_fragment_t *session_fragment = lv_fragment_get_parent(self);
    lv_obj_t *content = lv_obj_create(container);
    lv_obj_remove_style_all(content);
    lv_obj_clear_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_style(content, session_fragment_get_overlay_style(session_fragment), 0);
    lv_obj_set_layout(content, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(content, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(content, LV_DPX(20), 0);

    /* Centered text block taking all the space left of the spinner. */
    lv_obj_t *text_col = lv_obj_create(content);
    lv_obj_remove_style_all(text_col);
    lv_obj_clear_flag(text_col, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_width(text_col, 0);
    lv_obj_set_height(text_col, LV_PCT(100));
    lv_obj_set_flex_grow(text_col, 1);
    lv_obj_set_layout(text_col, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(text_col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(text_col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(text_col, LV_DPX(4), 0);

    lv_obj_t *title = lv_label_create(text_col);
    lv_obj_set_width(title, LV_PCT(100));
    lv_obj_set_style_text_font(title, fragment->app->ui->font.heading3, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(APP_COLOR_ACCENT), 0);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(title, "Connecting");

    lv_obj_t *subtitle = lv_label_create(text_col);
    lv_obj_set_width(subtitle, LV_PCT(100));
    lv_label_set_long_mode(subtitle, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(subtitle, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_obj_set_style_text_align(subtitle, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_fmt(subtitle, "Setting up streaming for %s...", session_fragment_get_host_name(session_fragment));

    lv_obj_t *spinner = lv_spinner_create(content, 1000, 60);
    lv_obj_set_style_arc_width(spinner, LV_DPX(10), 0);
    lv_obj_set_style_arc_width(spinner, LV_DPX(10), LV_PART_INDICATOR);
    lv_obj_set_size(spinner, LV_DPX(50), LV_DPX(50));

    return content;
}

const lv_fragment_class_t connection_progress_class = {
        .constructor_cb = constructor,
        .create_obj_cb = create_obj_cb,
        .instance_size = sizeof(connection_progress_fragment),
};
