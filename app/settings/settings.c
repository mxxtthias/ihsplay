#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_settings.h"
#include "config.h"

#include "ss4s_modules.h"

#include "array_list.h"
#include "os_info.h"
#include "logging.h"
#include "util/applog.h"

#ifndef STREAM_BITRATE_KBPS
#define STREAM_BITRATE_KBPS 12000
#endif

#ifndef STREAM_KEEP_PLAYING_AFTER_LOSS
#define STREAM_KEEP_PLAYING_AFTER_LOSS 1
#endif

#define STREAMING_CONF_FILE "streaming.conf"

/* Version of the settings file. Version 1 added the picture and size settings; older files only lack those lines, which
 * then keep their defaults, so nothing has to be converted. Bump this when a line changes meaning. */
#define STREAMING_CONF_VERSION 1

int app_settings_bitrate_for_host(const app_settings_t *settings, uint64_t host_id) {
    if (host_id != 0) {
        for (int i = 0; i < settings->host_bitrate_count; i++) {
            if (settings->host_bitrates[i].host_id == host_id) {
                return settings->host_bitrates[i].kbps;
            }
        }
    }
    return settings->bitrate_kbps;
}

void app_settings_set_bitrate_for_host(app_settings_t *settings, uint64_t host_id, int kbps) {
    if (host_id == 0) {
        settings->bitrate_kbps = kbps;
        return;
    }
    const int capacity = (int) (sizeof(settings->host_bitrates) / sizeof(settings->host_bitrates[0]));
    for (int i = 0; i < settings->host_bitrate_count; i++) {
        if (settings->host_bitrates[i].host_id == host_id) {
            settings->host_bitrates[i].kbps = kbps;
            return;
        }
    }
    if (settings->host_bitrate_count == capacity) {
        // Full: the oldest entry makes room
        memmove(&settings->host_bitrates[0], &settings->host_bitrates[1],
                (capacity - 1) * sizeof(settings->host_bitrates[0]));
        settings->host_bitrate_count--;
    }
    settings->host_bitrates[settings->host_bitrate_count].host_id = host_id;
    settings->host_bitrates[settings->host_bitrate_count].kbps = kbps;
    settings->host_bitrate_count++;
}

bool app_settings_bitrate_valid(int kbps) {
    return kbps == -1 || kbps == -2 || (kbps >= 1000 && kbps <= 100000);
}

void app_settings_reset_streaming(app_settings_t *settings) {
    settings->enable_input = true;
#if IHSPLAY_TARGET_WEBOS
    settings->relmouse = false;
#else
    settings->relmouse = true;
#endif
    settings->bitrate_kbps = STREAM_BITRATE_KBPS;
    settings->host_bitrate_count = 0;
    settings->keep_playing_after_loss = STREAM_KEEP_PLAYING_AFTER_LOSS != 0;
    settings->smooth_video = false;
    settings->max_height = 1080;
    settings->max_fps = 60;
    settings->codec_mode = 0;
    settings->quality = 2;
    settings->ui_scale = 100;
}

/* Lines: "settings_version=<n>", "host_bitrate=<host id>:<n>" (one per computer with its own bitrate), "bitrate_kbps=<n>", "keep_playing=<0|1>", "enable_input=<0|1>" and "relmouse=<0|1>".
 * What is missing or isn't valid keeps its default. */
