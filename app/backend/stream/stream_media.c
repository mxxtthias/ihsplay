#include <stdlib.h>
#ifdef __WEBOS__
#include <dlfcn.h>
#endif
#include "stream_media.h"

#include "ss4s.h"
#include "stream_manager.h"
#include "stream_manager_internal.h"
#include "settings/app_settings.h"
#include "app.h"
#include "logging.h"
#include "util/video/sps/include/sps_util.h"

#include <opus_multistream.h>
#include <SDL2/SDL.h>

/* Aspect ratio difference (percent) that keeps the current NDL video plane instead of reloading it: the picture is
 * only slightly stretched (16:9 <-> 16:10 is about 10%) until the host goes back. Avoids the reload stutter when
 * the host switches between windowed games and the desktop. */
#define VIDEO_ASPECT_TOLERANCE_PERCENT 12
/* A larger aspect ratio change must hold this long before the pipeline is reloaded, so window flapping does not
 * reload it back and forth. */
#define VIDEO_SIZE_SETTLE_MS 1200

struct stream_media_session_t {
    stream_manager_t *manager;
    SDL_mutex *lock;
    SS4S_Player *player;
    SS4S_VideoCapabilities video_cap;

    SS4S_VideoInfo video_info;
    /* Guards the audio fields below. Audio callbacks run on the receive thread while stop can come from the
     * session teardown, so a submit must never touch a decoder or buffer that stop is freeing. */
    SDL_mutex *audio_lock;
    OpusMSDecoder *opus_decoder;
    size_t pcm_unit_size;
    int16_t *pcm_buffer;
    /* Samples per channel of the last good packet: the size a concealed (lost) frame should have. */
    int last_frame_size;

    int pcm_buffer_size;
    /* Counters for the periodic STATS log line, read from another thread */
    SDL_atomic_t video_frames, video_bytes, video_dropped, audio_packets, audio_lost_frames;
    bool nal_dump_logged;

    int viewport_width, viewport_height;
    int overlay_height;

    /* Pending video size waiting to settle (see VIDEO_SIZE_SETTLE_MS). Guarded by lock. */
    int pending_width, pending_height;
    Uint32 pending_since;
    /* Current audio stream format for the overlay (guarded by lock). */
    int audio_channels, audio_sample_rate;

    /* Held while the player is opened, closed or resized. playing is only true when it can be asked for its queue. */
    SDL_mutex *player_lock;
    bool playing;
    /* Number of frames waiting in the TV's player, or NULL if it can't tell */
    int (*queue_length)(int *length);
};

static int audio_start(IHS_Session *session, const IHS_StreamAudioConfig *config, void *context);

static void audio_stop(IHS_Session *session, void *context);

static void audio_lost(IHS_Session *session, uint32_t frames, void *context);

static int audio_submit(IHS_Session *session, IHS_Buffer *data, void *context);

static int video_start(IHS_Session *session, const IHS_StreamVideoConfig *config, void *context);

static void video_stop(IHS_Session *session, void *context);

static IHS_StreamVideoSubmitResult video_submit(IHS_Session *session, IHS_Buffer *data,
                                                IHS_StreamVideoFrameFlag flags, void *context);

static int video_set_capture_size(IHS_Session *session, int width, int height, void *context);

static int video_waiting(IHS_Session *session, void *context);

static void begin_player_change(stream_media_session_t *media_session);

static void end_player_change(stream_media_session_t *media_session);

static const IHS_StreamAudioCallbacks audio_callbacks = {
        .start = audio_start,
        .stop = audio_stop,
        .submit = audio_submit,
        .lost = audio_lost,
};

static const IHS_StreamVideoCallbacks video_callbacks = {
        .start = video_start,
        .stop = video_stop,
        .submit = video_submit,
        .setCaptureSize = video_set_capture_size,
        .waiting = video_waiting,
};

