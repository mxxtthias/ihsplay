#pragma once

#include <lvgl.h>

typedef struct app_ui_t app_ui_t;

/* Steam Big Picture x Liquid Glass palette: flat, dark navy surfaces like the Steam client
 * (solid grey buttons, solid blue focus, green Play) with only a faint translucent glass touch
 * and a soft blue glow behind them. */
#define APP_COLOR_BG_DEEP      0x0a0f17
#define APP_COLOR_BG_MAIN      0x101823
#define APP_COLOR_BG_PANEL     0x151e2b
#define APP_COLOR_SURFACE      0x0e141b
#define APP_COLOR_BUTTON       0x2f3540
#define APP_COLOR_GLASS_BG     0x0e141b
#define APP_COLOR_GLASS_LIGHT  0x2f3540
#define APP_COLOR_GLASS_DEEP   0x1c232d
#define APP_COLOR_ACCENT       0x66c0f4
#define APP_COLOR_FOCUS        0x1a9fff
#define APP_COLOR_FOCUS_DEEP   0x1488e0
#define APP_COLOR_BORDER       0x66c0f4
#define APP_COLOR_TEXT         0xeef3f8
#define APP_COLOR_TEXT_MUTED   0x8f9fb2
#define APP_COLOR_PLAY         0x5ba32b
#define APP_COLOR_PLAY_DEEP    0x4a8a22
#define APP_COLOR_PLAY_HOVER   0x70bd35
#define APP_COLOR_PLAY_PRESSED 0x468a20
#define APP_COLOR_PLAY_OUTLINE 0xbeee11
#define APP_COLOR_PLAY_TEXT    0xdff3b8
#define APP_COLOR_DANGER       0x8f2a36
#define APP_COLOR_DANGER_FOCUS 0xd93f52

/* Subtle rounding, like the Steam client: corners are there but barely noticeable. */
#define APP_RADIUS_BTN         3
#define APP_RADIUS_TILE        4
#define APP_RADIUS_CARD        6

void app_theme_init(lv_theme_t *theme, app_ui_t *ui);

void app_theme_deinit(lv_theme_t *theme);

lv_coord_t app_win_header_size(lv_theme_t *theme);

lv_obj_t *app_lv_win_create(lv_obj_t *parent);
