#include <assert.h>
#include <stdio.h>
#include "app.h"
#include "app_ui.h"
#include "config.h"

#include "launcher.h"

#include "hosts/hosts_fragment.h"
#include "settings/settings.h"
#include "support/support.h"

#include "lvgl/fonts/bootstrap-icons/symbols.h"
#include "steam_link_logo.h"

#include "backend/host_manager.h"
#include "array_list.h"
#include "lvgl/ext/lv_dir_focus.h"
#include "lvgl/theme.h"
#include "ui/connection/connection_fragment.h"
#include "backend/input_manager.h"

typedef struct launcher_fragment {
    lv_fragment_t base;
    app_t *app;
    lv_coord_t row_dsc[7], col_dsc[4];
    struct {
        lv_style_t root;
        lv_style_t option_icon;
        lv_style_t play_btn;
        lv_style_t play_btn_focused;
        lv_style_t play_btn_pressed;
        lv_style_t option_btn;
    } styles;
    lv_obj_t *nav_content;
    lv_obj_t *btn_steam;
    lv_obj_t *selected_host;
    lv_obj_t *gamepads;

    uint64_t selected_host_id;

    int num_launch_options;
} launcher_fragment;

static void constructor(lv_fragment_t *self, void *arg);

static void destructor(lv_fragment_t *self);

static lv_obj_t *create_obj(lv_fragment_t *self, lv_obj_t *container);

static void obj_created(lv_fragment_t *self, lv_obj_t *obj);

static void obj_will_delete(lv_fragment_t *self, lv_obj_t *obj);

static void obj_deleted(lv_fragment_t *self, lv_obj_t *obj);

static void hosts_changed(array_list_t *list, host_manager_hosts_change change_type, int change_index, void *context);

static void launcher_gamepads_changed(launcher_fragment *fragment);;

static bool event_cb(lv_fragment_t *self, int type, void *data);

typedef enum launch_trailing_t {
    LAUNCH_TRAILING_NONE,
    LAUNCH_TRAILING_CHEVRON,
    LAUNCH_TRAILING_RADIO,
} launch_trailing_t;

static lv_obj_t *launch_option_create_card(launcher_fragment *fragment, const char *icon, const char *title,
                                           const char *subtitle, launch_trailing_t trailing);

static void launch_option_paint_mark(lv_obj_t *mark, lv_color_t color);

static void launch_option_focus_cb(lv_event_t *e);

static lv_obj_t *launch_option_get_label(lv_obj_t *obj);

static void launch_option_set_text(lv_obj_t *obj, const char *label, const char *subtitle);

static lv_obj_t *launch_option_get_subtitle(lv_obj_t *obj);

static void focus_content(lv_event_t *e);

static void play_btn_key(lv_event_t *e);

static void open_settings(lv_event_t *e);

static void open_support(lv_event_t *e);

static void select_host(lv_event_t *e);

static void request_session(lv_event_t *e);

static void launcher_quit(lv_event_t *e);

static void hosts_update(launcher_fragment *fragment);

static const IHS_HostInfo *get_selected_host(launcher_fragment *fragment);

const lv_fragment_class_t launcher_fragment_class = {
        .constructor_cb = constructor,
        .destructor_cb = destructor,
        .create_obj_cb = create_obj,
        .obj_created_cb = obj_created,
        .obj_will_delete_cb = obj_will_delete,
        .obj_deleted_cb = obj_deleted,
        .event_cb = event_cb,
        .instance_size = sizeof(launcher_fragment),
};

static const host_manager_listener_t host_manager_listener = {
        .hosts_changed = hosts_changed,
};

