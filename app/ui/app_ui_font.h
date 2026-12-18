#pragma once

#include <stdint.h>
#include "lvgl.h"

typedef struct app_t app_t;
typedef struct app_ui_t app_ui_t;

typedef struct app_ui_font_sizes_t {
    uint16_t heading1;
    uint16_t heading2;
    uint16_t heading3;
    uint16_t small;
    uint16_t body;
} app_ui_font_sizes_t;

typedef struct app_ui_fontset_t {
    struct {
        uint16_t heading1;
        uint16_t heading2;
        uint16_t heading3;
        uint16_t body;
        uint16_t small;
        uint16_t huge;
    } sizes;
    lv_font_t *heading1;
    lv_font_t *heading2;
    lv_font_t *heading3;
    lv_font_t *body;
    lv_font_t *small;
    lv_font_t *huge;
} app_ui_fontset_t;

void app_ui_fontset_set_default_size(const app_ui_t *ui, app_ui_fontset_t *set);

void app_ui_fontset_init_mem(app_ui_fontset_t *set, const char *name, const void *mem, size_t size);

void app_ui_fontset_init_file(app_ui_fontset_t *set, const char *path);

/** Regular face for body/small text, optional bold face for headings (NULL reuses the regular face). */
void app_ui_fontset_init_files(app_ui_fontset_t *set, const char *regular_path, const char *bold_path);

void app_ui_fontset_init_fc(app_ui_fontset_t *set, const char *name);

void app_ui_fontset_apply_fallback(app_ui_fontset_t *set, const app_ui_fontset_t*fallback);

void app_ui_fontset_deinit(app_ui_fontset_t *set);