#include "app.h"
#include "config.h"
#include "ui/app_ui.h"

#include "stream_input.h"
#include "stream_manager_internal.h"
#include "backend/input_manager.h"

/* Numeric SDL-webOS / Android Back scancodes so detection works regardless of SDL header macro version. */
enum {
    STREAM_WEBOS_SCANCODE_BACK = 482,
    STREAM_WEBOS_SCANCODE_EXIT = 505,
};

static bool is_overlay_back_key(const SDL_KeyboardEvent *event) {
    int sc = (int) event->keysym.scancode;
    if (sc == STREAM_WEBOS_SCANCODE_BACK || sc == STREAM_WEBOS_SCANCODE_EXIT || sc == SDL_SCANCODE_AC_BACK) {
        return true;
    }
    if (event->keysym.sym == SDLK_ESCAPE || event->keysym.sym == SDLK_AC_BACK) {
        return true;
    }
#if IHSPLAY_TARGET_WEBOS
    if (sc == SDL_SCANCODE_WEBOS_EXIT || sc == SDL_SCANCODE_WEBOS_BACK) {
        return true;
    }
#endif
    return false;
}

bool stream_input_handle_key_event(stream_manager_t *manager, const SDL_KeyboardEvent *event) {
    if (is_overlay_back_key(event)) {
        // Open on release (short press) OR on key repeat (long press), so holding Back on a TV remote always opens
        // the stream info + disconnect bar even if the OS eats or delays the release event.
        if (event->state == SDL_RELEASED || (event->state == SDL_PRESSED && event->repeat != 0)) {
            stream_manager_set_overlay_opened(manager, true);
        }
        return true;
    }
    if (!manager->app->settings->enable_input) {
        return true;
    }
    if (event->state == SDL_PRESSED) {
        IHS_SessionSendKeyDown(manager->session, event->keysym.scancode);
    } else {
        IHS_SessionSendKeyUp(manager->session, event->keysym.scancode);
    }
    return true;
}

bool stream_input_handle_mouse_event(stream_manager_t *manager, const SDL_Event *event) {
    if (!manager->app->settings->enable_input) {
        return true;
    }
    switch (event->type) {
        case SDL_MOUSEMOTION: {
            if (input_manager_get_and_reset_mouse_movement(manager->app->input_manager)) {
                break;
            }
            if (manager->app->settings->relmouse) {
                IHS_SessionSendMouseMovement(manager->session, event->motion.xrel, event->motion.yrel);
            } else {
                int w = 0, h = 0;
                SDL_GetWindowSize(manager->app->ui->window, &w, &h);
                if (w <= 0 || h <= 0) {
                    return true;
                }
                float nx, ny;
                if (manager->capture_width > 0 && manager->capture_height > 0) {
                    float scale = SDL_min((float) w / (float) manager->capture_width,
                                          (float) h / (float) manager->capture_height);
                    float dst_w = (float) manager->capture_width * scale;
                    float dst_h = (float) manager->capture_height * scale;
                    float ofs_x = ((float) w - dst_w) / 2.0f;
                    float ofs_y = ((float) h - dst_h) / 2.0f;
                    nx = ((float) event->motion.x - ofs_x) / dst_w;
                    ny = ((float) event->motion.y - ofs_y) / dst_h;
                } else {
                    nx = (float) event->motion.x / (float) w;
                    ny = (float) event->motion.y / (float) h;
                }
                if (nx < 0.0f) nx = 0.0f;
                if (nx > 1.0f) nx = 1.0f;
                if (ny < 0.0f) ny = 0.0f;
                if (ny > 1.0f) ny = 1.0f;
                IHS_SessionSendMousePosition(manager->session, nx, ny);
            }
            return true;
        }
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP: {
            IHS_StreamInputMouseButton button = 0;
            switch (event->button.button) {
                case SDL_BUTTON_LEFT:
                    button = IHS_MOUSE_BUTTON_LEFT;
                    break;
                case SDL_BUTTON_RIGHT:
                    button = IHS_MOUSE_BUTTON_RIGHT;
                    break;
                case SDL_BUTTON_MIDDLE:
                    button = IHS_MOUSE_BUTTON_MIDDLE;
                    break;
                case SDL_BUTTON_X1:
                    button = IHS_MOUSE_BUTTON_X1;
                    break;
                case SDL_BUTTON_X2:
                    button = IHS_MOUSE_BUTTON_X2;
                    break;
            }
            if (button != 0) {
                if (event->button.state == SDL_RELEASED) {
                    IHS_SessionSendMouseUp(manager->session, button);
                } else {
                    IHS_SessionSendMouseDown(manager->session, button);
                }
            }
            return true;
        }
        case SDL_MOUSEWHEEL: {
            Sint32 x = event->wheel.x, y = event->wheel.y;
            if (event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
                x *= -1;
                y *= -1;
            }
            if (x != 0) {
                IHS_SessionSendMouseWheel(manager->session, x < 0 ? IHS_MOUSE_WHEEL_LEFT : IHS_MOUSE_WHEEL_RIGHT);
            }
            if (y != 0) {
                IHS_SessionSendMouseWheel(manager->session, y > 0 ? IHS_MOUSE_WHEEL_UP : IHS_MOUSE_WHEEL_DOWN);
            }
            return true;
        }
    }
    return false;
}