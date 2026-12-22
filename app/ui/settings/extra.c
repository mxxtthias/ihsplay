#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "panes.h"

#include "app.h"
#include "array_list.h"
#include "backend/host_manager.h"
#include "lvgl/ext/lv_dir_focus.h"
#include "lvgl/ext/msgbox_ext.h"
#include "lvgl/theme.h"
#include "settings/app_settings.h"
#include "ui/app_ui.h"
#include "widgets.h"

/*
 * Two more settings panes next to the category list:
 *  - Computers: the computers this TV is paired with, and a way to forget one (it asks for a new PIN afterwards).
 *  - Interface: the size of everything on screen (read when the app starts).
 * Navigation is the same as the other panes: UP/DOWN between rows, LEFT back to the category list, OK to act.
 */

#define MAX_COMPUTERS 16

typedef struct extra_list_t {
    lv_obj_t *rows[MAX_COMPUTERS];
    int count;
} extra_list_t;

static lv_obj_t *extra_list_create(lv_obj_t *container, lv_event_cb_t key_cb, lv_event_cb_t click_cb, void *user_data,
                                   const app_ui_t *ui, const char *title_text) {
    lv_obj_t *list = lv_obj_create(container);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, LV_PCT(100), LV_PCT(100));
    lv_obj_set_layout(list, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_ver(list, LV_DPX(16), 0);
    lv_obj_set_style_pad_hor(list, LV_DPX(24), 0);
    lv_obj_set_style_pad_row(list, LV_DPX(12), 0);
    lv_obj_add_event_cb(list, key_cb, LV_EVENT_KEY, user_data);
    lv_obj_add_event_cb(list, click_cb, LV_EVENT_CLICKED, user_data);

    lv_obj_t *title = lv_label_create(list);
    lv_obj_set_style_text_font(title, ui->font.heading3, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(APP_COLOR_ACCENT), 0);
    lv_label_set_text_static(title, title_text);
    return list;
}

