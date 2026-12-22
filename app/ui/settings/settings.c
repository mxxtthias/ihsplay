#include "settings.h"

#include "app.h"
#include "ui/launcher.h"
#include "lvgl/theme.h"
#include "lvgl/fonts/bootstrap-icons/symbols.h"
#include "lvgl/ext/lv_dir_focus.h"
#include "basic.h"
#include "panes.h"
#include "ui/app_ui.h"

/*
 * Settings, laid out like moonlight-tv: a column of categories on the left and the controls for the highlighted
 * category in a card on the right. Highlighting a category (UP/DOWN on the remote) shows its pane; RIGHT or OK moves
 * into the pane, and UP from its first row or Back returns to the category list. Back in the category list leaves
 * Settings. The panes themselves are fragments in the right-hand card.
 */

typedef struct settings_pane_entry_t {
    const char *icon;
    const char *name;
    const lv_fragment_class_t *cls;
} settings_pane_entry_t;

static const settings_pane_entry_t settings_panes[] = {
        {BS_SYMBOL_DISPLAY,                "Streaming", &settings_basic_fragment_class},
        {BS_SYMBOL_CONTROLLER,             "Input",     &settings_input_fragment_class},
        {BS_SYMBOL_TV,                     "Decoder",   &settings_decoder_fragment_class},
        {BS_SYMBOL_WINDOW_DESKTOP,         "Computers", &settings_computers_fragment_class},
        {BS_SYMBOL_GEAR_FILL,              "Interface", &settings_interface_fragment_class},
        {BS_SYMBOL_QUESTION_CIRCLE_FILL,   "About",     &settings_about_fragment_class},
};
#define SETTINGS_PANE_COUNT ((int) (sizeof(settings_panes) / sizeof(settings_panes[0])))

typedef struct settings_fragment {
    lv_fragment_t base;
    app_t *app;
    lv_obj_t *content;
    lv_obj_t *nav;
    lv_obj_t *detail;
    lv_obj_t *nav_items[SETTINGS_PANE_COUNT];
    lv_obj_t *nav_icons[SETTINGS_PANE_COUNT];
    lv_obj_t *btn_close;
    lv_fragment_t *pane;
    int active_pane;
    bool ready;
} settings_fragment;

static void constructor(lv_fragment_t *self, void *arg);

static void destructor(lv_fragment_t *self);

static lv_obj_t *create_obj(lv_fragment_t *self, lv_obj_t *container);

static void obj_created(lv_fragment_t *self, lv_obj_t *obj);

static void obj_will_delete(lv_fragment_t *self, lv_obj_t *obj);

static void obj_deleted(lv_fragment_t *self, lv_obj_t *obj);

static bool event_cb(lv_fragment_t *self, int code, void *data);

static void nav_item_cb(lv_event_t *e);

static void close_key_cb(lv_event_t *e);

static void update_nav_icons(settings_fragment *fragment);

static void show_pane(settings_fragment *fragment, int index);

static lv_obj_t *pane_first_focusable(settings_fragment *fragment);

static bool focus_in_detail(settings_fragment *fragment);

const lv_fragment_class_t settings_fragment_class = {
        .constructor_cb = constructor,
        .destructor_cb = destructor,
        .create_obj_cb = create_obj,
        .obj_created_cb = obj_created,
        .obj_will_delete_cb = obj_will_delete,
        .obj_deleted_cb = obj_deleted,
        .event_cb = event_cb,
        .instance_size = sizeof(settings_fragment),
};

static void constructor(lv_fragment_t *self, void *arg) {
    settings_fragment *fragment = (settings_fragment *) self;
    fragment->app = ((app_ui_fragment_args_t *) arg)->app;
    fragment->active_pane = -1;
    fragment->ready = false;
}

static void destructor(lv_fragment_t *self) {
    LV_UNUSED(self);
}

static int nav_index(settings_fragment *fragment, lv_obj_t *obj) {
    for (int i = 0; i < SETTINGS_PANE_COUNT; i++) {
        if (fragment->nav_items[i] == obj) {
            return i;
        }
    }
    return -1;
}

static void close_clicked_cb(lv_event_t *e);

