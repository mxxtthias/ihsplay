#pragma once

#include <lvgl.h>

typedef struct app_ui_t app_ui_t;

/* Steam Link palette derived from the app icon and splash gradient
 * (#1d70a0 -> #192a4c), darkened so the UI keeps its dark look. */
#define APP_COLOR_BG_DEEP      0x101b33
#define APP_COLOR_BG_MAIN      0x192a4c
#define APP_COLOR_BG_PANEL     0x1e4a75
#define APP_COLOR_ACCENT       0x6cc5f0
#define APP_COLOR_FOCUS        0x1d70a0
#define APP_COLOR_BORDER       0x3a7fb2
#define APP_COLOR_TEXT         0xe3edf8
#define APP_COLOR_TEXT_MUTED   0x94adc9
#define APP_COLOR_PLAY         0x5c7e10
#define APP_COLOR_PLAY_HOVER   0x75b022
#define APP_COLOR_PLAY_PRESSED 0x4c6b22
#define APP_COLOR_PLAY_OUTLINE 0xbeee11
#define APP_COLOR_PLAY_TEXT    0xd2e885

void app_theme_init(lv_theme_t *theme, app_ui_t *ui);

void app_theme_deinit(lv_theme_t *theme);

lv_coord_t app_win_header_size(lv_theme_t *theme);

lv_obj_t *app_lv_win_create(lv_obj_t *parent);
