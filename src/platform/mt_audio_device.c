/* mt_audio_device.c — T-258: SDL3 Audio адаптер вывода (desktop).
 *
 * MT_AUDIO_SDL=1: SDL3 AudioStream (F32 stereo 48 кГц) на устройстве playback
 * по умолчанию; SDL сам конвертирует/ресемплит под формат устройства.
 * Get-callback потока вызывает render() блоками block_frames (256/512) через
 * фиксированный буфер устройства (без malloc в колбэке). Поток создаётся на
 * паузе (SDL_OpenAudioDeviceStream), resume/pause — из main-потока.
 *
 * MT_AUDIO_SDL=0 (headless/без SDL/Emscripten): заглушка без ссылок на SDL.
 */
#include "mt_audio_device.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef MT_AUDIO_SDL
#define MT_AUDIO_SDL 0
#endif

static char g_audio_dev_error[256] = "";

static void ad_set_error(const char *msg) {
    if (!msg)
        msg = "audio device error";
    snprintf(g_audio_dev_error, sizeof(g_audio_dev_error), "%s", msg);
    g_audio_dev_error[sizeof(g_audio_dev_error) - 1u] = '\0';
}

const char *mt_audio_device_last_error(void) {
    return g_audio_dev_error;
}

#if MT_AUDIO_SDL

#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED 1
#endif
#include <SDL3/SDL.h>

struct mt_audio_device {
    SDL_AudioStream *stream;
    mt_audio_device_render_fn render;
    void *user;
    uint32_t channels;
    uint32_t block_frames;
    int resumed;
    int audio_subsystem_owned;
    char error[192];
    /* Фиксированный буфер аудио-потока: без аллокаций в колбэке. */
    float scratch[MT_AUDIO_DEVICE_MAX_BLOCK_FRAMES * 2u];
};

int mt_audio_device_available(void) {
    return 1;
}

const char *mt_audio_device_backend_name(void) {
    return "sdl3";
}

static void SDLCALL ad_get_callback(void *userdata, SDL_AudioStream *stream,
                                    int additional_amount, int total_amount) {
    mt_audio_device *dev = (mt_audio_device *)userdata;
    uint32_t frame_bytes;
    uint32_t remaining;
    uint32_t chunks = 0u;
    (void)total_amount;
    if (!dev || !dev->render || !stream || additional_amount <= 0)
        return;
    frame_bytes = dev->channels * (uint32_t)sizeof(float);
    if (frame_bytes == 0u)
        return;
    remaining = (uint32_t)additional_amount / frame_bytes;
    if (remaining == 0u)
        return;
    /* Ограничиваем объём работы за вызов; SDL запросит остаток повторно. */
    while (remaining > 0u && chunks < 64u) {
        uint32_t frames = remaining;
        if (frames > dev->block_frames)
            frames = dev->block_frames;
        if (frames > MT_AUDIO_DEVICE_MAX_BLOCK_FRAMES)
            frames = MT_AUDIO_DEVICE_MAX_BLOCK_FRAMES;
        dev->render(dev->user, dev->scratch, frames, dev->channels);
        if (!SDL_PutAudioStreamData(stream, dev->scratch, (int)(frames * frame_bytes)))
            break;
        remaining -= frames;
        chunks++;
    }
}