stream_media_session_t *stream_media_create(stream_manager_t *manager) {
    stream_media_session_t *media_session = calloc(1, sizeof(stream_media_session_t));
    media_session->manager = manager;
    media_session->lock = SDL_CreateMutex();
    media_session->audio_lock = SDL_CreateMutex();
    media_session->player_lock = SDL_CreateMutex();
    media_session->player = SS4S_PlayerOpen();
    SS4S_PlayerSetWaitAudioVideoReady(media_session->player, true);

    SS4S_GetVideoCapabilities(&media_session->video_cap);
    return media_session;
}

void stream_media_destroy(stream_media_session_t *media_session) {
    // In case audio_stop never ran
    if (media_session->opus_decoder != NULL) {
        opus_multistream_decoder_destroy(media_session->opus_decoder);
    }
    free(media_session->pcm_buffer);
    SS4S_PlayerClose(media_session->player);
    SDL_DestroyMutex(media_session->lock);
    SDL_DestroyMutex(media_session->audio_lock);
    SDL_DestroyMutex(media_session->player_lock);
    free(media_session);
}

void stream_media_set_viewport_size(stream_media_session_t *media_session, int width, int height) {
    SDL_LockMutex(media_session->lock);
    media_session->viewport_width = width;
    media_session->viewport_height = height;
    SDL_UnlockMutex(media_session->lock);
}

void stream_media_set_overlay_height(stream_media_session_t *media_session, int height) {
    SDL_LockMutex(media_session->lock);
    media_session->overlay_height = height;
    SDL_UnlockMutex(media_session->lock);
}

void stream_media_set_overlay_shown(stream_media_session_t *media_session, bool overlay) {
    if (media_session->video_cap.transform & SS4S_VIDEO_CAP_TRANSFORM_UI_COMPOSITING) {
        return;
    }
    if (overlay) {
        SDL_LockMutex(media_session->lock);
        int ui_width = media_session->viewport_width, ui_height = media_session->viewport_height,
                overlay_height = media_session->overlay_height;
        if (ui_width <= 0 || ui_height <= 0 || overlay_height <= 0 ||
            media_session->video_info.width <= 0 || media_session->video_info.height <= 0) {
            SDL_UnlockMutex(media_session->lock);
            return;
        }
        SS4S_VideoRect src = {
                .x = 0, .y = 0,
                .width = media_session->video_info.width,
                .height = media_session->video_info.height * (ui_height - overlay_height) / ui_height
        };
        SDL_UnlockMutex(media_session->lock);

        SS4S_VideoRect dest = {0, 0, ui_width, ui_height - overlay_height};
        SS4S_PlayerVideoSetDisplayArea(media_session->player, &src, &dest);
    } else {
        SS4S_PlayerVideoSetDisplayArea(media_session->player, NULL, NULL);
    }
}

bool stream_media_supports_hevc(stream_media_session_t *media_session) {
    return media_session->video_cap.codecs & SS4S_VIDEO_H265;
}

const IHS_StreamAudioCallbacks *stream_media_audio_callbacks() {
    return &audio_callbacks;
}

const IHS_StreamVideoCallbacks *stream_media_video_callbacks() {
    return &video_callbacks;
}

