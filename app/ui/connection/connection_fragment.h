#pragma once

#include "lvgl.h"

extern const lv_fragment_class_t connection_fragment_class;

void connection_fragment_set_title(lv_fragment_t *self, const char *title);

/** Starts the same connection again (a new connection page replaces this one). Safe to call from a button here. */
void connection_fragment_retry(lv_fragment_t *self);

/** Leaves the connection page and goes back to where it was opened from. */
void connection_fragment_cancel(lv_fragment_t *self);
