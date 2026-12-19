#pragma once

#include <stddef.h>

#include "ihslib.h"
#include "stream_media.h"

#include <SDL.h>

typedef struct app_t app_t;
typedef struct host_manager_t host_manager_t;

typedef struct stream_manager_t stream_manager_t;

typedef struct stream_manager_callbacks_t {
    void (*connected)(const IHS_SessionInfo *info, void *context);

    /**
     * @param requested The user (or the app) ended the session
     * @param timed_out The host went silent and ihslib gave up, which is what a dropped Wi-Fi looks like
     */
    void (*disconnected)(const IHS_SessionInfo *info, bool requested, bool timed_out, void *context);

    void (*overlay_progress)(int percentage, void *context);

    void (*overlay_progress_finished)(bool requested, void *context);
} stream_manager_listener_t;

stream_manager_t *stream_manager_create(app_t *app);

void stream_manager_destroy(stream_manager_t *manager);

void stream_manager_register_listener(stream_manager_t *manager, const stream_manager_listener_t *listener,
                                      void *context);

void stream_manager_unregister_listener(stream_manager_t *manager, const stream_manager_listener_t *listener);

bool stream_manager_start_session(stream_manager_t *manager, const IHS_SessionInfo *info);

IHS_Session *stream_manager_active_session(const stream_manager_t *manager);

void stream_manager_stop_active(stream_manager_t *manager);

/**
 * Check if an event should only be dispatched to stream manager. This method call should not change any state
 * @return true if the event should only be processed by this manager
 */
bool stream_manager_intercept_event(const stream_manager_t *manager, const SDL_Event *event);

void stream_manager_handle_event(stream_manager_t *manager, const SDL_Event *event);

void stream_manager_set_viewport_size(stream_manager_t *manager, int width, int height);

bool stream_manager_is_overlay_opened(const stream_manager_t *manager);

bool stream_manager_is_input_blocked(const stream_manager_t *manager);

/** Blocks (or unblocks) every input event for the host without closing the overlay. */
void stream_manager_set_input_blocked(stream_manager_t *manager, bool blocked);

/** True once Disconnect was requested for the active stream. */
bool stream_manager_is_disconnecting(const stream_manager_t *manager);

/** False briefly after opening the overlay so releasing the Back key/button that opened it won't close it at once. */
bool stream_manager_can_close_overlay(const stream_manager_t *manager);

void stream_manager_set_overlay_height(stream_manager_t *manager, int height);

bool stream_manager_set_overlay_opened(stream_manager_t *manager, bool opened);

void stream_manager_set_capture_size(stream_manager_t *manager, int width, int height);

bool stream_manager_is_active(const stream_manager_t *manager);

/** Copy the active media format (resolution, video codec, audio rate/channels) into info. */
bool stream_manager_get_info(const stream_manager_t *manager, stream_media_info_t *info);

typedef struct stream_manager_stats_t {
    bool valid;
    uint32_t fps;
    uint32_t kbps;
    uint32_t dropped;
    uint32_t lost;
    uint32_t fec_recovered;
    double rtt_ms;
    uint32_t rexmit;
    uint32_t gave_up;
} stream_manager_stats_t;

/** Latest STATS snapshot (fps, bitrate, losses, RTT) of the active or last stream. */
bool stream_manager_get_stats(const stream_manager_t *manager, stream_manager_stats_t *stats);

/** Format a short summary of the latest stats for display. Returns false if there are none yet. */
bool stream_manager_format_stats(const stream_manager_t *manager, char *out, size_t size);

/**
 * Puts "=== USER MARK n ===" and a snapshot of the stats in the log, and a short notice on the screen. For the user to
 * press (a coloured key of the TV remote) at the moment something freezes.
 */
void stream_manager_user_mark(stream_manager_t *manager);