static void constructor(lv_fragment_t *self, void *arg) {
    app_ui_fragment_args_t *fargs = arg;
    launcher_fragment *fragment = (launcher_fragment *) self;
    fragment->app = fargs->app;
    /* Two equal columns and two equal rows: the green card takes the whole left column, the two option cards stack on
     * the right. */
    fragment->col_dsc[0] = LV_GRID_FR(1);
    fragment->col_dsc[1] = LV_GRID_FR(1);
    fragment->col_dsc[2] = LV_GRID_TEMPLATE_LAST;
    fragment->row_dsc[0] = LV_GRID_FR(1);
    fragment->row_dsc[1] = LV_GRID_FR(1);
    fragment->row_dsc[2] = LV_GRID_TEMPLATE_LAST;

    lv_style_init(&fragment->styles.root);
    lv_style_set_pad_gap(&fragment->styles.root, LV_DPX(10));
    lv_style_set_pad_hor(&fragment->styles.root, 0);
    lv_style_set_pad_top(&fragment->styles.root, LV_DPX(40));
    lv_style_set_pad_bottom(&fragment->styles.root, 0);

    lv_style_init(&fragment->styles.option_icon);
    lv_style_set_text_font(&fragment->styles.option_icon, fragment->app->ui->font.heading3);
    lv_style_set_text_color(&fragment->styles.option_icon, lv_color_hex(APP_COLOR_ACCENT));

    /* Flat Steam "Play" green: solid fill, no gradient, no rim. Focus brightens it and adds a thin white
     * outline plus a soft green glow (the only glassy touch). */
    lv_style_init(&fragment->styles.play_btn);
    lv_style_set_bg_color(&fragment->styles.play_btn, lv_color_hex(APP_COLOR_PLAY));
    lv_style_set_bg_opa(&fragment->styles.play_btn, LV_OPA_COVER);
    lv_style_set_border_width(&fragment->styles.play_btn, 0);
    lv_style_set_radius(&fragment->styles.play_btn, LV_DPX(APP_RADIUS_CARD));
    lv_style_set_shadow_width(&fragment->styles.play_btn, 0);
    lv_style_set_text_color(&fragment->styles.play_btn, lv_color_white());

    lv_style_init(&fragment->styles.play_btn_focused);
    lv_style_set_bg_color(&fragment->styles.play_btn_focused, lv_color_hex(APP_COLOR_PLAY_HOVER));
    lv_style_set_bg_opa(&fragment->styles.play_btn_focused, LV_OPA_COVER);
    /* Same kind of glow the other buttons get, just green: no outline. */
    lv_style_set_shadow_width(&fragment->styles.play_btn_focused, LV_DPX(18));
    lv_style_set_shadow_spread(&fragment->styles.play_btn_focused, LV_DPX(1));
    lv_style_set_shadow_color(&fragment->styles.play_btn_focused, lv_color_hex(APP_COLOR_PLAY_HOVER));
    lv_style_set_shadow_opa(&fragment->styles.play_btn_focused, LV_OPA_50);
    lv_style_set_shadow_ofs_y(&fragment->styles.play_btn_focused, 0);

    lv_style_init(&fragment->styles.play_btn_pressed);
    lv_style_set_bg_color(&fragment->styles.play_btn_pressed, lv_color_hex(APP_COLOR_PLAY_PRESSED));
    lv_style_set_bg_opa(&fragment->styles.play_btn_pressed, LV_OPA_COVER);

    lv_style_init(&fragment->styles.option_btn);
    lv_style_set_bg_color(&fragment->styles.option_btn, lv_color_hex(APP_COLOR_BUTTON));
    lv_style_set_bg_opa(&fragment->styles.option_btn, LV_OPA_60);
    lv_style_set_radius(&fragment->styles.option_btn, LV_DPX(APP_RADIUS_BTN));
    lv_style_set_border_width(&fragment->styles.option_btn, LV_DPX(1));
    lv_style_set_border_color(&fragment->styles.option_btn, lv_color_white());
    lv_style_set_border_opa(&fragment->styles.option_btn, LV_OPA_10);
    lv_style_set_radius(&fragment->styles.option_btn, LV_DPX(APP_RADIUS_CARD));
    lv_style_set_pad_hor(&fragment->styles.option_btn, LV_DPX(28));
    lv_style_set_pad_ver(&fragment->styles.option_btn, LV_DPX(20));
}

static void destructor(lv_fragment_t *self) {
    launcher_fragment *fragment = (launcher_fragment *) self;
    lv_style_reset(&fragment->styles.option_btn);
    lv_style_reset(&fragment->styles.play_btn_pressed);
    lv_style_reset(&fragment->styles.play_btn_focused);
    lv_style_reset(&fragment->styles.play_btn);
    lv_style_reset(&fragment->styles.option_icon);
    lv_style_reset(&fragment->styles.root);
}

