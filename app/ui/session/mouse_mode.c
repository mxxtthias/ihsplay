#include "mouse_mode.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>

#include "app.h"
#include "backend/stream_manager.h"
#include "lvgl/theme.h"
#include "backend/input_manager.h"

enum { TICK_MS = 8, HINT_MS = 5000, HOST_CURSOR_QUIET_MS = 500, PRESS_SETTLE_MS = 100 };
enum { POINTER_HEIGHT = 16 };
enum { MOVE_DEADZONE = 6000, SCROLL_DEADZONE = 10000, AXIS_MAX = 32767 };
enum { HOLD_A = 1, HOLD_PAD = 2, HOLD_X = 4, HOLD_LEFT = HOLD_A | HOLD_PAD };

struct mouse_mode_t {
    app_t *app;
    lv_obj_t *pointer, *hint;
    lv_img_dsc_t image;
    lv_timer_t *timer;
    bool active, placed;
    // Pointer position in window pixels
    float x, y;
    bool dirty;
    Uint32 last_tick, moved_at, started_at;
    unsigned host_cursor_serial;
    int held;
    bool b_down;
    int move_x, move_y, scroll_y;
    float scroll;
    bool touching;
    SDL_JoystickID touch_pad;
    int touch_finger;
    float touch_x, touch_y;
    Uint32 touch_at, pressed_at;
};

static void tick_cb(lv_timer_t *timer);

/** Distance from a point to the arrow's outline, negative inside of it. */
static float arrow_distance(float x, float y) {
    static const float points[][2] = {{0, 0}, {0, 16}, {3.7f, 12.6f}, {6.2f, 18.2f},
                                      {8.6f, 17.2f}, {6.2f, 11.8f}, {11.2f, 11.8f}};
    const int count = sizeof(points) / sizeof(*points);
    float best = FLT_MAX;
    bool inside = false;
    for (int i = 0, j = count - 1; i < count; j = i++) {
        float ax = points[j][0], ay = points[j][1], bx = points[i][0], by = points[i][1];
        float dx = bx - ax, dy = by - ay;
        float t = SDL_clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
        best = SDL_min(best, hypotf(x - ax - t * dx, y - ay - t * dy));
        if ((ay > y) != (by > y) && x < ax + (y - ay) / dy * dx) {
            inside = !inside;
        }
    }
    return inside ? -best : best;
}

/** Draws a white arrow with a dark outline. Its tip is one unit in from the top left. */
static void create_arrow(lv_img_dsc_t *image) {
    const float scale = (float) LV_DPX(POINTER_HEIGHT) / 18.2f, margin = 1.0f, stroke = 0.9f;
    int width = (int) ceilf(13.2f * scale), height = (int) ceilf(20.2f * scale);
    lv_color32_t *pixels = lv_mem_alloc(width * height * sizeof(lv_color32_t));
    LV_ASSERT_MALLOC(pixels);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            float d = arrow_distance(((float) x + 0.5f) / scale - margin, ((float) y + 0.5f) / scale - margin);
            float alpha = SDL_clamp((stroke - d) * scale + 0.5f, 0.0f, 1.0f);
            float white = SDL_clamp((-0.3f - d) * scale + 0.5f, 0.0f, 1.0f);
            lv_color32_t *pixel = &pixels[y * width + x];
            pixel->ch.red = pixel->ch.green = pixel->ch.blue = (uint8_t) (white * 255);
            pixel->ch.alpha = (uint8_t) (alpha * 255);
        }
    }
    image->header.always_zero = 0;
    image->header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
    image->header.w = width;
    image->header.h = height;
    image->data_size = width * height * sizeof(lv_color32_t);
    image->data = (const uint8_t *) pixels;
}

