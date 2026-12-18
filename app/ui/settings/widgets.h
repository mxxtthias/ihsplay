#pragma once

#include <lvgl.h>

lv_obj_t *settings_select_create(lv_obj_t *parent, const char *name);

/** A full-width button with one label (child 0), for a setting whose value is cycled through. */
lv_obj_t *settings_row_create(lv_obj_t *parent);

/** A full-width rounded button row with a title on the left and a rounded value pill on the right. */
lv_obj_t *settings_kv_row_create(lv_obj_t *parent, const char *title, const char *value);

/** Update the right-hand value pill text of a row created with settings_kv_row_create(). */
void settings_kv_row_set_value(lv_obj_t *row, const char *value);

/** A full-width non-interactive rounded card displaying a label/value pair. */
lv_obj_t *settings_info_row_create(lv_obj_t *parent, const char *title, const char *value);
