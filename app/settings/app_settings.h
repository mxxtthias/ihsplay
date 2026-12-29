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
    /** The computer the next stream goes to (picked in the launcher): what the bitrate setting applies to. 0 = none. */
    uint64_t selected_host_id;
    char selected_host_name[64];
    /** Bitrates chosen for one particular computer. Computers that are not here use bitrate_kbps. */
    struct {
        uint64_t host_id;
        int kbps;
    } host_bitrates[16];
    int host_bitrate_count;
    /** Keep decoding after a lost video frame (the picture may smear) instead of freezing until the next keyframe. */
    bool keep_playing_after_loss;
    /** Hand video frames over in step with the TV's refreshes: smoother motion for about one frame of delay. */
    bool smooth_video;
    /** Largest picture asked of the host: 720 or 1080 lines (the width follows at 16:9). */
    int max_height;
    /** Frames per second asked of the host: 30 or 60. */
    int max_fps;
    /** 0: HEVC when this TV can decode it (sharper at the same bitrate), 1: H.264 only. */
    int codec_mode;
    /** Steam's quality preference: -1 automatic, 1 fast, 2 balanced, 3 beautiful. */
    int quality;
    /** Size of everything on screen in percent: 100, 108 or 115. It is read once when the app starts. */
    int ui_scale;
} app_settings_t;

void app_settings_init(app_settings_t *settings, const os_info_t *os_info);

void app_settings_deinit(app_settings_t *settings);

/** The bitrate for this computer: its own if one was chosen for it, else the general one. */
int app_settings_bitrate_for_host(const app_settings_t *settings, uint64_t host_id);

/** Remember a bitrate for this computer (host_id 0 sets the general one). Call app_settings_save_streaming after. */
void app_settings_set_bitrate_for_host(app_settings_t *settings, uint64_t host_id, int kbps);

/** Is this bitrate something the stream can be asked for? */
bool app_settings_bitrate_valid(int kbps);

/** Back to the defaults for everything that can be changed in Settings. Paired computers are not touched. */
void app_settings_reset_streaming(app_settings_t *settings);

/** Write the streaming settings (input, pointer, bitrate, keep playing) where they are read from at the next start. */
void app_settings_save_streaming(const app_settings_t *settings);
