#include "conn_error_fragment.h"
#include "ui/app_ui.h"
#include "lvgl/theme.h"
#include "connection_fragment.h"
#include "lvgl/ext/lv_dir_focus.h"

typedef struct conn_error_fragment_t {
    lv_fragment_t base;
    app_t *app;
    char *error_message;
    char *hint;
} conn_error_fragment_t;

static void conn_error_ctor(lv_fragment_t *self, void *arg);

static void conn_error_dtor(lv_fragment_t *self);

static lv_obj_t *conn_error_create_obj(lv_fragment_t *self, lv_obj_t *container);

static void conn_error_obj_created(lv_fragment_t *self, lv_obj_t *obj);

const lv_fragment_class_t conn_error_fragment_class = {
        .constructor_cb = conn_error_ctor,
        .destructor_cb = conn_error_dtor,
        .create_obj_cb = conn_error_create_obj,
        .obj_created_cb = conn_error_obj_created,
        .instance_size = sizeof(conn_error_fragment_t)
};

static void conn_error_ctor(lv_fragment_t *self, void *arg) {
    conn_error_fragment_t *fragment = (conn_error_fragment_t *) self;
    app_ui_fragment_args_t *args = arg;
    fragment->app = args->app;
    conn_error_fragment_data *data = args->data;
    fragment->error_message = strdup(data->message);
    fragment->hint = data->hint != NULL ? strdup(data->hint) : NULL;
}

static void conn_error_dtor(lv_fragment_t *self) {
    conn_error_fragment_t *fragment = (conn_error_fragment_t *) self;
    free(fragment->error_message);
    free(fragment->hint);
}

static void conn_error_retry_cb(lv_event_t *e) {
    lv_fragment_t *self = lv_event_get_user_data(e);
    lv_fragment_t *parent = lv_fragment_get_parent(self);
    if (parent != NULL) {
        connection_fragment_retry(parent);
    }
}

static void conn_error_cancel_cb(lv_event_t *e) {
    lv_fragment_t *self = lv_event_get_user_data(e);
    lv_fragment_t *parent = lv_fragment_get_parent(self);
    if (parent != NULL) {
        connection_fragment_cancel(parent);
    }
}

static void conn_error_key_cb(lv_event_t *e) {
    lv_obj_focus_dir_by_key(lv_event_get_current_target(e), lv_event_get_key(e));
}

static lv_obj_t *conn_error_create_obj(lv_fragment_t *self, lv_obj_t *container) {
    conn_error_fragment_t *fragment = (conn_error_fragment_t *) self;
    lv_obj_t *obj = lv_obj_create(container);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(obj, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(obj, LV_DPX(18), 0);

    /* What happened, in large type... */
    lv_obj_t *title = lv_label_create(obj);
    lv_obj_set_width(title, LV_PCT(80));
    lv_label_set_long_mode(title, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title, fragment->app->ui->font.heading2, 0);
    lv_obj_set_style_text_color(title, lv_color_white(), 0);
    lv_label_set_text(title, fragment->error_message);

    /* ...why it probably happened and what to try, in the regular size. */
    if (fragment->hint != NULL) {
        lv_obj_t *hint = lv_label_create(obj);
        lv_obj_set_width(hint, LV_PCT(70));
        lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(hint, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
        lv_label_set_text(hint, fragment->hint);
    }

    /* Try again and Cancel side by side; Cancel (or Back) goes back to where the connection was started. */
    lv_obj_t *row = lv_obj_create(obj);
    lv_obj_remove_style_all(row);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_layout(row, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, LV_DPX(16), 0);
    lv_obj_set_style_pad_top(row, LV_DPX(10), 0);

    lv_obj_t *retry = lv_btn_create(row);
    lv_obj_set_size(retry, LV_SIZE_CONTENT, LV_DPX(48));
    lv_obj_set_style_min_width(retry, LV_DPX(200), 0);
    lv_obj_set_style_pad_hor(retry, LV_DPX(28), 0);
    lv_obj_t *retry_label = lv_label_create(retry);
    lv_label_set_text_static(retry_label, "Try again");
    lv_obj_add_event_cb(retry, conn_error_retry_cb, LV_EVENT_CLICKED, self);

    lv_obj_t *cancel = lv_btn_create(row);
    lv_obj_set_size(cancel, LV_SIZE_CONTENT, LV_DPX(48));
    lv_obj_set_style_min_width(cancel, LV_DPX(200), 0);
    lv_obj_set_style_pad_hor(cancel, LV_DPX(28), 0);
    lv_obj_t *cancel_label = lv_label_create(cancel);
    lv_label_set_text_static(cancel_label, "Cancel");
    lv_obj_add_event_cb(cancel, conn_error_cancel_cb, LV_EVENT_CLICKED, self);

    // Left/Right move between the two buttons
    lv_obj_set_dir_focus_obj(retry, LV_DIR_RIGHT, cancel);
    lv_obj_set_dir_focus_obj(cancel, LV_DIR_LEFT, retry);
    lv_obj_add_event_cb(retry, conn_error_key_cb, LV_EVENT_KEY, NULL);
    lv_obj_add_event_cb(cancel, conn_error_key_cb, LV_EVENT_KEY, NULL);
    lv_group_focus_obj(retry);
    return obj;
}

static void conn_error_obj_created(lv_fragment_t *self, lv_obj_t *obj) {
    lv_fragment_t *parent = lv_fragment_get_parent(self);
    if (parent != NULL) {
        connection_fragment_set_title(parent, "Can't connect");
    }
}