static lv_obj_t *create_obj(lv_fragment_t *self, lv_obj_t *container) {
    launcher_fragment *fragment = (launcher_fragment *) self;
    fragment->num_launch_options = 0;
    lv_obj_t *win = app_lv_win_create(container);

    lv_obj_t *header = lv_win_get_header(win);
    lv_obj_clean(header);
    lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *brand_logo = lv_img_create(header);
    lv_img_set_src(brand_logo, lv_disp_get_ver_res(NULL) >= 1000 ? &steam_link_logo_large : &steam_link_logo_small);

    lv_obj_t *spacer = lv_obj_create(header);
    lv_obj_remove_style_all(spacer);
    lv_obj_set_flex_grow(spacer, 1);
    lv_obj_set_height(spacer, 1);

    lv_obj_add_event_cb(header, focus_content, LV_EVENT_KEY, fragment);

    lv_obj_t *btn_settings = lv_btn_create(header);
    lv_obj_set_size(btn_settings, LV_DPX(40), LV_DPX(40));
    lv_obj_set_style_radius(btn_settings, LV_DPX(APP_RADIUS_BTN), 0);
    lv_obj_t *btn_settings_icon = lv_label_create(btn_settings);
    lv_obj_set_style_text_font(btn_settings_icon, fragment->app->ui->iconfont.heading3, 0);
    lv_label_set_text_static(btn_settings_icon, BS_SYMBOL_GEAR_FILL);
    lv_obj_center(btn_settings_icon);
    lv_obj_add_event_cb(btn_settings, open_settings, LV_EVENT_CLICKED, fragment);
    lv_obj_add_flag(btn_settings, LV_OBJ_FLAG_EVENT_BUBBLE);

    lv_obj_t *btn_support = lv_btn_create(header);
    lv_obj_set_size(btn_support, LV_DPX(40), LV_DPX(40));
    lv_obj_set_style_radius(btn_support, LV_DPX(APP_RADIUS_BTN), 0);
    lv_obj_t *btn_support_icon = lv_label_create(btn_support);
    lv_obj_set_style_text_font(btn_support_icon, fragment->app->ui->iconfont.heading3, 0);
    lv_label_set_text_static(btn_support_icon, BS_SYMBOL_QUESTION_CIRCLE_FILL);
    lv_obj_center(btn_support_icon);
    lv_obj_add_event_cb(btn_support, open_support, LV_EVENT_CLICKED, fragment);
    lv_obj_add_flag(btn_support, LV_OBJ_FLAG_EVENT_BUBBLE);

    lv_obj_t *btn_quit = lv_btn_create(header);
    lv_obj_set_size(btn_quit, LV_DPX(40), LV_DPX(40));
    lv_obj_set_style_radius(btn_quit, LV_DPX(APP_RADIUS_BTN), 0);
    lv_obj_t *btn_quit_icon = lv_label_create(btn_quit);
    lv_obj_set_style_text_font(btn_quit_icon, fragment->app->ui->iconfont.heading3, 0);
    lv_label_set_text_static(btn_quit_icon, BS_SYMBOL_X_LG);
    lv_obj_center(btn_quit_icon);
    lv_obj_add_event_cb(btn_quit, launcher_quit, LV_EVENT_CLICKED, fragment->app);
    lv_obj_add_flag(btn_quit, LV_OBJ_FLAG_EVENT_BUBBLE);

    lv_obj_t *nav_content = lv_win_get_content(win);
    lv_obj_add_event_cb(nav_content, focus_content, LV_EVENT_KEY, fragment);
    fragment->nav_content = nav_content;

    lv_obj_set_layout(nav_content, LV_LAYOUT_GRID);
    lv_obj_set_grid_dsc_array(nav_content, fragment->col_dsc, fragment->row_dsc);
    lv_obj_set_style_pad_gap(nav_content, LV_DPX(20), 0);

    /* Big green card: the whole left column. */
    lv_obj_t *btn_steam = lv_btn_create(nav_content);
    fragment->btn_steam = btn_steam;
    lv_obj_add_flag(btn_steam, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_style(btn_steam, &fragment->styles.play_btn, 0);
    lv_obj_add_style(btn_steam, &fragment->styles.play_btn_focused, LV_STATE_FOCUS_KEY);
    lv_obj_add_style(btn_steam, &fragment->styles.play_btn_pressed, LV_STATE_PRESSED);
    lv_obj_set_grid_cell(btn_steam, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_STRETCH, 0, 2);
    lv_obj_set_flex_flow(btn_steam, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(btn_steam, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(btn_steam, LV_DPX(10), 0);

    lv_obj_t *img_steam = lv_label_create(btn_steam);
    lv_obj_set_style_text_font(img_steam, fragment->app->ui->iconfont.heading1, 0);
    lv_obj_set_style_text_color(img_steam, lv_color_white(), 0);
    lv_label_set_text_static(img_steam, BS_SYMBOL_STEAM);
    lv_obj_t *label_steam = lv_label_create(btn_steam);
    lv_obj_set_style_text_font(label_steam, fragment->app->ui->font.heading2, 0);
    lv_obj_set_style_text_color(label_steam, lv_color_white(), 0);
    lv_label_set_text(label_steam, "Launch in Steam");
    lv_obj_t *label_steam_sub = lv_label_create(btn_steam);
    lv_obj_set_style_text_color(label_steam_sub, lv_color_hex(APP_COLOR_PLAY_TEXT), 0);
    lv_label_set_text(label_steam_sub, "Big Picture · Steam Link");

    lv_obj_t *pill_gap = lv_obj_create(btn_steam);
    lv_obj_remove_style_all(pill_gap);
    lv_obj_clear_flag(pill_gap, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(pill_gap, 1, LV_DPX(12));

    /* "Start Streaming" chip: it only tells what the card does, the whole card is the button. */
    lv_obj_t *pill = lv_obj_create(btn_steam);
    lv_obj_remove_style_all(pill);
    lv_obj_clear_flag(pill, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_layout(pill, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(pill, LV_DPX(8), 0);
    lv_obj_set_style_pad_hor(pill, LV_DPX(22), 0);
    lv_obj_set_style_pad_ver(pill, LV_DPX(9), 0);
    lv_obj_set_style_radius(pill, LV_DPX(APP_RADIUS_BTN), 0);
    lv_obj_set_style_bg_color(pill, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_20, 0);
    lv_obj_t *pill_icon = lv_label_create(pill);
    lv_obj_set_style_text_font(pill_icon, fragment->app->ui->iconfont.heading3, 0);
    lv_obj_set_style_text_color(pill_icon, lv_color_white(), 0);
    lv_label_set_text_static(pill_icon, BS_SYMBOL_PLAY_CIRCLE_FILL);
    lv_obj_t *pill_label = lv_label_create(pill);
    lv_obj_set_style_text_color(pill_label, lv_color_white(), 0);
    lv_label_set_text_static(pill_label, "Start Streaming");

    lv_obj_add_event_cb(btn_steam, request_session, LV_EVENT_CLICKED, fragment);
    lv_obj_add_event_cb(btn_steam, play_btn_key, LV_EVENT_KEY, NULL);

    lv_obj_t *selected_host = launch_option_create_card(fragment, BS_SYMBOL_DISPLAY, "Select computer...",
                                                        "Connect to a PC on your network", LAUNCH_TRAILING_CHEVRON);
    fragment->selected_host = selected_host;
    lv_obj_add_event_cb(selected_host, select_host, LV_EVENT_CLICKED, fragment);

    lv_obj_t *gamepads = launch_option_create_card(fragment, BS_SYMBOL_CONTROLLER, "No gamepad connected",
                                                   "Connect a controller via Bluetooth", LAUNCH_TRAILING_RADIO);
    fragment->gamepads = gamepads;

    lv_obj_set_dir_focus_obj(btn_settings, LV_DIR_RIGHT, btn_support);
    lv_obj_set_dir_focus_obj(btn_settings, LV_DIR_BOTTOM, btn_steam);
    lv_obj_set_dir_focus_obj(btn_support, LV_DIR_RIGHT, btn_quit);
    lv_obj_set_dir_focus_obj(btn_support, LV_DIR_LEFT, btn_settings);
    lv_obj_set_dir_focus_obj(btn_support, LV_DIR_BOTTOM, btn_steam);
    lv_obj_set_dir_focus_obj(btn_quit, LV_DIR_LEFT, btn_support);
    lv_obj_set_dir_focus_obj(btn_quit, LV_DIR_BOTTOM, btn_steam);

    lv_obj_set_dir_focus_obj(btn_steam, LV_DIR_TOP, btn_settings);
    lv_obj_set_dir_focus_obj(btn_steam, LV_DIR_RIGHT, selected_host);

    lv_obj_set_dir_focus_obj(selected_host, LV_DIR_LEFT, btn_steam);
    lv_obj_set_dir_focus_obj(selected_host, LV_DIR_TOP, btn_settings);
    lv_obj_set_dir_focus_obj(selected_host, LV_DIR_BOTTOM, gamepads);

    lv_obj_set_dir_focus_obj(gamepads, LV_DIR_LEFT, btn_steam);
    lv_obj_set_dir_focus_obj(gamepads, LV_DIR_TOP, selected_host);

    return win;
}

static void obj_created(lv_fragment_t *self, lv_obj_t *obj) {
    launcher_fragment *fragment = (launcher_fragment *) self;

    hosts_update(fragment);
    host_manager_t *hosts_manager = fragment->app->host_manager;
    host_manager_register_listener(hosts_manager, &host_manager_listener, fragment);
    host_manager_discovery_start(hosts_manager);

    hosts_update(fragment);
    launcher_gamepads_changed(fragment);
}

static void obj_will_delete(lv_fragment_t *self, lv_obj_t *obj) {
    launcher_fragment *fragment = (launcher_fragment *) self;
    host_manager_discovery_stop(fragment->app->host_manager);
    host_manager_unregister_listener(fragment->app->host_manager, &host_manager_listener);
}

static void obj_deleted(lv_fragment_t *self, lv_obj_t *obj) {
    LV_UNUSED(obj);
}

void launcher_fragment_set_selected_host(lv_fragment_t *self, uint64_t client_id) {
    launcher_fragment *fragment = (launcher_fragment *) self;
    fragment->selected_host_id = client_id;
}

static void hosts_changed(array_list_t *list, host_manager_hosts_change change_type, int change_index, void *context) {
    launcher_fragment *fragment = (launcher_fragment *) context;
    if (array_list_size(list) > 0 && fragment->selected_host_id == 0) {
        const IHS_HostInfo *host = array_list_get(list, 0);
        fragment->selected_host_id = host->clientId;
    }
    hosts_update(fragment);
}

static void launcher_gamepads_changed(launcher_fragment *fragment) {
    input_manager_t *manager = fragment->app->input_manager;
    size_t count = input_manager_sdl_gamepad_count(manager);
    lv_obj_t *label = launch_option_get_label(fragment->gamepads);
    lv_obj_t *subtitle = launch_option_get_subtitle(fragment->gamepads);
    if (count == 0) {
        lv_label_set_text(label, "No gamepad connected");
        lv_label_set_text(subtitle, "Connect a controller via Bluetooth");
    } else {
        if (count == 1) {
            lv_label_set_text(label, "1 gamepad connected");
        } else {
            lv_label_set_text_fmt(label, "%u gamepads connected", (unsigned) count);
        }
        lv_label_set_text(subtitle, "Ready to use in your stream");
    }
}

static bool event_cb(lv_fragment_t *self, int type, void *data) {
    (void) data;
    launcher_fragment *fragment = (launcher_fragment *) self;
    switch (type) {
        case APP_UI_GAMEPAD_DEVICE_CHANGED:
            launcher_gamepads_changed(fragment);
            return true;
        case APP_UI_NAV_BACK:
            return true;
        default:
            return false;
    }
}

/* Option card: icon, bold title and a muted line under it on the left; a chevron or a signal icon on the right.
 * Children: 0 = text column (icon, title, subtitle), 1 = trailing mark. */
static lv_obj_t *launch_option_create_card(launcher_fragment *fragment, const char *icon, const char *title,
                                           const char *subtitle, launch_trailing_t trailing) {
    int row_pos = fragment->num_launch_options++;
    lv_obj_t *action = lv_btn_create(fragment->nav_content);
    lv_obj_add_flag(action, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_style(action, &fragment->styles.option_btn, 0);
    lv_obj_set_grid_cell(action, LV_GRID_ALIGN_STRETCH, 1, 1, LV_GRID_ALIGN_STRETCH, row_pos, 1);
    lv_obj_set_flex_flow(action, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(action, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(action, LV_DPX(12), 0);

    lv_obj_t *column = lv_obj_create(action);
    lv_obj_remove_style_all(column);
    lv_obj_clear_flag(column, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_width(column, 0);
    lv_obj_set_flex_grow(column, 1);
    lv_obj_set_height(column, LV_SIZE_CONTENT);
    lv_obj_set_layout(column, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(column, LV_DPX(6), 0);

    lv_obj_t *icon_obj = lv_img_create(column);
    lv_obj_add_style(icon_obj, &fragment->styles.option_icon, 0);
    lv_obj_set_style_text_font(icon_obj, fragment->app->ui->iconfont.heading1, 0);
    lv_img_set_src(icon_obj, icon);
    lv_obj_set_style_pad_bottom(icon_obj, LV_DPX(10), 0);

    lv_obj_t *title_obj = lv_label_create(column);
    lv_obj_set_width(title_obj, LV_PCT(100));
    lv_label_set_long_mode(title_obj, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(title_obj, fragment->app->ui->font.heading3, 0);
    lv_obj_set_style_text_color(title_obj, lv_color_white(), 0);
    lv_label_set_text(title_obj, title);

    lv_obj_t *subtitle_obj = lv_label_create(column);
    lv_obj_set_width(subtitle_obj, LV_PCT(100));
    lv_label_set_long_mode(subtitle_obj, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(subtitle_obj, fragment->app->ui->font.small, 0);
    lv_obj_set_style_text_color(subtitle_obj, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_label_set_text(subtitle_obj, subtitle);

    if (trailing == LAUNCH_TRAILING_CHEVRON) {
        lv_obj_t *mark = lv_label_create(action);
        lv_obj_set_style_text_font(mark, fragment->app->ui->font.heading1, 0);
        lv_obj_set_style_text_color(mark, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
        lv_label_set_text_static(mark, "\xE2\x80\xBA"); /* single right-pointing angle quotation mark */
    } else if (trailing == LAUNCH_TRAILING_RADIO) {
        lv_obj_t *mark = lv_obj_create(action);
        lv_obj_remove_style_all(mark);
        lv_obj_clear_flag(mark, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(mark, LV_DPX(34), LV_DPX(34));
        /* A dot with two arcs on each side, drawn: the icon font has no such glyph. */
        lv_obj_t *dot = lv_obj_create(mark);
        lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, LV_DPX(6), LV_DPX(6));
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_center(dot);
        static const struct {
            int size;
            int rotation;
        } arcs[] = {{16, 325}, {30, 325}, {16, 145}, {30, 145}};
        for (size_t i = 0; i < sizeof(arcs) / sizeof(arcs[0]); i++) {
            lv_obj_t *arc = lv_arc_create(mark);
            lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
            lv_obj_clear_flag(arc, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_size(arc, LV_DPX(arcs[i].size), LV_DPX(arcs[i].size));
            lv_obj_center(arc);
            lv_arc_set_rotation(arc, arcs[i].rotation);
            lv_arc_set_bg_angles(arc, 0, 70);
            lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_MAIN);
            lv_obj_set_style_arc_width(arc, LV_DPX(2), LV_PART_INDICATOR);
            lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
            lv_arc_set_angles(arc, 0, 70);
        }
        launch_option_paint_mark(mark, lv_color_hex(APP_COLOR_TEXT_MUTED));
    }

    /* The blue icon disappears on the blue focus fill: swap icon, subtitle and mark to white while selected. */
    lv_obj_add_event_cb(action, launch_option_focus_cb, LV_EVENT_FOCUSED, NULL);
    lv_obj_add_event_cb(action, launch_option_focus_cb, LV_EVENT_DEFOCUSED, NULL);
    lv_obj_add_event_cb(action, launch_option_focus_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(action, launch_option_focus_cb, LV_EVENT_RELEASED, NULL);
    return action;
}

static lv_obj_t *launch_option_get_label(lv_obj_t *obj) {
    return lv_obj_get_child(lv_obj_get_child(obj, 0), 1);
}

static lv_obj_t *launch_option_get_subtitle(lv_obj_t *obj) {
    return lv_obj_get_child(lv_obj_get_child(obj, 0), 2);
}

static void launch_option_set_text(lv_obj_t *obj, const char *label, const char *subtitle) {
    lv_label_set_text(launch_option_get_label(obj), label);
    lv_label_set_text(launch_option_get_subtitle(obj), subtitle);
}

/* Colors the trailing mark: a label (chevron) takes the text color, the drawn signal icon its arcs and dot. */
static void launch_option_paint_mark(lv_obj_t *mark, lv_color_t color) {
    if (lv_obj_check_type(mark, &lv_label_class)) {
        lv_obj_set_style_text_color(mark, color, 0);
        return;
    }
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(mark); i++) {
        lv_obj_t *child = lv_obj_get_child(mark, i);
        if (lv_obj_check_type(child, &lv_arc_class)) {
            lv_obj_set_style_arc_color(child, color, LV_PART_INDICATOR);
        } else {
            lv_obj_set_style_bg_color(child, color, 0);
        }
    }
}

static void focus_content(lv_event_t *e) {
    lv_obj_t *current_target = lv_event_get_current_target(e);
    lv_obj_t *target = lv_event_get_target(e);
    if (lv_obj_get_parent(target) != current_target) {
        return;
    }
    lv_obj_focus_dir_by_key(target, lv_event_get_key(e));
}

static void play_btn_key(lv_event_t *e) {
    /* Direct KEY handling: the tile is not a direct child of the keyboard target. */
    lv_obj_focus_dir_by_key(lv_event_get_current_target(e), lv_event_get_key(e));
}

static void open_settings(lv_event_t *e) {
    launcher_fragment *fragment = lv_event_get_user_data(e);
    app_ui_push_fragment(fragment->app->ui, &settings_fragment_class, NULL);
}

static void open_support(lv_event_t *e) {
    launcher_fragment *fragment = lv_event_get_user_data(e);
    app_ui_push_fragment(fragment->app->ui, &support_fragment_class, NULL);
}

static void select_host(lv_event_t *e) {
    launcher_fragment *fragment = lv_event_get_user_data(e);
    app_ui_push_fragment(fragment->app->ui, &hosts_fragment_class, fragment);
}

static void request_session(lv_event_t *e) {
    launcher_fragment *fragment = lv_event_get_user_data(e);
    const IHS_HostInfo *host = get_selected_host(fragment);
    if (host == NULL) {
        return;
    }
    IHS_HostInfo *data = calloc(1, sizeof(IHS_HostInfo));
    *data = *host;
    app_ui_push_fragment(fragment->app->ui, &connection_fragment_class, data);
}

static void launcher_quit(lv_event_t *e) {
    app_quit(lv_event_get_user_data(e));
}

static void hosts_update(launcher_fragment *fragment) {
    const IHS_HostInfo *host = get_selected_host(fragment);
    app_settings_t *settings = fragment->app->settings;
    if (host != NULL) {
        launch_option_set_text(fragment->selected_host, host->hostname, "Selected computer. Press OK to change it");
        // The bitrate setting applies to this computer
        settings->selected_host_id = host->clientId;
        snprintf(settings->selected_host_name, sizeof(settings->selected_host_name), "%s", host->hostname);
    } else {
        launch_option_set_text(fragment->selected_host, "Select computer...", "Connect to a PC on your network");
        settings->selected_host_id = 0;
        settings->selected_host_name[0] = '\0';
    }
}

static const IHS_HostInfo *get_selected_host(launcher_fragment *fragment) {
    host_manager_t *manager = fragment->app->host_manager;
    array_list_t *hosts = host_manager_get_hosts(manager);
    const IHS_HostInfo *host = NULL;
    for (int i = 0, j = array_list_size(hosts); i < j; i++) {
        const IHS_HostInfo *info = array_list_get(hosts, i);
        if (fragment->selected_host_id == info->clientId) {
            host = info;
            break;
        }
    }
    return host;
}

static void launch_option_focus_cb(lv_event_t *e) {
    lv_obj_t *action = lv_event_get_current_target(e);
    lv_obj_t *column = lv_obj_get_child(action, 0);
    lv_obj_t *mark = lv_obj_get_child(action, 1);
    if (column == NULL) {
        return;
    }
    bool highlighted = lv_obj_has_state(action, LV_STATE_FOCUSED) || lv_obj_has_state(action, LV_STATE_PRESSED);
    if (lv_event_get_code(e) == LV_EVENT_DEFOCUSED) {
        highlighted = false;
    }
    lv_obj_set_style_text_color(lv_obj_get_child(column, 0),
                                highlighted ? lv_color_white() : lv_color_hex(APP_COLOR_ACCENT), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(column, 2),
                                highlighted ? lv_color_hex(0xe3eefb) : lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    if (mark != NULL) {
        launch_option_paint_mark(mark, highlighted ? lv_color_white() : lv_color_hex(APP_COLOR_TEXT_MUTED));
    }
}