static lv_obj_t *create_obj(lv_fragment_t *self, lv_obj_t *container) {
    settings_fragment *fragment = (settings_fragment *) self;
    lv_obj_t *win = app_lv_win_create(container);
    lv_win_add_title(win, "Settings");

    lv_obj_t *header = lv_win_get_header(win);
    lv_obj_t *btn_close = lv_btn_create(header);
    lv_obj_set_size(btn_close, LV_DPX(40), LV_DPX(40));
    lv_obj_set_style_radius(btn_close, LV_DPX(APP_RADIUS_BTN), 0);
    lv_obj_t *btn_close_icon = lv_label_create(btn_close);
    lv_obj_set_style_text_font(btn_close_icon, fragment->app->ui->iconfont.heading3, 0);
    lv_label_set_text_static(btn_close_icon, BS_SYMBOL_X_LG);
    lv_obj_center(btn_close_icon);
    lv_obj_add_event_cb(btn_close, close_clicked_cb, LV_EVENT_CLICKED, fragment);
    lv_obj_add_event_cb(btn_close, close_key_cb, LV_EVENT_KEY, fragment);
    fragment->btn_close = btn_close;

    lv_obj_t *content = lv_win_get_content(win);
    lv_obj_clear_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_layout(content, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_gap(content, LV_DPX(20), 0);
    fragment->content = content;

    lv_obj_t *nav = lv_obj_create(content);
    lv_obj_remove_style_all(nav);
    /* The list scrolls (and follows the focus) when the categories don't fit: with a bigger interface size, or with
     * more categories, they can be taller than the screen. The side padding leaves room for the focus glow. */
    lv_obj_add_flag(nav, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(nav, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(nav, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_pad_hor(nav, LV_DPX(8), 0);
    lv_obj_set_style_pad_ver(nav, LV_DPX(4), 0);
    lv_obj_set_size(nav, LV_DPX(256), LV_PCT(100));
    lv_obj_set_layout(nav, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(nav, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(nav, LV_DPX(10), 0);
    fragment->nav = nav;

    /* The detail card is created before the category buttons so it is ready as soon as the first one takes focus. */
    lv_obj_t *detail = lv_obj_create(content);
    lv_obj_remove_style_all(detail);
    lv_obj_clear_flag(detail, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_height(detail, LV_PCT(100));
    lv_obj_set_flex_grow(detail, 1);
    lv_obj_set_style_bg_color(detail, lv_color_hex(APP_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_opa(detail, LV_OPA_90, 0);
    lv_obj_set_style_radius(detail, LV_DPX(APP_RADIUS_CARD), 0);
    lv_obj_set_style_border_width(detail, LV_DPX(1), 0);
    lv_obj_set_style_border_color(detail, lv_color_white(), 0);
    lv_obj_set_style_border_opa(detail, LV_OPA_10, 0);
    fragment->detail = detail;

    for (int i = 0; i < SETTINGS_PANE_COUNT; i++) {
        lv_obj_t *btn = lv_btn_create(nav);
        lv_obj_set_width(btn, LV_PCT(100));
        lv_obj_set_height(btn, LV_DPX(52));
        lv_obj_set_style_radius(btn, LV_DPX(APP_RADIUS_BTN), 0);
        lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_gap(btn, LV_DPX(12), 0);
        lv_obj_set_style_pad_ver(btn, LV_DPX(10), 0);
        /* Unselected rows stay quiet; the selected one gets a lighter grey fill and a blue left-ish accent rim. */
        lv_obj_set_style_bg_opa(btn, LV_OPA_30, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(APP_COLOR_BUTTON), LV_STATE_CHECKED);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_STATE_CHECKED);
        lv_obj_set_style_border_color(btn, lv_color_hex(APP_COLOR_FOCUS), LV_STATE_CHECKED);
        lv_obj_set_style_border_opa(btn, LV_OPA_80, LV_STATE_CHECKED);
        lv_obj_set_style_bg_color(btn, lv_color_hex(APP_COLOR_FOCUS), LV_STATE_CHECKED | LV_STATE_FOCUS_KEY);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_STATE_CHECKED | LV_STATE_FOCUS_KEY);
        lv_obj_set_style_border_color(btn, lv_color_white(), LV_STATE_CHECKED | LV_STATE_FOCUS_KEY);
        lv_obj_set_style_border_opa(btn, LV_OPA_20, LV_STATE_CHECKED | LV_STATE_FOCUS_KEY);

        lv_obj_t *icon = lv_label_create(btn);
        lv_obj_set_style_text_font(icon, fragment->app->ui->iconfont.heading3, 0);
        lv_obj_set_style_text_color(icon, lv_color_hex(APP_COLOR_ACCENT), 0);
        lv_label_set_text_static(icon, settings_panes[i].icon);
        fragment->nav_icons[i] = icon;

        lv_obj_t *label = lv_label_create(btn);
        lv_obj_set_style_text_font(label, fragment->app->ui->font.heading3, 0);
        lv_obj_set_style_text_color(label, lv_color_hex(APP_COLOR_TEXT), 0);
        lv_label_set_text_static(label, settings_panes[i].name);

        fragment->nav_items[i] = btn;
        lv_obj_add_event_cb(btn, nav_item_cb, LV_EVENT_FOCUSED, fragment);
        lv_obj_add_event_cb(btn, nav_item_cb, LV_EVENT_DEFOCUSED, fragment);
        lv_obj_add_event_cb(btn, nav_item_cb, LV_EVENT_CLICKED, fragment);
        lv_obj_add_event_cb(btn, nav_item_cb, LV_EVENT_KEY, fragment);
    }
    return win;
}

static void obj_created(lv_fragment_t *self, lv_obj_t *obj) {
    LV_UNUSED(obj);
    settings_fragment *fragment = (settings_fragment *) self;
    fragment->ready = true;
    show_pane(fragment, 0);
    lv_group_t *group = lv_group_get_default();
    if (group != NULL && fragment->nav_items[0] != NULL) {
        lv_group_focus_obj(fragment->nav_items[0]);
    }
}

static void obj_will_delete(lv_fragment_t *self, lv_obj_t *obj) {
    LV_UNUSED(obj);
    settings_fragment *fragment = (settings_fragment *) self;
    fragment->ready = false;
    fragment->pane = NULL;
    for (int i = 0; i < SETTINGS_PANE_COUNT; i++) {
        fragment->nav_items[i] = NULL;
        fragment->nav_icons[i] = NULL;
    }
    fragment->btn_close = NULL;
    fragment->nav = NULL;
    fragment->detail = NULL;
}

static void obj_deleted(lv_fragment_t *self, lv_obj_t *obj) {
    LV_UNUSED(obj);
    LV_UNUSED(self);
}

static lv_obj_t *find_first_focusable(lv_obj_t *root) {
    if (root == NULL) {
        return NULL;
    }
    uint32_t count = lv_obj_get_child_cnt(root);
    for (uint32_t i = 0; i < count; i++) {
        lv_obj_t *child = lv_obj_get_child(root, (int32_t) i);
        if (child == NULL) {
            continue;
        }
        if (lv_obj_get_group(child) != NULL) {
            return child;
        }
        lv_obj_t *nested = find_first_focusable(child);
        if (nested != NULL) {
            return nested;
        }
    }
    return NULL;
}

static void bind_left_focus(lv_obj_t *root, lv_obj_t *nav_item) {
    if (root == NULL || nav_item == NULL) {
        return;
    }
    uint32_t count = lv_obj_get_child_cnt(root);
    for (uint32_t i = 0; i < count; i++) {
        lv_obj_t *child = lv_obj_get_child(root, (int32_t) i);
        if (child == NULL) {
            continue;
        }
        if (lv_obj_get_group(child) != NULL) {
            lv_obj_set_dir_focus_obj(child, LV_DIR_LEFT, nav_item);
        }
        bind_left_focus(child, nav_item);
    }
}

static lv_obj_t *pane_first_focusable(settings_fragment *fragment) {
    lv_fragment_t *pane = fragment->pane;
    if (pane == NULL || pane->obj == NULL) {
        return NULL;
    }
    return find_first_focusable(pane->obj);
}

static void show_pane(settings_fragment *fragment, int index) {
    if (!fragment->ready || fragment->detail == NULL || index < 0 || index >= SETTINGS_PANE_COUNT) {
        return;
    }
    if (fragment->active_pane == index) {
        return;
    }
    fragment->active_pane = index;
    for (int i = 0; i < SETTINGS_PANE_COUNT; i++) {
        if (fragment->nav_items[i] == NULL) {
            continue;
        }
        if (i == index) {
            lv_obj_add_state(fragment->nav_items[i], LV_STATE_CHECKED);
        } else {
            lv_obj_clear_state(fragment->nav_items[i], LV_STATE_CHECKED);
        }
    }
    update_nav_icons(fragment);
    lv_fragment_t *pane = lv_fragment_create(settings_panes[index].cls, fragment->app);
    fragment->pane = pane;
    lv_fragment_manager_replace(fragment->base.child_manager, pane, &fragment->detail);
    lv_obj_t *first = pane_first_focusable(fragment);
    if (first != NULL && fragment->nav_items[index] != NULL) {
        // UP from the first row (or LEFT from non-toggle controls) returns smoothly to the active category.
        lv_obj_set_dir_focus_obj(first, LV_DIR_TOP, fragment->nav_items[index]);
        bind_left_focus(pane->obj, fragment->nav_items[index]);
    }
}

static void focus_pane_first(settings_fragment *fragment) {
    lv_obj_t *first = pane_first_focusable(fragment);
    if (first == NULL) {
        return;
    }
    lv_group_t *group = lv_obj_get_group(first);
    if (group != NULL) {
        lv_group_focus_obj(first);
    }
}

/* Category icons are light blue normally but turn white while their row is the active/selected one, so they
 * stay readable on the blue highlight. */
static void update_nav_icons(settings_fragment *fragment) {
    for (int i = 0; i < SETTINGS_PANE_COUNT; i++) {
        lv_obj_t *item = fragment->nav_items[i];
        lv_obj_t *icon = fragment->nav_icons[i];
        if (item == NULL || icon == NULL) {
            continue;
        }
        bool highlighted = lv_obj_has_state(item, LV_STATE_CHECKED) || lv_obj_has_state(item, LV_STATE_FOCUSED) ||
                           lv_obj_has_state(item, LV_STATE_PRESSED);
        lv_obj_set_style_text_color(icon, highlighted ? lv_color_white() : lv_color_hex(APP_COLOR_ACCENT), 0);
    }
}

static void nav_item_cb(lv_event_t *e) {
    settings_fragment *fragment = lv_event_get_user_data(e);
    lv_obj_t *target = lv_event_get_target(e);
    int index = nav_index(fragment, target);
    if (index < 0) {
        return;
    }
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_FOCUSED) {
        show_pane(fragment, index);
        update_nav_icons(fragment);
    } else if (code == LV_EVENT_DEFOCUSED) {
        update_nav_icons(fragment);
    } else if (code == LV_EVENT_CLICKED) {
        show_pane(fragment, index);
        focus_pane_first(fragment);
    } else if (code == LV_EVENT_KEY) {
        uint32_t key = lv_event_get_key(e);
        switch (key) {
            case LV_KEY_UP:
                /* No wrap-around: UP from the first category reaches the X button at the top. */
                if (index > 0) {
                    lv_group_focus_obj(fragment->nav_items[index - 1]);
                } else if (fragment->btn_close != NULL) {
                    lv_group_focus_obj(fragment->btn_close);
                }
                break;
            case LV_KEY_DOWN:
                if (index < SETTINGS_PANE_COUNT - 1) {
                    lv_group_focus_obj(fragment->nav_items[index + 1]);
                }
                break;
            case LV_KEY_RIGHT:
                focus_pane_first(fragment);
                break;
            default:
                break;
        }
    }
}

/* X button: DOWN goes back to the category list; OK/click closes (handled by the CLICKED callback). */
static void close_key_cb(lv_event_t *e) {
    settings_fragment *fragment = lv_event_get_user_data(e);
    if (lv_event_get_key(e) != LV_KEY_DOWN) {
        return;
    }
    int target = fragment->active_pane >= 0 ? fragment->active_pane : 0;
    if (fragment->nav_items[target] != NULL) {
        lv_group_focus_obj(fragment->nav_items[target]);
    }
}

static bool focus_in_detail(settings_fragment *fragment) {
    lv_group_t *group = lv_group_get_default();
    lv_obj_t *focused = group != NULL ? lv_group_get_focused(group) : NULL;
    while (focused != NULL) {
        if (focused == fragment->detail) {
            return true;
        }
        focused = lv_obj_get_parent(focused);
    }
    return false;
}

static void close_clicked_cb(lv_event_t *e) {
    settings_fragment *fragment = lv_event_get_user_data(e);
    app_ui_pop_top_fragment(fragment->app->ui);
}

static bool event_cb(lv_fragment_t *self, int code, void *data) {
    (void) data;
    settings_fragment *fragment = (settings_fragment *) self;
    if (code == APP_UI_NAV_BACK) {
        if (focus_in_detail(fragment) && fragment->active_pane >= 0 &&
            fragment->nav_items[fragment->active_pane] != NULL) {
            // First Back returns to the category list; a second Back (or Back from the list) leaves Settings.
            lv_group_focus_obj(fragment->nav_items[fragment->active_pane]);
            return true;
        }
        app_ui_pop_top_fragment(fragment->app->ui);
        return true;
    }
    return false;
}