static void streaming_load(app_settings_t *settings) {
    char path[1024] = "";
    FILE *file = app_data_fopen(STREAMING_CONF_FILE, "r", path, sizeof(path));
    if (file == NULL) {
        return;
    }
    char line[128];
    while (fgets(line, sizeof(line), file) != NULL) {
        int value;
        unsigned long long host_id;
        if (sscanf(line, "host_bitrate=%llu:%d", &host_id, &value) == 2) {
            if (app_settings_bitrate_valid(value)) {
                app_settings_set_bitrate_for_host(settings, (uint64_t) host_id, value);
            }
        } else if (sscanf(line, "bitrate_kbps=%d", &value) == 1) {
            if (app_settings_bitrate_valid(value)) {
                settings->bitrate_kbps = value;
            }
        } else if (sscanf(line, "smooth_video=%d", &value) == 1) {
            settings->smooth_video = value != 0;
        } else if (sscanf(line, "keep_playing=%d", &value) == 1) {
            settings->keep_playing_after_loss = value != 0;
        } else if (sscanf(line, "enable_input=%d", &value) == 1) {
            settings->enable_input = value != 0;
        } else if (sscanf(line, "relmouse=%d", &value) == 1) {
            settings->relmouse = value != 0;
        } else if (sscanf(line, "max_height=%d", &value) == 1) {
            if (value == 720 || value == 1080) {
                settings->max_height = value;
            }
        } else if (sscanf(line, "max_fps=%d", &value) == 1) {
            if (value == 30 || value == 60) {
                settings->max_fps = value;
            }
        } else if (sscanf(line, "codec=%d", &value) == 1) {
            if (value == 0 || value == 1) {
                settings->codec_mode = value;
            }
        } else if (sscanf(line, "quality=%d", &value) == 1) {
            if (value == -1 || (value >= 1 && value <= 3)) {
                settings->quality = value;
            }
        } else if (sscanf(line, "ui_scale=%d", &value) == 1) {
            if (value == 100 || value == 108 || value == 115) {
                settings->ui_scale = value;
            }
        }
    }
    fclose(file);
    commons_log_info("Settings", "Loaded the streaming settings from %s", path);
}

void app_settings_save_streaming(const app_settings_t *settings) {
    char path[1024] = "";
    FILE *file = app_data_fopen(STREAMING_CONF_FILE, "w", path, sizeof(path));
    if (file == NULL) {
        commons_log_error("Settings", "Can't save %s in any of the places tried", STREAMING_CONF_FILE);
        return;
    }
    fprintf(file, "settings_version=%d\n", STREAMING_CONF_VERSION);
    fprintf(file, "bitrate_kbps=%d\nkeep_playing=%d\nenable_input=%d\nrelmouse=%d\n",
            settings->bitrate_kbps, settings->keep_playing_after_loss ? 1 : 0,
            settings->enable_input ? 1 : 0, settings->relmouse ? 1 : 0);
    fprintf(file, "max_height=%d\nmax_fps=%d\ncodec=%d\nquality=%d\nui_scale=%d\n", settings->max_height,
            settings->max_fps, settings->codec_mode, settings->quality, settings->ui_scale);
    fprintf(file, "smooth_video=%d\n", settings->smooth_video ? 1 : 0);
    for (int i = 0; i < settings->host_bitrate_count; i++) {
        fprintf(file, "host_bitrate=%llu:%d\n", (unsigned long long) settings->host_bitrates[i].host_id,
                settings->host_bitrates[i].kbps);
    }
    fclose(file);
    commons_log_info("Settings", "Saved the streaming settings to %s", path);
}

void app_settings_init(app_settings_t *settings, const os_info_t *os_info) {
    memset(settings, 0, sizeof(app_settings_t));
    int errno;
    if ((errno = SS4S_ModulesList(&settings->modules, os_info)) != 0) {
        commons_log_error("SS4S", "Can't load modules list: %s", strerror(errno));
    }
    settings->enable_input = true;
#if IHSPLAY_TARGET_WEBOS
    /* Direct pointer is the Magic Remote default on webOS. */
    settings->relmouse = false;
#else
    settings->relmouse = true;
#endif
    settings->bitrate_kbps = STREAM_BITRATE_KBPS;
    settings->keep_playing_after_loss = STREAM_KEEP_PLAYING_AFTER_LOSS != 0;
    settings->smooth_video = false;
    settings->max_height = 1080;
    settings->max_fps = 60;
    settings->codec_mode = 0;
    settings->quality = 2;
    settings->ui_scale = 100;
    streaming_load(settings);

    SS4S_ModulePreferences preferences = {.audio_module = NULL, .video_module = NULL};
    SS4S_ModuleSelection selection = {.audio_module = NULL, .video_module = NULL};
    // TODO: check result
    SS4S_ModulesSelect(&settings->modules, &preferences, &selection, true);
    settings->video_driver = SS4S_ModuleInfoGetId(selection.video_module);
    settings->audio_driver = SS4S_ModuleInfoGetId(selection.audio_module);
}

void app_settings_deinit(app_settings_t *settings) {
    SS4S_ModulesListClear(&settings->modules);
}
