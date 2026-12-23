/* app_fps_window.h — T-161: скользящее окно ~500 мс для оценки FPS по меткам кадров.
 *
 * Оценка не влияет на физику/детерминизм: это только UI-подсказка (ui_fps_est).
 * При отсутствии 500 мс истории используется доступное окно (старшая метка),
 * а слишком короткий/шумный период (< 50 мс) даёт пустое значение (0) без скачков. */
#ifndef APP_FPS_WINDOW_H
#define APP_FPS_WINDOW_H

#include <stdint.h>

#define APP_FPS_WINDOW_NS 500000000ull          /* окно оценки: последние 500 мс */
#define APP_FPS_WINDOW_MIN_SPAN_NS 50000000ull  /* минимальный период оценивания (50 мс) */
#define APP_FPS_WINDOW_MAX_GAP_NS 2000000000ull /* разрыв > 2 с — не граница окна */
#define APP_FPS_WINDOW_CAP 256u                 /* кольцо меток: 500 мс при ~500 FPS */

typedef struct {
    uint64_t ts_ns[APP_FPS_WINDOW_CAP];
    uint32_t head;     /* индекс следующей записи */
    uint32_t count;    /* число хранимых меток (<= CAP) */
    uint32_t last_fps; /* последняя валидная оценка (0 — ещё нет) */
} app_fps_window;

void app_fps_window_reset(app_fps_window *w);

/* Добавляет метку кадра now_ns и возвращает оценку FPS за последние ~500 мс.
 * 0 — истории ещё недостаточно (или метка немонотонна и оценки не было). */
uint32_t app_fps_window_push(app_fps_window *w, uint64_t now_ns);

#endif /* APP_FPS_WINDOW_H */
