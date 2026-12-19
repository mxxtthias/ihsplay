#include "pin_fragment.h"
#include "ui/app_ui.h"
#include "connection_fragment.h"
#include "lvgl/theme.h"

typedef struct pin_fragment_t {
    lv_fragment_t base;
    app_t *app;
    char pin[8];
} pin_fragment_t;

static void pin_ctor(lv_fragment_t *self, void *arg);

static lv_obj_t *pin_create_obj(lv_fragment_t *self, lv_obj_t *container);

static void pin_obj_created(lv_fragment_t *self, lv_obj_t *obj);

const lv_fragment_class_t pin_fragment_class = {
        .constructor_cb = pin_ctor,
        .create_obj_cb = pin_create_obj,
        .obj_created_cb = pin_obj_created,
        .instance_size = sizeof(pin_fragment_t)
};

static void pin_ctor(lv_fragment_t *self, void *arg) {
    pin_fragment_t *fragment = (pin_fragment_t *) self;
    app_ui_fragment_args_t *args = arg;
    fragment->app = args->app;
    strncpy(fragment->pin, args->data, sizeof(fragment->pin) - 1);
}

static lv_obj_t *pin_create_obj(lv_fragment_t *self, lv_obj_t *container) {
    pin_fragment_t *fragment = (pin_fragment_t *) self;
    lv_obj_t *obj = lv_obj_create(container);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(obj, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_pad_all(obj, LV_DPX(16), 0);
    lv_obj_set_style_pad_gap(obj, LV_DPX(14), 0);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *pin_label = lv_label_create(obj);
    lv_obj_set_style_text_font(pin_label, fragment->app->ui->font.huge, 0);
    lv_obj_set_style_text_color(pin_label, lv_color_hex(APP_COLOR_ACCENT), 0);
    lv_obj_set_style_text_letter_space(pin_label, LV_DPX(8), 0);
    lv_obj_set_style_text_align(pin_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(pin_label, fragment->pin);

    lv_obj_t *hint1 = lv_label_create(obj);
    lv_obj_set_width(hint1, LV_PCT(80));
    lv_label_set_long_mode(hint1, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(hint1, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(hint1, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_label_set_text(hint1, "Input PIN above on the computer to pair with this device");
    return obj;
}

static void pin_obj_created(lv_fragment_t *self, lv_obj_t *obj) {
    lv_fragment_t *parent = lv_fragment_get_parent(self);
    connection_fragment_set_title(parent, "Pairing");
}