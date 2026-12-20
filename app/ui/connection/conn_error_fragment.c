#include "conn_error_fragment.h"
#include "ui/app_ui.h"
#include "lvgl/theme.h"
#include "connection_fragment.h"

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

static lv_obj_t *conn_error_create_obj(lv_fragment_t *self, lv_obj_t *container) {
    conn_error_fragment_t *fragment = (conn_error_fragment_t *) self;
    lv_obj_t *obj = lv_obj_create(container);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(obj, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(obj, LV_DPX(14), 0);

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

    /* Extra space above the button */
    lv_obj_t *spacer = lv_obj_create(obj);
    lv_obj_remove_style_all(spacer);
    lv_obj_clear_flag(spacer, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(spacer, 1, LV_DPX(6));

    lv_obj_t *retry = lv_btn_create(obj);
    lv_obj_set_size(retry, LV_SIZE_CONTENT, LV_DPX(48));
    lv_obj_set_style_min_width(retry, LV_DPX(200), 0);
    lv_obj_set_style_pad_hor(retry, LV_DPX(28), 0);
    lv_obj_t *retry_label = lv_label_create(retry);
    lv_label_set_text_static(retry_label, "Try again");
    lv_obj_add_event_cb(retry, conn_error_retry_cb, LV_EVENT_CLICKED, self);
    lv_group_focus_obj(retry);
    return obj;
}

static void conn_error_obj_created(lv_fragment_t *self, lv_obj_t *obj) {
    lv_fragment_t *parent = lv_fragment_get_parent(self);
    if (parent != NULL) {
        connection_fragment_set_title(parent, "Can't connect");
    }
}