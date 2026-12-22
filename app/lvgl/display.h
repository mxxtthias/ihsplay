#pragma once

#include <lvgl.h>
#include <SDL.h>

/** ui_scale_percent: 100 normal; larger values make everything on screen bigger (it sets the display DPI). */
lv_disp_t *app_lv_disp_init(SDL_Window *window, int ui_scale_percent);

void app_lv_disp_deinit(lv_disp_t *disp);
