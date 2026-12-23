/* test_app_fps_window.c — T-161: unit-тест скользящего окна 500 мс на синтетических кадрах. */
#include "app_fps_window.h"

#include <stdio.h>

static int checks = 0;
static int fails = 0;

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        checks++;                                                                                  \
        if (!(cond)) {                                                                             \
            printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);                                 \
            fails++;                                                                               \
        }                                                                                          \
    } while (0)

static void push_interval(app_fps_window *w, uint64_t *t, uint64_t step_ns) {
    *t += step_ns;
    (void)app_fps_window_push(w, *t);
}

int main(void) {
    app_fps_window w;
    uint64_t t = 0u;
    uint32_t fps = 0u;
    int i;

    /* Пустое окно/первый кадр — оценки нет, без деления на ноль. */
    app_fps_window_reset(&w);
    CHECK(app_fps_window_push(&w, 1000000000ull) == 0u, "single frame gives 0");
    CHECK(app_fps_window_push(&w, 1000000000ull) == 0u, "duplicate timestamp gives 0");
    CHECK(w.last_fps == 0u && w.count == 1u, "duplicate does not grow window");

    /* 60 FPS: после <50 мс estimate пуст, затем ~60. */
    app_fps_window_reset(&w);
    t = 5000000000ull; /* произвольная база (uptime), не ноль */
    CHECK(app_fps_window_push(&w, t) == 0u, "60fps: first frame 0");
    fps = 0u;
    for (i = 0; i < 3; i++)
        fps = app_fps_window_push(&w, t += 16666667ull);
    /* 3 интервала ~50 мс -> оценка появляется. */
    CHECK(fps >= 59u && fps <= 61u, "60fps estimate appears near 50ms");
    for (i = 0; i < 60; i++)
        fps = app_fps_window_push(&w, t += 16666667ull);
    CHECK(fps >= 59u && fps <= 61u, "60fps steady over 1s");

    /* Смена 60 -> 120 FPS: через > 500 мс окно даёт ~120 (не среднее за сессию). */
    for (i = 0; i < 100; i++)
        fps = app_fps_window_push(&w, t += 8333333ull);
    CHECK(fps >= 119u && fps <= 121u, "120fps after rate change (rolling)");
    CHECK(w.count >= 2u && w.count <= APP_FPS_WINDOW_CAP, "window bounded after transition");

    /* 30 FPS. */
    app_fps_window_reset(&w);
    t = 0u;
    (void)app_fps_window_push(&w, t);
    for (i = 0; i < 60; i++)
        fps = app_fps_window_push(&w, t += 33333333ull);
    CHECK(fps >= 29u && fps <= 31u, "30fps steady");

    /* Низкий FPS (1 кадр/с): окно использует кадр-границу <= cutoff. */
    app_fps_window_reset(&w);
    t = 0u;
    (void)app_fps_window_push(&w, t);
    fps = app_fps_window_push(&w, t += 1000000000ull);
    CHECK(fps == 1u, "1fps two frames");
    fps = app_fps_window_push(&w, t += 1000000000ull);
    CHECK(fps == 1u, "1fps rolling");

    /* Пауза/сворачивание: разрыв 10 с не должен «прилипать» к окну. */
    app_fps_window_reset(&w);
    t = 0u;
    (void)app_fps_window_push(&w, t);
    for (i = 0; i < 40; i++)
        fps = app_fps_window_push(&w, t += 16666667ull);
    CHECK(fps >= 59u && fps <= 61u, "pre-pause 60fps");
    t += 10000000000ull; /* пауза 10 с */
    fps = app_fps_window_push(&w, t);
    CHECK(fps <= 1u, "post-pause first frame not stuck to old boundary");
    for (i = 0; i < 40; i++)
        fps = app_fps_window_push(&w, t += 16666667ull);
    CHECK(fps >= 59u && fps <= 61u, "post-pause recovers to 60fps");

    /* Немонотонность после валидной оценки — сохраняется последнее значение. */
    fps = app_fps_window_push(&w, t - 1000000ull);
    CHECK(fps >= 59u && fps <= 61u, "non-monotonic keeps last estimate");
    t += 16666667ull;
    fps = app_fps_window_push(&w, t);
    CHECK(fps >= 59u && fps <= 61u, "continues after non-monotonic");

    /* Джиттер 10/20 мс (среднее 15 мс -> ~66.7 FPS). */
    app_fps_window_reset(&w);
    t = 0u;
    (void)app_fps_window_push(&w, t);
    for (i = 0; i < 200; i++)
        fps = app_fps_window_push(&w, t += (i % 2 == 0) ? 10000000ull : 20000000ull);
    CHECK(fps >= 65u && fps <= 68u, "jitter 10/20ms -> ~66.7fps");

    /* Долгая сессия: кольцо не переполняется, оценка остаётся ~144. */
    app_fps_window_reset(&w);
    t = 0u;
    (void)app_fps_window_push(&w, t);
    for (i = 0; i < 5000; i++)
        fps = app_fps_window_push(&w, t += 6944444ull);
    CHECK(w.count <= APP_FPS_WINDOW_CAP, "ring bounded over long session");
    CHECK(fps >= 143u && fps <= 145u, "144fps long session");

    /* Нулевой/типизированный ввод. */
    app_fps_window_reset(NULL);
    CHECK(app_fps_window_push(NULL, 1u) == 0u, "NULL safe");
    app_fps_window_reset(&w);
    CHECK(app_fps_window_push(&w, 0u) == 0u, "zero timestamp safe");
    push_interval(&w, &t, 0u);
    CHECK(app_fps_window_push(&w, t) == 0u, "zero delta safe");

    if (fails != 0) {
        printf("test_app_fps_window: %d failure(s) of %d checks\n", fails, checks);
        return 1;
    }
    printf("test_app_fps_window: OK (%d checks)\n", checks);
    return 0;
}
