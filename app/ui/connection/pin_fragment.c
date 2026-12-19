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

/* Distance (px) from the middle of a glyph's drawn shape to the middle of its line box (positive = shape is lower). */
static lv_coord_t pin_ink_offset_y(const lv_font_t *font, uint32_t letter) {
    lv_font_glyph_dsc_t g;
    if (font == NULL || !lv_font_get_glyph_dsc(font, &g, letter, 0)) {
        return 0;
    }
    return (lv_coord_t) ((lv_font_get_line_height(font) - 2 * font->base_line - 2 * g.ofs_y - g.box_h) / 2);
}

static lv_obj_t *pin_create_obj(lv_fragment_t *self, lv_obj_t *container) {
    pin_fragment_t *fragment = (pin_fragment_t *) self;
    const app_ui_fontset_t *fonts = &fragment->app->ui->font;

    /* Holder fills the content area (the part below the title bar). */
    lv_obj_t *obj = lv_obj_create(container);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(obj, LV_PCT(100), LV_PCT(100));
    lv_obj_set_layout(obj, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    /* Block with the PIN digits and the hint, centered inside the holder. Both are ordinary Motiva Sans labels. */
    lv_obj_t *column = lv_obj_create(obj);
    lv_obj_remove_style_all(column);
    lv_obj_clear_flag(column, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(column, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_layout(column, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(column, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(column, LV_DPX(24), 0);

    /* One label per digit with a fixed gap (letter spacing would leave a trailing gap after the last digit). */
    lv_obj_t *digits = lv_obj_create(column);
    lv_obj_remove_style_all(digits);
    lv_obj_clear_flag(digits, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(digits, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_layout(digits, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(digits, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(digits, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(digits, LV_DPX(22), 0);
    for (size_t i = 0; i < sizeof(fragment->pin) && fragment->pin[i] != '\0'; i++) {
        char text[2] = {fragment->pin[i], '\0'};
        lv_obj_t *digit = lv_label_create(digits);
        lv_obj_set_style_text_font(digit, fonts->huge, 0);
        lv_obj_set_style_text_color(digit, lv_color_white(), 0);
        lv_label_set_text(digit, text);
    }

    lv_obj_t *hint = lv_label_create(column);
    lv_obj_set_style_text_font(hint, fonts->body, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(hint, "Input PIN above on the computer to pair with this device");

    /* Fonts put their glyphs a little high or low inside the line box: shift each label so what you SEE is
     * centered, not the invisible box around it. */
    lv_obj_set_style_translate_y(digits, -pin_ink_offset_y(fonts->huge, '0'), 0);
    lv_obj_set_style_translate_y(hint, -(pin_ink_offset_y(fonts->body, 'H') + pin_ink_offset_y(fonts->body, 'x')) / 2, 0);

    /* Center the block on the REAL screen, not just on the area under the title bar: measure both and shift. */
    lv_obj_update_layout(container);
    lv_area_t area;
    lv_obj_get_content_coords(container, &area);
    lv_disp_t *disp = lv_disp_get_default();
    lv_coord_t dx = (lv_coord_t) (lv_disp_get_hor_res(disp) / 2 - (area.x1 + area.x2) / 2);
    lv_coord_t dy = (lv_coord_t) (lv_disp_get_ver_res(disp) / 2 - (area.y1 + area.y2) / 2);
    lv_obj_set_style_translate_x(column, dx, 0);
    lv_obj_set_style_translate_y(column, dy, 0);
    return obj;
}

static void pin_obj_created(lv_fragment_t *self, lv_obj_t *obj) {
    lv_fragment_t *parent = lv_fragment_get_parent(self);
    connection_fragment_set_title(parent, "Pairing");
}
