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

/* Where a glyph's drawn shape starts and ends, measured down from the top of its line box. The box of a big font has
 * lots of empty room above the digits and below the baseline, so centering boxes leaves what you SEE off-center. */
static lv_coord_t glyph_ink_top(const lv_font_t *font, uint32_t letter) {
    lv_font_glyph_dsc_t g;
    if (font == NULL || !lv_font_get_glyph_dsc(font, &g, letter, 0)) {
        return 0;
    }
    return (lv_coord_t) (lv_font_get_line_height(font) - font->base_line - g.ofs_y - g.box_h);
}

static lv_coord_t glyph_ink_bottom(const lv_font_t *font, uint32_t letter) {
    lv_font_glyph_dsc_t g;
    if (font == NULL || !lv_font_get_glyph_dsc(font, &g, letter, 0)) {
        return lv_font_get_line_height(font);
    }
    return (lv_coord_t) (lv_font_get_line_height(font) - font->base_line - g.ofs_y);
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

    /* Center what is DRAWN (top of the digits to the bottom of the hint) on the real screen, not the boxes around it and
     * not just the area under the title bar: measure where the ink lands and shift the whole block by the difference. */
    lv_obj_update_layout(container);
    lv_obj_t *first_digit = lv_obj_get_child(digits, 0);
    lv_area_t digit_area, hint_area, content_area;
    lv_obj_get_coords(first_digit != NULL ? first_digit : digits, &digit_area);
    lv_obj_get_coords(hint, &hint_area);
    lv_obj_get_content_coords(container, &content_area);
    lv_coord_t ink_top = digit_area.y1 + glyph_ink_top(fonts->huge, '0');
    lv_coord_t ink_bottom = hint_area.y1 + glyph_ink_bottom(fonts->body, 'p');
    lv_disp_t *disp = lv_disp_get_default();
    lv_coord_t dx = (lv_coord_t) (lv_disp_get_hor_res(disp) / 2 - (content_area.x1 + content_area.x2) / 2);
    lv_coord_t dy = (lv_coord_t) (lv_disp_get_ver_res(disp) / 2 - (ink_top + ink_bottom) / 2);
    lv_obj_set_style_translate_x(column, dx, 0);
    lv_obj_set_style_translate_y(column, dy, 0);
    return obj;
}

static void pin_obj_created(lv_fragment_t *self, lv_obj_t *obj) {
    lv_fragment_t *parent = lv_fragment_get_parent(self);
    if (parent != NULL) {
        connection_fragment_set_title(parent, "Pairing");
    }
}
