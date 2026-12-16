#include "widgets.h"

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
    lv_obj_add_flag(btn, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, "");
    return btn;
}