mouse_mode_t *mouse_mode_create(app_t *app, lv_obj_t *parent) {
    mouse_mode_t *mouse = calloc(1, sizeof(mouse_mode_t));
    mouse->app = app;
    create_arrow(&mouse->image);

    mouse->hint = lv_label_create(parent);
    lv_label_set_text_static(mouse->hint, "Mouse mode: A click, X right click, right stick scroll, B to leave");
    lv_obj_set_style_bg_color(mouse->hint, lv_color_hex(APP_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_opa(mouse->hint, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_ver(mouse->hint, LV_DPX(8), 0);
    lv_obj_set_style_pad_hor(mouse->hint, LV_DPX(14), 0);
    lv_obj_set_style_radius(mouse->hint, LV_DPX(4), 0);
    lv_obj_align(mouse->hint, LV_ALIGN_TOP_MID, 0, LV_DPX(20));
    lv_obj_add_flag(mouse->hint, LV_OBJ_FLAG_HIDDEN);

    mouse->pointer = lv_img_create(parent);
    lv_img_set_src(mouse->pointer, &mouse->image);
    lv_obj_add_flag(mouse->pointer, LV_OBJ_FLAG_FLOATING | LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(mouse->pointer, LV_OBJ_FLAG_CLICKABLE);

    mouse->timer = lv_timer_create(tick_cb, TICK_MS, mouse);
    return mouse;
}

void mouse_mode_destroy(mouse_mode_t *mouse) {
    lv_timer_del(mouse->timer);
    lv_obj_del(mouse->pointer);
    lv_obj_del(mouse->hint);
    lv_mem_free((void *) mouse->image.data);
    free(mouse);
}

static void send_position(mouse_mode_t *mouse) {
    if (!mouse->dirty) {
        return;
    }
    mouse->dirty = false;
    stream_manager_send_mouse_position(mouse->app->stream_manager, (int) mouse->x, (int) mouse->y);
}

static void set_held(mouse_mode_t *mouse, int source, bool down) {
    int before = mouse->held, after = down ? before | source : before & ~source;
    mouse->held = after;
    IHS_Session *session = stream_manager_active_session(mouse->app->stream_manager);
    if (!session) {
        return;
    }
    const struct { int mask; IHS_StreamInputMouseButton button; } buttons[] = {
            {HOLD_LEFT, IHS_MOUSE_BUTTON_LEFT}, {HOLD_X, IHS_MOUSE_BUTTON_RIGHT}};
    for (int i = 0; i < 2; ++i) {
        bool was = (before & buttons[i].mask) != 0, is = (after & buttons[i].mask) != 0;
        if (is && !was) {
            // Click where the pointer is now, not where it was at the last tick.
            send_position(mouse);
            IHS_SessionSendMouseDown(session, buttons[i].button);
        } else if (was && !is) {
            send_position(mouse);
            IHS_SessionSendMouseUp(session, buttons[i].button);
        }
    }
}

static void release_input(mouse_mode_t *mouse) {
    set_held(mouse, HOLD_LEFT | HOLD_X, false);
    mouse->b_down = mouse->touching = false;
    mouse->move_x = mouse->move_y = mouse->scroll_y = 0;
    mouse->scroll = 0;
}

static void move_by(mouse_mode_t *mouse, float dx, float dy) {
    lv_disp_t *disp = lv_obj_get_disp(mouse->pointer);
    float x = SDL_clamp(mouse->x + dx, 0.0f, (float) (lv_disp_get_hor_res(disp) - 1));
    float y = SDL_clamp(mouse->y + dy, 0.0f, (float) (lv_disp_get_ver_res(disp) - 1));
    if (x == mouse->x && y == mouse->y) {
        return;
    }
    mouse->x = x;
    mouse->y = y;
    mouse->dirty = true;
    mouse->moved_at = SDL_GetTicks();
}

static float axis_value(int value, int deadzone) {
    float v = SDL_clamp((float) (abs(value) - deadzone) / (float) (AXIS_MAX - deadzone), 0.0f, 1.0f);
    return value < 0 ? -v : v;
}

static void show(mouse_mode_t *mouse, bool visible) {
    if (visible) {
        lv_obj_clear_flag(mouse->pointer, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(mouse->pointer, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(mouse->hint, LV_OBJ_FLAG_HIDDEN);
    }
}

static void tick_cb(lv_timer_t *timer) {
    mouse_mode_t *mouse = timer->user_data;
    stream_manager_t *manager = mouse->app->stream_manager;
    if (stream_manager_is_mouse_mode(manager) &&
        input_manager_sdl_gamepad_count(mouse->app->input_manager) == 0) {
        // The last gamepad is gone: the next one to connect controls the game again
        stream_manager_set_mouse_mode(manager, false);
    }
    bool active = stream_manager_is_mouse_mode(manager) && !stream_manager_is_overlay_opened(manager);
    Uint32 now = SDL_GetTicks();
    if (active != mouse->active) {
        mouse->active = active;
        if (active) {
            mouse->started_at = mouse->last_tick = now;
            if (!mouse->placed) {
                lv_disp_t *disp = lv_obj_get_disp(mouse->pointer);
                mouse->x = (float) lv_disp_get_hor_res(disp) / 2;
                mouse->y = (float) lv_disp_get_ver_res(disp) / 2;
                mouse->placed = true;
            }
            mouse->dirty = true;
            lv_obj_clear_flag(mouse->hint, LV_OBJ_FLAG_HIDDEN);
        } else {
            release_input(mouse);
        }
        show(mouse, active);
    }
    if (!active) {
        return;
    }
    // Follow the host's cursor or the TV remote, unless this pointer is what is moving.
    int host_x, host_y;
    unsigned serial = stream_manager_get_cursor(manager, &host_x, &host_y);
    if (serial != mouse->host_cursor_serial) {
        mouse->host_cursor_serial = serial;
        if (now - mouse->moved_at > HOST_CURSOR_QUIET_MS) {
            mouse->x = (float) host_x;
            mouse->y = (float) host_y;
            mouse->dirty = false;
        }
    }
    float elapsed = (float) SDL_min(now - mouse->last_tick, 50) / 1000.0f;
    mouse->last_tick = now;
    float vx = axis_value(mouse->move_x, MOVE_DEADZONE), vy = axis_value(mouse->move_y, MOVE_DEADZONE);
    if (vx != 0 || vy != 0) {
        // Squared so small pushes stay precise. A full push crosses the screen in about a second.
        float speed = (float) lv_disp_get_hor_res(lv_obj_get_disp(mouse->pointer)) * SDL_min(hypotf(vx, vy), 1.0f);
        move_by(mouse, vx * speed * elapsed, vy * speed * elapsed);
    }
    float scroll = axis_value(mouse->scroll_y, SCROLL_DEADZONE);
    if (scroll == 0) {
        mouse->scroll = 0;
    } else {
        mouse->scroll += scroll * 15.0f * elapsed;
        IHS_Session *session = stream_manager_active_session(manager);
        while (session && fabsf(mouse->scroll) >= 1) {
            send_position(mouse);
            IHS_SessionSendMouseWheel(session, mouse->scroll < 0 ? IHS_MOUSE_WHEEL_UP : IHS_MOUSE_WHEEL_DOWN);
            mouse->scroll += mouse->scroll < 0 ? 1.0f : -1.0f;
        }
    }
    send_position(mouse);
    lv_coord_t tip = (lv_coord_t) lroundf((float) LV_DPX(POINTER_HEIGHT) / 18.2f);
    lv_obj_set_pos(mouse->pointer, (lv_coord_t) mouse->x - tip, (lv_coord_t) mouse->y - tip);
    if (now - mouse->started_at > HINT_MS) {
        lv_obj_add_flag(mouse->hint, LV_OBJ_FLAG_HIDDEN);
    }
}

#if SDL_VERSION_ATLEAST(2, 0, 14)
static void handle_touch(mouse_mode_t *mouse, const SDL_ControllerTouchpadEvent *touch) {
    if (touch->touchpad != 0) {
        return;
    }
    if (!mouse->touching) {
        if (touch->type == SDL_CONTROLLERTOUCHPADUP) {
            return;
        }
        mouse->touching = true;
        mouse->touch_pad = touch->which;
        mouse->touch_finger = touch->finger;
    } else if (mouse->touch_pad != touch->which || mouse->touch_finger != touch->finger) {
        return;
    } else if (touch->type == SDL_CONTROLLERTOUCHPADUP) {
        mouse->touching = false;
        return;
    } else if (touch->type == SDL_CONTROLLERTOUCHPADMOTION &&
               // Pressing the pad nudges the finger. Don't let that move the click.
               !((mouse->held & HOLD_PAD) && touch->timestamp - mouse->pressed_at < PRESS_SETTLE_MS)) {
        lv_disp_t *disp = lv_obj_get_disp(mouse->pointer);
        float dx = touch->x - mouse->touch_x, dy = touch->y - mouse->touch_y;
        float speed = hypotf(dx, dy) / (float) SDL_max(touch->timestamp - mouse->touch_at, 4);
        // Slow strokes are precise, and quick ones cross the screen.
        float gain = SDL_min(0.6f + speed * 400.0f, 1.8f);
        move_by(mouse, dx * gain * (float) lv_disp_get_hor_res(disp), dy * gain * (float) lv_disp_get_ver_res(disp));
    }
    mouse->touch_x = touch->x;
    mouse->touch_y = touch->y;
    mouse->touch_at = touch->timestamp;
}
#endif

void mouse_mode_handle_controller(mouse_mode_t *mouse, const SDL_Event *event) {
    if (!mouse->active) {
        return;
    }
    switch (event->type) {
        case SDL_CONTROLLERAXISMOTION: {
            switch (event->caxis.axis) {
                case SDL_CONTROLLER_AXIS_LEFTX:
                    mouse->move_x = event->caxis.value;
                    break;
                case SDL_CONTROLLER_AXIS_LEFTY:
                    mouse->move_y = event->caxis.value;
                    break;
                case SDL_CONTROLLER_AXIS_RIGHTY:
                    mouse->scroll_y = event->caxis.value;
                    break;
            }
            break;
        }
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP: {
            bool down = event->type == SDL_CONTROLLERBUTTONDOWN;
            switch (event->cbutton.button) {
                case SDL_CONTROLLER_BUTTON_A:
                    set_held(mouse, HOLD_A, down);
                    break;
                case SDL_CONTROLLER_BUTTON_X:
                    set_held(mouse, HOLD_X, down);
                    break;
#if SDL_VERSION_ATLEAST(2, 0, 14)
                case SDL_CONTROLLER_BUTTON_TOUCHPAD:
                    if (down) mouse->pressed_at = event->cbutton.timestamp;
                    set_held(mouse, HOLD_PAD, down);
                    break;
#endif
                case SDL_CONTROLLER_BUTTON_B:
                    // Leave on release, so the game never sees any of this press.
                    if (!down && mouse->b_down) {
                        stream_manager_set_mouse_mode(mouse->app->stream_manager, false);
                    }
                    mouse->b_down = down;
                    break;
            }
            break;
        }
#if SDL_VERSION_ATLEAST(2, 0, 14)
        case SDL_CONTROLLERTOUCHPADDOWN:
        case SDL_CONTROLLERTOUCHPADMOTION:
        case SDL_CONTROLLERTOUCHPADUP: {
            handle_touch(mouse, &event->ctouchpad);
            break;
        }
#endif
        case SDL_CONTROLLERDEVICEREMOVED: {
            release_input(mouse);
            break;
        }
    }
}
