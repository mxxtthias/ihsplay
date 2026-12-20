#pragma once

#include "lvgl.h"

typedef struct conn_error_fragment_data {
    const char *message;
    /** Likely causes and what to try. May be NULL. */
    const char *hint;
} conn_error_fragment_data;

extern const lv_fragment_class_t conn_error_fragment_class;