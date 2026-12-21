#include "connection_fragment.h"

#include "backend/host_manager.h"

#include "lvgl/theme.h"
#include "ui/app_ui.h"
#include "ui/common/error_messages.h"
#include "ui/session/session.h"
#include "util/random.h"
#include "pin_fragment.h"
#include "conn_error_fragment.h"


typedef struct connection_fragment_t {
    lv_fragment_t base;
    app_t *app;
    IHS_HostInfo host;
    lv_obj_t *content;
    lv_obj_t *title;
} connection_fragment_t;

static void conn_ctor(lv_fragment_t *self, void *arg);

static lv_obj_t *conn_create_obj(lv_fragment_t *self, lv_obj_t *container);

static void conn_obj_created(lv_fragment_t *self, lv_obj_t *obj);

static void conn_obj_will_del(lv_fragment_t *self, lv_obj_t *obj);

static bool conn_event_cb(lv_fragment_t *self, int type, void *data);

static void session_started(const IHS_HostInfo *host, const IHS_SessionInfo *info, void *context);

static void session_start_failed(const IHS_HostInfo *host, IHS_StreamingResult result, void *context);

static void authorized(const IHS_HostInfo *host, uint64_t steam_id, void *context);

static void authorization_failed(const IHS_HostInfo *host, IHS_AuthorizationResult result, void *context);

static void open_authorization(connection_fragment_t *fragment, const IHS_HostInfo *info);

static void conn_show_page(connection_fragment_t *fragment, const lv_fragment_class_t *cls, void *data);

const lv_fragment_class_t connection_fragment_class = {
        .constructor_cb = conn_ctor,
        .create_obj_cb = conn_create_obj,
        .obj_created_cb = conn_obj_created,
        .obj_will_delete_cb = conn_obj_will_del,
        .event_cb = conn_event_cb,
        .instance_size = sizeof(connection_fragment_t)
};

static const host_manager_listener_t conn_host_listener = {
        .session_started = session_started,
        .session_start_failed = session_start_failed,
        .authorized = authorized,
        .authorization_failed = authorization_failed,
};

static void conn_ctor(lv_fragment_t *self, void *arg) {
    connection_fragment_t *fragment = (connection_fragment_t *) self;
    app_ui_fragment_args_t *args = arg;
    fragment->app = args->app;
    fragment->host = (*(IHS_HostInfo *) args->data);
    free(args->data);
}

static lv_obj_t *conn_create_obj(lv_fragment_t *self, lv_obj_t *container) {
    connection_fragment_t *fragment = (connection_fragment_t *) self;
    lv_obj_t *win = app_lv_win_create(container);
    fragment->title = lv_win_add_title(win, "Connecting");
    fragment->content = lv_win_get_content(win);
    return win;
}

static void conn_obj_created(lv_fragment_t *self, lv_obj_t *obj) {
    connection_fragment_t *fragment = (connection_fragment_t *) self;
    host_manager_t *hosts_manager = fragment->app->host_manager;
    host_manager_register_listener(hosts_manager, &conn_host_listener, fragment);
    host_manager_session_request(hosts_manager, &fragment->host);
}

static void conn_obj_will_del(lv_fragment_t *self, lv_obj_t *obj) {
    connection_fragment_t *fragment = (connection_fragment_t *) self;
    host_manager_t *hosts_manager = fragment->app->host_manager;
    host_manager_unregister_listener(hosts_manager, &conn_host_listener);
}

typedef struct retry_data_t {
    app_t *app;
    lv_fragment_t *fragment;
    IHS_HostInfo host;
} retry_data_t;

/* Runs after the click that asked for it: the old page (and the button that was clicked) is deleted here, which is
 * not safe to do from inside that button's own event. */
static void retry_async_cb(void *arg) {
    retry_data_t *data = arg;
    IHS_HostInfo *host = calloc(1, sizeof(IHS_HostInfo));
    *host = data->host;
    app_ui_push_fragment(data->app->ui, &connection_fragment_class, host);
    app_ui_remove_fragment(data->app->ui, data->fragment);
    free(data);
}

void connection_fragment_cancel(lv_fragment_t *self) {
    connection_fragment_t *fragment = (connection_fragment_t *) self;
    app_ui_pop_top_fragment(fragment->app->ui);
}

/* Back leaves the page at any point: while connecting (stops waiting), on a PIN screen or on an error. */
static bool conn_event_cb(lv_fragment_t *self, int type, void *data) {
    (void) data;
    if (type == APP_UI_NAV_BACK) {
        connection_fragment_cancel(self);
        return true;
    }
    return false;
}

void connection_fragment_retry(lv_fragment_t *self) {
    connection_fragment_t *fragment = (connection_fragment_t *) self;
    retry_data_t *data = calloc(1, sizeof(retry_data_t));
    data->app = fragment->app;
    data->fragment = self;
    data->host = fragment->host;
    lv_async_call(retry_async_cb, data);
}

void connection_fragment_set_title(lv_fragment_t *self, const char *title) {
    connection_fragment_t *fragment = (connection_fragment_t *) self;
    lv_label_set_text(fragment->title, title);
}

static void session_started(const IHS_HostInfo *host, const IHS_SessionInfo *info, void *context) {
    connection_fragment_t *fragment = (connection_fragment_t *) context;
    session_fragment_args_t args = {
            .host = *host,
            .session = *info,
    };
    app_ui_push_fragment(fragment->app->ui, &session_fragment_class, &args);
    app_ui_remove_fragment(fragment->app->ui, (lv_fragment_t *) fragment);
}

static void session_start_failed(const IHS_HostInfo *host, IHS_StreamingResult result, void *context) {
    connection_fragment_t *fragment = (connection_fragment_t *) context;
    if (result == IHS_StreamingUnauthorized) {
        open_authorization(fragment, host);
    } else {
        conn_error_fragment_data data = {
                .message = streaming_result_str(result),
                .hint = streaming_result_hint(result),
        };
        conn_show_page(fragment, &conn_error_fragment_class, &data);
    }
}

static void authorized(const IHS_HostInfo *host, uint64_t steam_id, void *context) {
    (void) host;
    (void) steam_id;
    connection_fragment_t *fragment = (connection_fragment_t *) context;
    // TODO Hide authorization UI
    // TODO Performance test?
    host_manager_t *hosts_manager = fragment->app->host_manager;
    host_manager_session_request(hosts_manager, &fragment->host);
}

static void authorization_failed(const IHS_HostInfo *host, IHS_AuthorizationResult result, void *context) {
    (void) host;
    connection_fragment_t *fragment = (connection_fragment_t *) context;
    conn_error_fragment_data data = {
            .message = authorization_result_str(result),
            .hint = authorization_result_hint(result),
    };
    conn_show_page(fragment, &conn_error_fragment_class, &data);
}

static void open_authorization(connection_fragment_t *fragment, const IHS_HostInfo *info) {
    char pin[8];
    random_pin(pin);
    host_manager_authorization_request(fragment->app->host_manager, info, pin);
    conn_show_page(fragment, &pin_fragment_class, pin);
}

static void conn_show_page(connection_fragment_t *fragment, const lv_fragment_class_t *cls, void *data) {
    lv_fragment_t *pin_fragment = app_ui_create_fragment(fragment->app->ui, cls, data);
    lv_fragment_manager_replace(fragment->base.child_manager, pin_fragment, &fragment->content);
    lv_obj_set_size(pin_fragment->obj, LV_PCT(100), LV_PCT(100));
}