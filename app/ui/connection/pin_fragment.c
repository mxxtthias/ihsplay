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

    /* Holder fills the content area; a single column inside it is centered on both axes. */
    lv_obj_t *obj = lv_obj_create(container);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(obj, LV_PCT(100), LV_PCT(100));
    lv_obj_set_layout(obj, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *column = lv_obj_create(obj);
    lv_obj_remove_style_all(column);
    lv_obj_clear_flag(column, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(column, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_layout(column, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(column, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(column, LV_DPX(28), 0);
    /* The title bar eats the top of the screen: lift the block by half of it to look centered on the whole TV. */
    lv_obj_set_style_translate_y(column, -LV_DPX(26), 0);

    /* One label per digit in a row with a fixed gap. Using letter spacing instead leaves a trailing gap after the
     * last digit and the whole PIN drifts off-center. */
    lv_obj_t *digits = lv_obj_create(column);
    lv_obj_remove_style_all(digits);
    lv_obj_clear_flag(digits, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(digits, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_layout(digits, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(digits, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(digits, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(digits, LV_DPX(22), 0);
    for (size_t i = 0; fragment->pin[i] != '\0' && i < sizeof(fragment->pin); i++) {
        char text[2] = {fragment->pin[i], '\0'};
        lv_obj_t *digit = lv_label_create(digits);
        lv_obj_set_style_text_font(digit, fragment->app->ui->font.huge, 0);
        lv_obj_set_style_text_color(digit, lv_color_white(), 0);
        lv_label_set_text(digit, text);
    }

    lv_obj_t *hint = lv_label_create(column);
    lv_obj_set_style_text_font(hint, fragment->app->ui->font.body, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(hint, "Input PIN above on the computer to pair with this device");
    return obj;
}

static void pin_obj_created(lv_fragment_t *self, lv_obj_t *obj) {
    lv_fragment_t *parent = lv_fragment_get_parent(self);
    connection_fragment_set_title(parent, "Pairing");
}
