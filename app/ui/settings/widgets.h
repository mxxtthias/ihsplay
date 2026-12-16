#pragma once

#include <lvgl.h>

lv_obj_t *settings_select_create(lv_obj_t *parent, const char *name);

/** A full-width button with one label (child 0), for a setting whose value is cycled through. */
lv_obj_t *settings_row_create(lv_obj_t *parent);