static int audio_start(IHS_Session *session, const IHS_StreamAudioConfig *config, void *context) {
    (void) session;
    commons_log_info("Media", "Audio start. codec=%u, channels=%u, sampleRate=%u", config->codec,
                     config->channels, config->frequency);
    if (config->codec != IHS_StreamAudioCodecOpus || config->channels < 1 || config->channels > 2) {
        return -1;
    }
    stream_media_session_t *media_session = (stream_media_session_t *) context;
    int rc = OPUS_OK;
    /* One stream: two channels are a coupled (stereo) pair, one channel is a plain mono stream. */
    unsigned char mapping[2] = {0, 1};
    const int coupled = config->channels == 2 ? 1 : 0;
    const int samples_per_frame = 240;

    SDL_LockMutex(media_session->audio_lock);
    if (media_session->opus_decoder != NULL) {
        opus_multistream_decoder_destroy(media_session->opus_decoder);
        media_session->opus_decoder = NULL;
    }
    free(media_session->pcm_buffer);
    media_session->pcm_buffer = NULL;

    media_session->pcm_buffer_size = samples_per_frame * 64;
    media_session->pcm_unit_size = config->channels * sizeof(int16_t);
    media_session->last_frame_size = (int) (config->frequency / 100); // 10 ms until a packet says otherwise
    media_session->opus_decoder = opus_multistream_decoder_create((opus_int32) config->frequency,
                                                                  (int) config->channels, 1, coupled, mapping, &rc);
    media_session->pcm_buffer = calloc(media_session->pcm_unit_size, media_session->pcm_buffer_size);
    if (media_session->opus_decoder == NULL || rc != OPUS_OK || media_session->pcm_buffer == NULL) {
        commons_log_error("Media", "Can't create Opus decoder: %s", opus_strerror(rc));
        if (media_session->opus_decoder != NULL) {
            opus_multistream_decoder_destroy(media_session->opus_decoder);
            media_session->opus_decoder = NULL;
        }
        free(media_session->pcm_buffer);
        media_session->pcm_buffer = NULL;
        SDL_UnlockMutex(media_session->audio_lock);
        return -1;
    }
    SDL_UnlockMutex(media_session->audio_lock);

    SDL_LockMutex(media_session->lock);
    media_session->audio_channels = (int) config->channels;
    media_session->audio_sample_rate = (int) config->frequency;
    SDL_UnlockMutex(media_session->lock);

    SS4S_AudioInfo info = {
            .codec = SS4S_AUDIO_PCM_S16LE,
            .numOfChannels = (int) config->channels,
            .sampleRate = (int) config->frequency,
            .samplesPerFrame = samples_per_frame,
            .appName = "IHSplay",
            .streamName = "Streaming",
    };
    Uint32 open_start = SDL_GetTicks();
    int open_result = SS4S_PlayerAudioOpen(media_session->player, &info);
    commons_log_info("Media", "Audio decoder opened in %u ms (result %d)", SDL_GetTicks() - open_start, open_result);
    if (open_result != SS4S_AUDIO_OPEN_OK) {
        // The session may not call stop for a start that failed; audio_stop is safe to run twice.
        audio_stop(session, context);
    }
    return open_result;
}

/* Most lost frames in a row to conceal. Past a few, a gap sounds better than repeated guesses. */
#define AUDIO_MAX_CONCEALED_FRAMES 8

static void audio_stop(IHS_Session *session, void *context) {
    (void) session;
    stream_media_session_t *media_session = (stream_media_session_t *) context;
    /* Take the lock first: a submit in flight finishes before the decoder and buffer go away, and any later
     * one sees the NULLs and returns. */
    SDL_LockMutex(media_session->audio_lock);
    SS4S_PlayerAudioClose(media_session->player);
    if (media_session->opus_decoder != NULL) {
        opus_multistream_decoder_destroy(media_session->opus_decoder);
        media_session->opus_decoder = NULL;
    }
    free(media_session->pcm_buffer);
    media_session->pcm_buffer = NULL;
    SDL_UnlockMutex(media_session->audio_lock);
}

static int audio_submit(IHS_Session *session, IHS_Buffer *data, void *context) {
    (void) session;
    stream_media_session_t *media_session = (stream_media_session_t *) context;
    SDL_LockMutex(media_session->audio_lock);
    if (media_session->opus_decoder == NULL || media_session->pcm_buffer == NULL) {
        SDL_UnlockMutex(media_session->audio_lock);
        return 0;
    }
    int decode_len = opus_multistream_decode(media_session->opus_decoder, data->data + data->offset, data->size,
                                             media_session->pcm_buffer, media_session->pcm_buffer_size, 0);
    if (decode_len <= 0) {
        /* A negative value is an Opus error code, not a length: multiplied by the unit size it would hand the
         * player a gigantic size_t. Drop the packet; the next one decodes on its own. */
        if (decode_len < 0) {
            commons_log_warn("Media", "Opus decode failed: %s", opus_strerror(decode_len));
        }
        SDL_UnlockMutex(media_session->audio_lock);
        return 0;
    }
    media_session->last_frame_size = decode_len;
    SDL_AtomicAdd(&media_session->audio_packets, 1);
    int result = SS4S_PlayerAudioFeed(media_session->player, (const unsigned char *) media_session->pcm_buffer,
                                      media_session->pcm_unit_size * decode_len);
    SDL_UnlockMutex(media_session->audio_lock);
    return result;
}

