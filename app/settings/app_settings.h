#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "array_list.h"

typedef struct os_info_t os_info_t;

typedef struct app_settings_t {
    bool enable_input;
    bool relmouse;
    /** The pointer references to modules */
    const char *audio_driver;
    /** The pointer references to modules */
    const char *video_driver;
    array_list_t modules;
    uint64_t selected_client_id;
    /** Bitrate asked of Steam in kbit/s: a fixed value, -1 (Steam decides) or -2 (adaptive). Applies to the next stream. */
    int bitrate_kbps;
    /** Keep decoding after a lost video frame (the picture may smear) instead of freezing until the next keyframe. */
    bool keep_playing_after_loss;
} app_settings_t;

void app_settings_init(app_settings_t *settings, const os_info_t *os_info);

void app_settings_deinit(app_settings_t *settings);

/** Is this bitrate something the stream can be asked for? */
bool app_settings_bitrate_valid(int kbps);

/** Write the streaming settings (input, pointer, bitrate, keep playing) where they are read from at the next start. */
void app_settings_save_streaming(const app_settings_t *settings);
