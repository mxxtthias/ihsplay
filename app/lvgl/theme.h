#pragma once

#include <lvgl.h>

typedef struct app_ui_t app_ui_t;

/* SteamOS × Liquid Glass palette: deep obsidian-blue backdrop so frosted
 * translucent glass surfaces, specular white rims and Steam cyan/green focus
 * halos pop clearly on a living-room TV. */
#define APP_COLOR_BG_DEEP      0x080d18
#define APP_COLOR_BG_MAIN      0x0f1b2f
#define APP_COLOR_BG_PANEL     0x172b47
#define APP_COLOR_GLASS_BG     0x122238
#define APP_COLOR_GLASS_LIGHT  0x2b4e78
#define APP_COLOR_GLASS_DEEP   0x0d1a2e
#define APP_COLOR_ACCENT       0x66c0f4
#define APP_COLOR_FOCUS        0x1a9fff
#define APP_COLOR_FOCUS_DEEP   0x0b5a98
#define APP_COLOR_BORDER       0x66c0f4
#define APP_COLOR_TEXT         0xeaf2fb
#define APP_COLOR_TEXT_MUTED   0x92abc7
#define APP_COLOR_PLAY         0x4c6b22
#define APP_COLOR_PLAY_DEEP    0x2c4314
#define APP_COLOR_PLAY_HOVER   0x7fbd25
#define APP_COLOR_PLAY_PRESSED 0x3b5419
#define APP_COLOR_PLAY_OUTLINE 0xbeee11
#define APP_COLOR_PLAY_TEXT    0xd9f095
#define APP_COLOR_DANGER       0x9e2f3c
#define APP_COLOR_DANGER_FOCUS 0xd93f52

/* Windows 11 style rounding: buttons stay crisp rounded rectangles, cards a little softer. */
#define APP_RADIUS_BTN         8
#define APP_RADIUS_TILE        12
#define APP_RADIUS_CARD        16

void app_theme_init(lv_theme_t *theme, app_ui_t *ui);

void app_theme_deinit(lv_theme_t *theme);

lv_coord_t app_win_header_size(lv_theme_t *theme);

lv_obj_t *app_lv_win_create(lv_obj_t *parent);