static void audio_lost(IHS_Session *session, uint32_t frames, void *context) {
    (void) session;
    stream_media_session_t *media_session = (stream_media_session_t *) context;
    SDL_AtomicAdd(&media_session->audio_lost_frames, (int) frames);
    SDL_LockMutex(media_session->audio_lock);
    if (media_session->opus_decoder == NULL || media_session->pcm_buffer == NULL) {
        SDL_UnlockMutex(media_session->audio_lock);
        return;
    }
    /* Audio isn't resent. Decoding "no data" makes Opus extrapolate the previous frame (packet loss
     * concealment), which keeps the sample clock in step and sounds far better than a hole. */
    for (uint32_t i = 0; i < frames && i < AUDIO_MAX_CONCEALED_FRAMES; i++) {
        int frame_size = media_session->last_frame_size;
        if (frame_size <= 0 || frame_size > media_session->pcm_buffer_size) {
            break;
        }
        int decode_len = opus_multistream_decode(media_session->opus_decoder, NULL, 0, media_session->pcm_buffer,
                                                 frame_size, 0);
        if (decode_len <= 0) {
            break;
        }
        SS4S_PlayerAudioFeed(media_session->player, (const unsigned char *) media_session->pcm_buffer,
                             media_session->pcm_unit_size * decode_len);
    }
    SDL_UnlockMutex(media_session->audio_lock);
}

static int video_start(IHS_Session *session, const IHS_StreamVideoConfig *config, void *context) {
    (void) session;
    SS4S_VideoCodec codec;
    switch (config->codec) {
        case IHS_StreamVideoCodecH264:
            codec = SS4S_VIDEO_H264;
            break;
        case IHS_StreamVideoCodecHEVC:
            codec = SS4S_VIDEO_H265;
            break;
        default:
            return -1;
    }
    stream_media_session_t *media_session = (stream_media_session_t *) context;
    SDL_LockMutex(media_session->lock);
    commons_log_info("Media", "Video start. codec=%u, width=%u, height=%u", config->codec, config->width,
                     config->height);
    SS4S_VideoInfo info = {
            .codec = codec,
            .width = (int) config->width,
            .height = (int) config->height,
    };
    media_session->video_info = info;
    SDL_UnlockMutex(media_session->lock);
    /* The first picture waits on this: the NDL took about 270 ms on the 50UA7500 (webOS 25). */
    Uint32 open_start = SDL_GetTicks();
    begin_player_change(media_session);
    int open_result = SS4S_PlayerVideoOpen(media_session->player, &info);
#ifdef __WEBOS__
    // Only the webOS 5+ player can say how many frames wait to be shown, which Smooth video needs
    const char *driver = media_session->manager->app->settings->video_driver;
    if (driver != NULL && strcmp(driver, "ndl-webos5") == 0) {
        void *ndl = dlopen("libNDL_directmedia.so.1", RTLD_NOW | RTLD_NOLOAD);
        if (ndl != NULL) {
            media_session->queue_length = (int (*)(int *)) dlsym(ndl, "NDL_DirectVideoGetRenderBufferLength");
            // The player keeps it loaded
            dlclose(ndl);
        }
    }
#endif
    end_player_change(media_session);
    commons_log_info("Media", "Smooth video support: %s (driver %s)",
                     media_session->queue_length != NULL ? "yes" : "no",
                     media_session->manager->app->settings->video_driver != NULL
                     ? media_session->manager->app->settings->video_driver : "none");
    commons_log_info("Media", "Video decoder opened in %u ms (result %d)", SDL_GetTicks() - open_start, open_result);
    return open_result;
}

static void video_stop(IHS_Session *session, void *context) {
    (void) session;
    stream_media_session_t *media_session = (stream_media_session_t *) context;
    begin_player_change(media_session);
    SS4S_PlayerVideoClose(media_session->player);
    end_player_change(media_session);
}

