#include "widgets.h"
#include "lvgl/theme.h"

lv_obj_t *settings_select_create(lv_obj_t *parent, const char *name) {
    lv_obj_t *item = lv_label_create(parent);
    lv_label_set_text(item, name);
    lv_obj_set_width(item, LV_PCT(100));

    lv_obj_t *dropdown = lv_dropdown_create(item);
    lv_obj_set_width(dropdown, LV_PCT(50));
    lv_obj_align(dropdown, LV_ALIGN_RIGHT_MID, 0, 0);

    return item;
}

lv_obj_t *settings_row_create(lv_obj_t *parent) {
    lv_obj_t *btn = lv_btn_create(parent);
    lv_obj_set_width(btn, LV_PCT(100));
    lv_obj_set_style_radius(btn, LV_DPX(APP_RADIUS_BTN), 0);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, "");
    return btn;
}

static lv_obj_t *create_value_pill(lv_obj_t *parent, const char *value) {
    lv_obj_t *pill = lv_obj_create(parent);
    lv_obj_remove_style_all(pill);
    lv_obj_clear_flag(pill, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(pill, lv_color_hex(APP_COLOR_BG_DEEP), 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_60, 0);
    lv_obj_set_style_radius(pill, LV_DPX(APP_RADIUS_BTN), 0);
    lv_obj_set_style_pad_hor(pill, LV_DPX(14), 0);
    lv_obj_set_style_pad_ver(pill, LV_DPX(5), 0);
    lv_obj_set_style_border_width(pill, LV_DPX(1), 0);
    lv_obj_set_style_border_color(pill, lv_color_white(), 0);
    lv_obj_set_style_border_opa(pill, LV_OPA_20, 0);

    lv_obj_t *val = lv_label_create(pill);
    lv_obj_clear_flag(val, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_color(val, lv_color_hex(APP_COLOR_ACCENT), 0);
    lv_label_set_text(val, value != NULL ? value : "");
    return pill;
}

lv_obj_t *settings_kv_row_create(lv_obj_t *parent, const char *title, const char *value) {
    lv_obj_t *btn = lv_btn_create(parent);
    lv_obj_set_width(btn, LV_PCT(100));
    lv_obj_set_style_radius(btn, LV_DPX(APP_RADIUS_TILE), 0);
    lv_obj_set_style_pad_hor(btn, LV_DPX(18), 0);
    lv_obj_set_style_pad_ver(btn, LV_DPX(12), 0);
    lv_obj_set_layout(btn, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_EVENT_BUBBLE);

    lv_obj_t *label = lv_label_create(btn);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(label, title != NULL ? title : "");

    create_value_pill(btn, value);
    return btn;
}

void settings_kv_row_set_value(lv_obj_t *row, const char *value) {
    if (row == NULL) {
        return;
    }
    lv_obj_t *pill = lv_obj_get_child(row, 1);
    if (pill == NULL) {
        return;
    }
    lv_obj_t *val = lv_obj_get_child(pill, 0);
    if (val != NULL) {
        lv_label_set_text(val, value != NULL ? value : "");
    }
}

lv_obj_t *settings_info_row_create(lv_obj_t *parent, const char *title, const char *value) {
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(row, lv_color_hex(APP_COLOR_GLASS_LIGHT), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_30, 0);
    lv_obj_set_style_radius(row, LV_DPX(APP_RADIUS_TILE), 0);
    lv_obj_set_style_border_width(row, LV_DPX(1), 0);
    lv_obj_set_style_border_color(row, lv_color_white(), 0);
    lv_obj_set_style_border_opa(row, LV_OPA_10, 0);
    lv_obj_set_style_pad_hor(row, LV_DPX(18), 0);
    lv_obj_set_style_pad_ver(row, LV_DPX(12), 0);
    lv_obj_set_layout(row, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(row, LV_DPX(16), 0);

    lv_obj_t *label = lv_label_create(row);
    lv_obj_set_style_text_color(label, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_label_set_text(label, title != NULL ? title : "");

    lv_obj_t *val = lv_label_create(row);
    lv_obj_set_style_text_color(val, lv_color_hex(APP_COLOR_TEXT), 0);
    lv_obj_set_style_text_align(val, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(val, LV_LABEL_LONG_DOT);
    lv_obj_set_flex_grow(val, 1);
    lv_label_set_text(val, value != NULL ? value : "");
    return row;
}
