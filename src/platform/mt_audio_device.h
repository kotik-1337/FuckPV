/* mt_audio_device.h — T-258: приватный адаптер вывода звука desktop (SDL3 Audio).
 * Не публичный заголовок include/mt_api.
 *
 * На desktop-сборке с SDL3 (MT_AUDIO_SDL=1) открывает поток SDL3 Audio 48 кГц
 * float32 stereo (SDL_OpenAudioDeviceStream, SDL преобразует в формат устройства),
 * callback asks for data and calls render() блоками block_frames (256/512).
 * В головной сборке без SDL3 / Emscripten (MT_AUDIO_SDL=0) — заглушка:
 * create возвращает NULL без падений и без обращений к SDL.
 *
 * В аудио-колбэке адаптер не аллоцирует память, не берёт собственных блокировок
 * и не выполняет файлового I/O: только render() (as_render) в статический буфер
 * устройства и SDL_PutAudioStreamData (штатный путь SDL3 get-callback).
 */
#ifndef MT_PLATFORM_AUDIO_DEVICE_H
#define MT_PLATFORM_AUDIO_DEVICE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MT_AUDIO_DEVICE_MAX_BLOCK_FRAMES 512u

typedef void (*mt_audio_device_render_fn)(void *user, float *out, uint32_t frames, uint32_t channels);

typedef struct {
    uint32_t sample_rate;  /* только 48000 */
    uint32_t channels;     /* 1 или 2 (T-258: 2) */
    uint32_t block_frames; /* 64..512 (T-258: 256/512) */
    mt_audio_device_render_fn render;
    void *user;
} mt_audio_device_desc;

typedef struct mt_audio_device mt_audio_device;

/* 1 — собрано с SDL3 Audio (desktop), 0 — заглушка (headless/без SDL/Emscripten). */
int mt_audio_device_available(void);
/* Имя бэкенда: "sdl3" | "stub". */
const char *mt_audio_device_backend_name(void);

/* Открыть устройство вывода по умолчанию (поток стартует на паузе).
 * Возвращает NULL при недоступности устройства/ошибке (без падения); причина —
 * mt_audio_device_last_error(). */
mt_audio_device *mt_audio_device_create(const mt_audio_device_desc *desc);
/* Остановить поток, снять callback, закрыть устройство/поток и освободить ресурсы. */
void mt_audio_device_destroy(mt_audio_device *dev);

/* Запуск/пауза потока (main thread). pause также очищает очередь потока,
 * чтобы не проигрывать накопленный буфер после паузы. 0 — успех, -1 — ошибка. */
int mt_audio_device_resume(mt_audio_device *dev);
int mt_audio_device_pause(mt_audio_device *dev);
int mt_audio_device_is_resumed(const mt_audio_device *dev);

/* Последняя ошибка create/resume/pause (статическая строка, никогда NULL). */
const char *mt_audio_device_last_error(void);

#ifdef __cplusplus
}
#endif

#endif /* MT_PLATFORM_AUDIO_DEVICE_H */
