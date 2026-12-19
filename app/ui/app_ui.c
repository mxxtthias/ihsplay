#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <lvgl.h>
#include <src/draw/sdl/lv_draw_sdl.h>

#include "app_ui.h"
#include "launcher.h"
#include "logging.h"
#include "lvgl/fonts/bootstrap-icons/regular.h"
#include "lvgl/keypad.h"
#include "lvgl/mouse.h"
#include "lvgl/theme.h"
#include "backend/stream_manager.h"
#include "ui_glass_glow.h"

static void app_input_populate_group(app_ui_t *ui);

static void app_ui_focus_cb(lv_group_t *group);

/* Soft coloured ambient light behind the frosted glass, like the living backdrop Liquid Glass refracts.
 * cx/cy is where the centre of the radial light should sit, in screen pixels. */
static void app_ui_add_ambient_glow(lv_obj_t *parent, uint32_t color, lv_opa_t opa, uint16_t zoom,
                                    lv_coord_t cx, lv_coord_t cy) {
    lv_obj_t *glow = lv_img_create(parent);
    lv_img_set_src(glow, &ui_glass_glow);
    lv_img_set_zoom(glow, zoom);
    lv_obj_set_style_img_recolor(glow, lv_color_hex(color), 0);
    lv_obj_set_style_img_recolor_opa(glow, LV_OPA_COVER, 0);
    lv_obj_set_style_img_opa(glow, opa, 0);
    lv_obj_clear_flag(glow, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    /* The 64x64 source is scaled around its centre, so the widget's top-left sits 32px up/left of cx/cy. */
    lv_obj_align(glow, LV_ALIGN_TOP_LEFT, cx - 32, cy - 32);
}

/* Look for a bundled font next to the executable first, then relative to the working directory. */
static bool app_ui_find_font(const char *base_path, const char *name, char *out, size_t size) {
    if (base_path != NULL && base_path[0] != '\0') {
        size_t len = strlen(base_path);
        snprintf(out, size, "%s%sfonts/%s", base_path, base_path[len - 1] == '/' ? "" : "/", name);
        if (access(out, R_OK) == 0) {
            return true;
        }
    }
    snprintf(out, size, "fonts/%s", name);
    return access(out, R_OK) == 0;
}

app_ui_t *app_ui_create(app_t *app, lv_disp_t *disp) {
    lv_draw_sdl_drv_param_t *param = disp->driver->user_data;
    app_ui_t *ui = calloc(1, sizeof(app_ui_t));
    ui->app = app;
    ui->window = param->user_data;
    ui->root = lv_disp_get_scr_act(disp);
    ui->fm = lv_fragment_manager_create(NULL);

    lv_group_t *group = lv_group_create();
    group->user_data = ui;
    lv_group_set_editing(group, 0);
    lv_group_set_default(group);
    lv_group_set_focus_cb(group, app_ui_focus_cb);
    ui->group = group;
    _lv_ll_init(&ui->modal_groups, sizeof(lv_group_t *));

    ui->indev.mouse = app_lv_mouse_indev_init();
    ui->indev.keypad = app_indev_keypad_init(app);

    app_ui_fontset_set_default_size(ui, &ui->font);
    app_ui_fontset_set_default_size(ui, &ui->iconfont);

    /* Bundled Motiva Sans for a consistent Steam-like look on webOS; fall back to DejaVu then system sans-serif. */
    char *base_path = SDL_GetBasePath();
    char regular_path[1024];
    char bold_path[1024];
    if (app_ui_find_font(base_path, "MotivaSans-Regular.ttf", regular_path, sizeof(regular_path))) {
        const char *bold = app_ui_find_font(base_path, "MotivaSans-Bold.ttf", bold_path, sizeof(bold_path)) ?
                           bold_path : NULL;
        app_ui_fontset_init_files(&ui->font, regular_path, bold);
        commons_log_info("UI", "Font loaded: %s%s", regular_path, bold != NULL ? " (regular + bold)" : " (regular only)");
    } else if (app_ui_find_font(base_path, "UIFont.ttf", regular_path, sizeof(regular_path))) {
        app_ui_fontset_init_file(&ui->font, regular_path);
        commons_log_info("UI", "Font loaded: %s", regular_path);
    } else {
        app_ui_fontset_init_fc(&ui->font, "sans-serif");
        commons_log_info("UI", "Font loaded: system sans-serif via fontconfig (bundled fonts not found)");
    }
    if (base_path != NULL) {
        SDL_free(base_path);
    }
    app_ui_fontset_init_mem(&ui->iconfont, "bootstrap-icons", ttf_bootstrap_icons_data,
                            ttf_bootstrap_icons_size);
    app_ui_fontset_apply_fallback(&ui->font, &ui->iconfont);

    /* Show the themed deep-gradient backdrop so translucent glass surfaces have something to refract. */
    lv_obj_set_style_bg_opa(ui->root, LV_OPA_COVER, 0);

    lv_style_init(&ui->styles.action_btn_label);
    lv_style_set_text_font(&ui->styles.action_btn_label, ui->iconfont.heading2);

    lv_theme_set_parent(&ui->theme, lv_disp_get_theme(disp));
    app_theme_init(&ui->theme, ui);
    lv_disp_set_theme(disp, &ui->theme);

    /* Backdrop layer below the app fragments so the coloured lights never cover the UI or the video. */
    lv_obj_t *ambient = lv_obj_create(ui->root);
    lv_obj_remove_style_all(ambient);
    lv_obj_clear_flag(ambient, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(ambient, LV_PCT(100), LV_PCT(100));
    ui->ambient = ambient;

    lv_coord_t width = lv_disp_get_hor_res(disp);
    lv_coord_t height = lv_disp_get_ver_res(disp);
    lv_coord_t short_side = LV_MIN(width, height);
    /* Glow radius scales with the screen but is capped so 4K TVs don't pay for huge transformed images. */
    uint32_t base_zoom = (uint32_t) short_side * 4;
    if (base_zoom > 4320) {
        base_zoom = 4320;
    }
    uint16_t zoom_tl = (uint16_t) base_zoom;
    uint16_t zoom_tr = (uint16_t) (base_zoom * 7 / 8);
    uint16_t zoom_br = zoom_tl;
    uint16_t zoom_bl = (uint16_t) (base_zoom * 3 / 4);
    /* The radial light's reach is zoom / 8 pixels; park each centre just outside its corner. */
    lv_coord_t r_tl = zoom_tl / 8;
    lv_coord_t r_tr = zoom_tr / 8;
    lv_coord_t r_br = zoom_br / 8;
    lv_coord_t r_bl = zoom_bl / 8;
    /* Calm blue-only glow: the "glass" half of the look, kept faint so surfaces still read as flat Steam panels. */
    app_ui_add_ambient_glow(ambient, 0x1b74e8, LV_OPA_30, zoom_tl, -r_tl / 4, -r_tl / 4);
    app_ui_add_ambient_glow(ambient, 0x1b74e8, LV_OPA_20, zoom_tr, width + r_tr / 4, -r_tr / 5);
    app_ui_add_ambient_glow(ambient, 0x0f8fc9, LV_OPA_20, zoom_br, width + r_br / 5, height + r_br / 4);
    app_ui_add_ambient_glow(ambient, 0x1b74e8, LV_OPA_20, zoom_bl, -r_bl / 4, height + r_bl / 5);
    return ui;
}

void app_ui_created(app_ui_t *ui) {
    app_ui_push_fragment(ui, &launcher_fragment_class, NULL);
    app_ui_resized(ui, lv_obj_get_width(ui->root), lv_obj_get_height(ui->root));
}

void app_ui_destroy(app_ui_t *ui) {
    lv_group_set_default(NULL);
    lv_group_del(ui->group);
    _lv_ll_clear(&ui->modal_groups);

    lv_style_reset(&ui->styles.action_btn_label);

    app_ui_fontset_deinit(&ui->iconfont);
    app_ui_fontset_deinit(&ui->font);
    lv_fragment_manager_del(ui->fm);

    app_indev_keypad_deinit(ui->indev.keypad);
    app_lv_mouse_indev_deinit(ui->indev.mouse);

    app_theme_deinit(&ui->theme);

    free(ui);
}

void app_ui_resized(app_ui_t *ui, int width, int height) {
    stream_manager_set_viewport_size(ui->app->stream_manager, width, height);
}

void app_ui_set_ignore_keys(app_ui_t *ui, bool ignore) {
    app_indev_keypad_set_ignore(ui->indev.keypad, ignore);
}

lv_fragment_t *app_ui_create_fragment(app_ui_t *ui, const lv_fragment_class_t *cls, void *args) {
    app_ui_fragment_args_t fargs = {ui->app, args};
    return lv_fragment_create(cls, &fargs);
}

void app_ui_push_fragment(app_ui_t *ui, const lv_fragment_class_t *cls, void *args) {
    lv_fragment_t *f = app_ui_create_fragment(ui, cls, args);
    lv_fragment_manager_push(ui->fm, f, &ui->root);
    app_ui_update_nav_back(ui);
}

void app_ui_remove_fragment(app_ui_t *ui, lv_fragment_t *f) {
    lv_fragment_manager_remove(ui->fm, f);
    app_ui_update_nav_back(ui);
}

void app_ui_pop_top_fragment(app_ui_t *ui) {
    lv_fragment_manager_pop(ui->fm);
    app_ui_update_nav_back(ui);
}

bool app_ui_dispatch_event(app_ui_t *ui, app_event_type_t type, app_ui_event_data_t *data) {
    bool handled = lv_fragment_manager_send_event(ui->fm, type, data);
    if (type == APP_UI_NAV_QUIT && !handled) {
        app_quit(ui->app);
        return true;
    }
    return handled;
}

void app_ui_push_modal_group(app_ui_t *ui, lv_group_t *group) {
    LV_ASSERT_NULL(group);
    lv_group_t **tail = _lv_ll_ins_tail(&ui->modal_groups);
    *tail = group;
    app_input_populate_group(ui);
}

void app_ui_remove_modal_group(app_ui_t *ui, lv_group_t *group) {
    lv_group_t **node = NULL;
    _LV_LL_READ_BACK(&ui->modal_groups, node) {
        if (*node == group) break;
    }
    if (node) {
        _lv_ll_remove(&ui->modal_groups, node);
        lv_mem_free(node);
    }
    app_input_populate_group(ui);
}

lv_group_t *app_ui_get_input_group(app_ui_t *ui) {
    return ui->indev.keypad->group;
}

void app_ui_update_nav_back(app_ui_t *ui) {
    size_t stack_size = lv_fragment_manager_get_stack_size(ui->fm);
    LV_ASSERT(stack_size > 0);
    app_ui_set_handle_nav_back(ui, stack_size > 1);
}

static void app_input_populate_group(app_ui_t *ui) {
    lv_group_t *group = NULL;
    lv_group_t *const *tail = _lv_ll_get_tail(&ui->modal_groups);
    if (tail) {
        group = *tail;
    }
    if (!group) {
        group = ui->group;
    }
    if (!group) {
        group = lv_group_get_default();
    }
    lv_indev_set_group(ui->indev.keypad, group);
    lv_indev_set_group(ui->indev.mouse, group);
}

static void app_ui_focus_cb(lv_group_t *group) {

}