static IHS_StreamVideoSubmitResult video_submit(IHS_Session *session, IHS_Buffer *data,
                                                IHS_StreamVideoFrameFlag flags, void *context) {
    (void) session;
    stream_media_session_t *media_session = (stream_media_session_t *) context;
    SS4S_VideoFeedFlags sflgs = 0;
    bool is_keyframe = (flags & IHS_StreamVideoFrameKeyFrame) != 0;
    if (is_keyframe) {
        sflgs = SS4S_VIDEO_FEED_DATA_KEYFRAME;
    }
    SDL_LockMutex(media_session->lock);
    if (is_keyframe) {
        sps_dimension_t dimension = {0, 0};
        bool dimension_parsed = false;
        switch (media_session->video_info.codec) {
            case SS4S_VIDEO_H264: {
                dimension_parsed = sps_util_parse_dimension_h264(IHS_BufferPointer(data), data->size, &dimension);
                break;
            }
            case SS4S_VIDEO_H265: {
                dimension_parsed = sps_util_parse_dimension_hevc(IHS_BufferPointer(data), data->size, &dimension);
                break;
            }
            default: {
                commons_log_fatal("Media", "Unexpected video codec %s!!",
                                  SS4S_VideoCodecName(media_session->video_info.codec));
                abort();
            }
        }
        if (!dimension_parsed) {
            commons_log_warn("Media", "Can't parse NAL Unit.");
            // The beginning is enough to tell what the host sent, and once per session keeps the log small.
            if (!media_session->nal_dump_logged) {
                media_session->nal_dump_logged = true;
                commons_log_hexdump(COMMONS_LOG_LEVEL_WARN, "Media", IHS_BufferPointer(data),
                                    data->size < 32 ? data->size : 32);
            }
        } else if (dimension.width > 0 && dimension.height > 0) {
            int old_width = media_session->video_info.width, old_height = media_session->video_info.height;
            if (dimension.width != old_width || dimension.height != old_height) {
                long long old_aspect = old_width > 0 && old_height > 0
                                       ? (long long) old_width * 1000 / old_height : 0;
                long long new_aspect = (long long) dimension.width * 1000 / dimension.height;
                long long aspect_diff = new_aspect > old_aspect ? new_aspect - old_aspect : old_aspect - new_aspect;
                bool same_aspect = old_aspect > 0 &&
                                   aspect_diff * 100 <= old_aspect * VIDEO_ASPECT_TOLERANCE_PERCENT;
                commons_log_info("Media", "Size change detected by NAL header. (%d*%d)=>(%d*%d)%s",
                                 old_width, old_height, dimension.width, dimension.height,
                                 same_aspect ? " (same aspect ratio, no reload)" : "");
                if (same_aspect) {
                    /* The NDL plane keeps its size; the decoder scales the new picture into it. */
                    media_session->video_info.width = dimension.width;
                    media_session->video_info.height = dimension.height;
                    media_session->pending_width = 0;
                    media_session->pending_height = 0;
                } else if (dimension.width != media_session->pending_width ||
                           dimension.height != media_session->pending_height) {
                    /* Wait until the new aspect ratio holds before reloading the pipeline. */
                    media_session->pending_width = dimension.width;
                    media_session->pending_height = dimension.height;
                    media_session->pending_since = SDL_GetTicks();
                }
            } else {
                /* Back to the size already on screen: drop any pending change. */
                media_session->pending_width = 0;
                media_session->pending_height = 0;
            }
        }
    }
    /* Reloading the decoder pipeline resets it, so it has to happen on a keyframe: applying a settled
     * size change on the P-frames that follow left the screen black until the next keyframe. */
    if (is_keyframe && media_session->pending_width > 0 &&
        (Uint32) (SDL_GetTicks() - media_session->pending_since) >= VIDEO_SIZE_SETTLE_MS) {
        int width = media_session->pending_width, height = media_session->pending_height;
        media_session->pending_width = 0;
        media_session->pending_height = 0;
        media_session->video_info.width = width;
        media_session->video_info.height = height;
        commons_log_info("Media", "Applying size %d*%d on a keyframe after it held for %u ms", width, height,
                         (unsigned) VIDEO_SIZE_SETTLE_MS);
        begin_player_change(media_session);
        SS4S_PlayerVideoSizeChanged(media_session->player, width, height);
        end_player_change(media_session);
    }
    SDL_UnlockMutex(media_session->lock);
    SS4S_VideoFeedResult result = SS4S_PlayerVideoFeed(media_session->player, data->data + data->offset, data->size,
                                                       sflgs);
    switch (result) {
        case SS4S_VIDEO_FEED_OK:
            SDL_LockMutex(media_session->player_lock);
            media_session->playing = true;
            SDL_UnlockMutex(media_session->player_lock);
            SDL_AtomicAdd(&media_session->video_frames, 1);
            SDL_AtomicAdd(&media_session->video_bytes, (int) data->size);
            return IHS_StreamVideoSubmitOK;
        case SS4S_VIDEO_FEED_ERROR:
            // ihslib ends the session on IHS_StreamVideoSubmitError; a frame the TV's decoder refused is worth a
            // keyframe, not the whole stream.
            SDL_AtomicAdd(&media_session->video_dropped, 1);
            commons_log_warn("Media", "Video feed failed, requesting a keyframe");
            return IHS_StreamVideoSubmitReportLost;
        default:
            // Not ready, or the decoder asks for a keyframe: either way this frame never reached the screen.
            SDL_AtomicAdd(&media_session->video_dropped, 1);
            return IHS_StreamVideoSubmitReportLost;
    }
}

