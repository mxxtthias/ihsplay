#pragma once

#include "lvgl.h"
#include <SDL.h>
#include <stdbool.h>

typedef struct app_t app_t;
typedef struct mouse_mode_t mouse_mode_t;

/**
 * Lets a controller move the host's mouse while stream_manager_is_mouse_mode() is true, and draws the pointer.
 */
mouse_mode_t *mouse_mode_create(app_t *app, lv_obj_t *parent);

void mouse_mode_destroy(mouse_mode_t *mouse);

void mouse_mode_handle_controller(mouse_mode_t *mouse, const SDL_Event *event);