mt_audio_device *mt_audio_device_create(const mt_audio_device_desc *desc) {
    mt_audio_device *dev;
    SDL_AudioSpec spec;
    SDL_AudioDeviceID *devices = NULL;
    int count = 0;
    int audio_was_init;

    g_audio_dev_error[0] = '\0';
    if (!desc || !desc->render) {
        ad_set_error("invalid audio device desc");
        return NULL;
    }
    if (desc->sample_rate != 48000u || (desc->channels != 1u && desc->channels != 2u) ||
        desc->block_frames < 64u || desc->block_frames > MT_AUDIO_DEVICE_MAX_BLOCK_FRAMES) {
        ad_set_error("unsupported audio format (want 48000/1|2/64..512)");
        return NULL;
    }
    dev = (mt_audio_device *)calloc(1u, sizeof(*dev));
    if (!dev) {
        ad_set_error("out of memory");
        return NULL;
    }
    dev->render = desc->render;
    dev->user = desc->user;
    dev->channels = desc->channels;
    dev->block_frames = desc->block_frames;

    audio_was_init = (SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) != 0;
    if (!audio_was_init) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            ad_set_error(SDL_GetError());
            free(dev);
            return NULL;
        }
        dev->audio_subsystem_owned = 1;
    }
    /* Нет устройств playback (headless/CI без звуковой карты) — тихо выходим. */
    devices = SDL_GetAudioPlaybackDevices(&count);
    if (devices)
        SDL_free(devices);
    if (!devices || count <= 0) {
        ad_set_error("no audio playback device");
        if (dev->audio_subsystem_owned)
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        free(dev);
        return NULL;
    }
    memset(&spec, 0, sizeof(spec));
    spec.format = SDL_AUDIO_F32;
    spec.channels = (int)desc->channels;
    spec.freq = (int)desc->sample_rate;
    dev->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                            ad_get_callback, dev);
    if (!dev->stream) {
        ad_set_error(SDL_GetError());
        if (dev->audio_subsystem_owned)
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        free(dev);
        return NULL;
    }
    return dev;
}

int mt_audio_device_resume(mt_audio_device *dev) {
    if (!dev || !dev->stream) {
        ad_set_error("audio device not open");
        return -1;
    }
    if (dev->resumed)
        return 0;
    if (!SDL_ResumeAudioStreamDevice(dev->stream)) {
        ad_set_error(SDL_GetError());
        return -1;
    }
    dev->resumed = 1;
    return 0;
}

int mt_audio_device_pause(mt_audio_device *dev) {
    if (!dev || !dev->stream) {
        ad_set_error("audio device not open");
        return -1;
    }
    if (!SDL_PauseAudioStreamDevice(dev->stream)) {
        ad_set_error(SDL_GetError());
        return -1;
    }
    dev->resumed = 0;
    /* Сброс накопленного потока: после паузы не играем устаревший буфер. */
    (void)SDL_ClearAudioStream(dev->stream);
    return 0;
}

int mt_audio_device_is_resumed(const mt_audio_device *dev) {
    return (dev && dev->resumed) ? 1 : 0;
}

void mt_audio_device_destroy(mt_audio_device *dev) {
    if (!dev)
        return;
    if (dev->stream) {
        /* Сначала снимаем callback (SDL дождётся завершения текущего вызова),
         * затем уничтожаем поток: SDL_DestroyAudioStream закрывает устройство,
         * открытое SDL_OpenAudioDeviceStream. */
        (void)SDL_SetAudioStreamGetCallback(dev->stream, NULL, NULL);
        SDL_DestroyAudioStream(dev->stream);
        dev->stream = NULL;
    }
    if (dev->audio_subsystem_owned)
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    free(dev);
}

#else /* !MT_AUDIO_SDL */

struct mt_audio_device {
    int unused;
};

int mt_audio_device_available(void) {
    return 0;
}

const char *mt_audio_device_backend_name(void) {
    return "stub";
}

mt_audio_device *mt_audio_device_create(const mt_audio_device_desc *desc) {
    (void)desc;
    ad_set_error("SDL audio not enabled in this build");
    return NULL;
}

int mt_audio_device_resume(mt_audio_device *dev) {
    (void)dev;
    ad_set_error("SDL audio not enabled in this build");
    return -1;
}

int mt_audio_device_pause(mt_audio_device *dev) {
    (void)dev;
    ad_set_error("SDL audio not enabled in this build");
    return -1;
}

int mt_audio_device_is_resumed(const mt_audio_device *dev) {
    (void)dev;
    return 0;
}

void mt_audio_device_destroy(mt_audio_device *dev) {
    (void)dev;
}

#endif /* MT_AUDIO_SDL */