static int video_waiting(IHS_Session *session, void *context) {
    (void) session;
    stream_media_session_t *media_session = (stream_media_session_t *) context;
    int length = -1;
    // Changing the player takes long, so don't wait for it
    if (SDL_TryLockMutex(media_session->player_lock) != 0) {
        return -1;
    }
    if (!media_session->playing || media_session->queue_length == NULL || media_session->queue_length(&length) != 0) {
        length = -1;
    }
    SDL_UnlockMutex(media_session->player_lock);
    return length;
}

static void begin_player_change(stream_media_session_t *media_session) {
    SDL_LockMutex(media_session->player_lock);
    media_session->playing = false;
}

static void end_player_change(stream_media_session_t *media_session) {
    SDL_UnlockMutex(media_session->player_lock);
}

static int video_set_capture_size(IHS_Session *session, int width, int height, void *context) {
    (void) session;
    stream_media_session_t *media_session = (stream_media_session_t *) context;
    stream_manager_set_capture_size(media_session->manager, width, height);
    return 0;
}

void stream_media_get_stats(stream_media_session_t *media_session, stream_media_stats_t *stats) {
    stats->video_frames = (uint32_t) SDL_AtomicGet(&media_session->video_frames);
    stats->video_bytes = (uint32_t) SDL_AtomicGet(&media_session->video_bytes);
    stats->video_dropped = (uint32_t) SDL_AtomicGet(&media_session->video_dropped);
    stats->audio_packets = (uint32_t) SDL_AtomicGet(&media_session->audio_packets);
    stats->audio_lost_frames = (uint32_t) SDL_AtomicGet(&media_session->audio_lost_frames);
}

void stream_media_get_info(stream_media_session_t *media_session, stream_media_info_t *info) {
    if (info == NULL) {
        return;
    }
    info->width = 0;
    info->height = 0;
    info->audio_channels = 0;
    info->audio_sample_rate = 0;
    info->video_codec = "";
    if (media_session == NULL) {
        return;
    }
    SDL_LockMutex(media_session->lock);
    info->width = media_session->video_info.width;
    info->height = media_session->video_info.height;
    info->audio_channels = media_session->audio_channels;
    info->audio_sample_rate = media_session->audio_sample_rate;
    switch (media_session->video_info.codec) {
        case SS4S_VIDEO_H264:
            info->video_codec = "H.264";
            break;
        case SS4S_VIDEO_H265:
            info->video_codec = "HEVC";
            break;
        default:
            info->video_codec = "";
            break;
    }
    SDL_UnlockMutex(media_session->lock);
}