static void extra_note_create(lv_obj_t *list, const app_ui_t *ui, const char *text) {
    lv_obj_t *box = lv_obj_create(list);
    lv_obj_remove_style_all(box);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(box, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(box, lv_color_hex(APP_COLOR_BG_DEEP), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_50, 0);
    lv_obj_set_style_border_width(box, LV_DPX(1), 0);
    lv_obj_set_style_border_color(box, lv_color_white(), 0);
    lv_obj_set_style_border_opa(box, LV_OPA_10, 0);
    lv_obj_set_style_radius(box, LV_DPX(APP_RADIUS_TILE), 0);
    lv_obj_set_style_pad_all(box, LV_DPX(10), 0);
    lv_obj_t *label = lv_label_create(box);
    lv_obj_set_width(label, LV_PCT(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(label, ui->font.small, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(APP_COLOR_TEXT_MUTED), 0);
    lv_label_set_text(label, text);
}

/* UP/DOWN between the rows, LEFT back to the categories. rows may hold fewer entries than their capacity. */
static void extra_list_key(lv_obj_t *target, uint32_t key, lv_obj_t *const *rows, int count) {
    int index = -1;
    for (int i = 0; i < count; i++) {
        if (rows[i] == target) {
            index = i;
        }
    }
    if (index < 0) {
        return;
    }
    lv_group_t *group = lv_obj_get_group(target);
    switch (key) {
        case LV_KEY_UP:
            if (index == 0) {
                if (!lv_obj_focus_dir(target, LV_DIR_TOP) && group != NULL) {
                    lv_group_focus_prev(group);
                }
            } else if (group != NULL) {
                lv_group_focus_prev(group);
            }
            break;
        case LV_KEY_DOWN:
            if (index < count - 1 && group != NULL) {
                lv_group_focus_next(group);
            }
            break;
        case LV_KEY_LEFT:
            lv_obj_focus_dir(target, LV_DIR_LEFT);
            break;
        default:
            break;
    }
}

/* ------------------------------------------------------------------------------------------------ Computers */

typedef struct computers_fragment {
    lv_fragment_t base;
    app_t *app;
    extra_list_t list;
    uint64_t ids[MAX_COMPUTERS];
    char names[MAX_COMPUTERS][64];
    int pending; // row waiting for the answer of the "Forget?" dialog
} computers_fragment;

static void computers_ctor(lv_fragment_t *self, void *arg) {
    ((computers_fragment *) self)->app = arg;
}

static void computers_forget_answer_cb(lv_event_t *e) {
    computers_fragment *fragment = lv_event_get_user_data(e);
    lv_obj_t *msgbox = lv_event_get_current_target(e);
    if (lv_msgbox_get_active_btn(msgbox) == 0 && fragment->pending >= 0 && fragment->pending < fragment->list.count) {
        int index = fragment->pending;
        host_manager_forget(fragment->app->host_manager, fragment->ids[index]);
        // The row stays where it is (so focus doesn't jump) and shows that it is done
        settings_kv_row_set_value(fragment->list.rows[index], "Forgotten");
        lv_obj_add_state(fragment->list.rows[index], LV_STATE_DISABLED);
    }
    fragment->pending = -1;
    lv_msgbox_close_async(msgbox);
}

static void computers_row_clicked(lv_event_t *e) {
    computers_fragment *fragment = lv_event_get_user_data(e);
    lv_obj_t *target = lv_event_get_target(e);
    for (int i = 0; i < fragment->list.count; i++) {
        if (fragment->list.rows[i] != target || lv_obj_has_state(target, LV_STATE_DISABLED)) {
            continue;
        }
        fragment->pending = i;
        char title[128];
        snprintf(title, sizeof(title), "Forget %s?", fragment->names[i]);
        static const char *btn_txts[] = {"Forget", "Cancel", ""};
        lv_obj_t *mbox = lv_msgbox_create(NULL, title, "This TV will ask for a new PIN the next time you stream from "
                                                       "this computer.", btn_txts, false);
        msgbox_fix_sizes(mbox, btn_txts);
        lv_obj_add_event_cb(mbox, computers_forget_answer_cb, LV_EVENT_VALUE_CHANGED, fragment);
        lv_obj_center(mbox);
        return;
    }
}

static void computers_list_key(lv_event_t *e) {
    computers_fragment *fragment = lv_event_get_user_data(e);
    extra_list_key(lv_event_get_target(e), lv_event_get_key(e), fragment->list.rows, fragment->list.count);
}

static bool computers_is_online(computers_fragment *fragment, uint64_t client_id) {
    array_list_t *hosts = host_manager_get_hosts(fragment->app->host_manager);
    for (int i = 0, j = array_list_size(hosts); i < j; i++) {
        const IHS_HostInfo *host = array_list_get(hosts, i);
        if (host->clientId == client_id) {
            return true;
        }
    }
    return false;
}

static lv_obj_t *computers_create_obj(lv_fragment_t *self, lv_obj_t *container) {
    computers_fragment *fragment = (computers_fragment *) self;
    fragment->pending = -1;
    lv_obj_t *list = extra_list_create(container, computers_list_key, computers_row_clicked, fragment,
                                       fragment->app->ui, "Computers");
    host_manager_t *manager = fragment->app->host_manager;
    int paired = host_manager_paired_count(manager);
    for (int i = 0; i < paired && fragment->list.count < MAX_COMPUTERS; i++) {
        uint64_t id;
        char name[64];
        if (!host_manager_paired_get(manager, i, &id, name, sizeof(name))) {
            continue;
        }
        int slot = fragment->list.count;
        fragment->ids[slot] = id;
        if (name[0] == '\0') {
            snprintf(name, sizeof(name), "Computer %llx", (unsigned long long) id);
        }
        snprintf(fragment->names[slot], sizeof(fragment->names[slot]), "%s", name);
        char row_title[128];
        snprintf(row_title, sizeof(row_title), computers_is_online(fragment, id) ? "%s  (online)" : "%s", name);
        fragment->list.rows[slot] = settings_kv_row_create(list, row_title, "Forget");
        fragment->list.count++;
    }
    if (fragment->list.count == 0) {
        settings_info_row_create(list, "Paired computers", "None yet");
    }
    extra_note_create(list, fragment->app->ui, "Computers you paired with a PIN. Forgetting one removes its key from this "
                                               "TV; use it to fix a pairing that stopped working, or to hand the TV on.");
    return list;
}

const lv_fragment_class_t settings_computers_fragment_class = {
        .constructor_cb = computers_ctor,
        .create_obj_cb = computers_create_obj,
        .instance_size = sizeof(computers_fragment),
};

/* ------------------------------------------------------------------------------------------------ Interface */

typedef struct interface_fragment {
    lv_fragment_t base;
    app_t *app;
    extra_list_t list;
} interface_fragment;

static const struct {
    int percent;
    const char *name;
} ui_scales[] = {{100, "Normal"}, {108, "Large"}, {115, "Extra large"}};
#define UI_SCALE_COUNT ((int) (sizeof(ui_scales) / sizeof(ui_scales[0])))

static void interface_ctor(lv_fragment_t *self, void *arg) {
    ((interface_fragment *) self)->app = arg;
}

static int ui_scale_index(int percent) {
    for (int i = 0; i < UI_SCALE_COUNT; i++) {
        if (ui_scales[i].percent == percent) {
            return i;
        }
    }
    return 0;
}

static void interface_update(interface_fragment *fragment) {
    settings_kv_row_set_value(fragment->list.rows[0], ui_scales[ui_scale_index(fragment->app->settings->ui_scale)].name);
}

static void interface_row_clicked(lv_event_t *e) {
    interface_fragment *fragment = lv_event_get_user_data(e);
    if (lv_event_get_target(e) != fragment->list.rows[0]) {
        return;
    }
    app_settings_t *settings = fragment->app->settings;
    settings->ui_scale = ui_scales[(ui_scale_index(settings->ui_scale) + 1) % UI_SCALE_COUNT].percent;
    app_settings_save_streaming(settings);
    interface_update(fragment);
}

static void interface_list_key(lv_event_t *e) {
    interface_fragment *fragment = lv_event_get_user_data(e);
    extra_list_key(lv_event_get_target(e), lv_event_get_key(e), fragment->list.rows, fragment->list.count);
}

static lv_obj_t *interface_create_obj(lv_fragment_t *self, lv_obj_t *container) {
    interface_fragment *fragment = (interface_fragment *) self;
    lv_obj_t *list = extra_list_create(container, interface_list_key, interface_row_clicked, fragment,
                                       fragment->app->ui, "Interface");
    fragment->list.rows[0] = settings_kv_row_create(list, "Interface size", "");
    fragment->list.count = 1;
    interface_update(fragment);
    extra_note_create(list, fragment->app->ui, "Makes the text and everything on screen bigger, which helps when the TV "
                                               "is far away. It takes effect the next time the app starts.");
    return list;
}

const lv_fragment_class_t settings_interface_fragment_class = {
        .constructor_cb = interface_ctor,
        .create_obj_cb = interface_create_obj,
        .instance_size = sizeof(interface_fragment),
};
