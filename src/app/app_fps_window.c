/* app_fps_window.c — T-161: rolling-окно 500 мс по временным меткам кадров. */
#include "app_fps_window.h"

#include <string.h>

static uint64_t fps_win_at(const app_fps_window *w, uint32_t offset) {
    return w->ts_ns[(w->head + APP_FPS_WINDOW_CAP - w->count + offset) % APP_FPS_WINDOW_CAP];
}

void app_fps_window_reset(app_fps_window *w) {
    if (!w)
        return;
    memset(w, 0, sizeof(*w));
}

uint32_t app_fps_window_push(app_fps_window *w, uint64_t now_ns) {
    uint64_t last_ts, cutoff, t0, elapsed;
    uint32_t intervals;
    double fps;
    if (!w)
        return 0u;
    if (w->count > 0u) {
        last_ts = w->ts_ns[(w->head + APP_FPS_WINDOW_CAP - 1u) % APP_FPS_WINDOW_CAP];
        if (now_ns <= last_ts) {
            /* Дубликат/немонотонная метка: окно не ломаем и не даём скачка. */
            return w->last_fps;
        }
    }
    w->ts_ns[w->head] = now_ns;
    w->head = (w->head + 1u) % APP_FPS_WINDOW_CAP;
    if (w->count < APP_FPS_WINDOW_CAP)
        w->count++;
    cutoff = (now_ns > APP_FPS_WINDOW_NS) ? (now_ns - APP_FPS_WINDOW_NS) : 0u;
    /* Оставляем одну границу <= cutoff, чтобы окно покрывало ~500 мс; границу
     * через большой разрыв (пауза/сворачивание) отбрасываем. */
    while (w->count > 1u) {
        uint64_t t_old = fps_win_at(w, 0u);
        uint64_t t_next = fps_win_at(w, 1u);
        if (t_next <= cutoff) {
            w->count--;
            continue;
        }
        if (t_old <= cutoff && cutoff - t_old > APP_FPS_WINDOW_MAX_GAP_NS) {
            w->count--;
            continue;
        }
        break;
    }
    if (w->count < 2u) {
        w->last_fps = 0u;
        return 0u;
    }
    t0 = fps_win_at(w, 0u);
    elapsed = (now_ns > t0) ? (now_ns - t0) : 0u;
    if (elapsed < APP_FPS_WINDOW_MIN_SPAN_NS) {
        return w->last_fps;
    }
    intervals = w->count - 1u;
    fps = (double)intervals * 1e9 / (double)elapsed;
    if (fps < 0.0)
        fps = 0.0;
    if (fps > 9999.0)
        fps = 9999.0;
    w->last_fps = (uint32_t)(fps + 0.5);
    return w->last_fps;
}
