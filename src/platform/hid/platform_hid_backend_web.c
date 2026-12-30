/* platform_hid_backend_web.c — T-231: WebHID → Gamepad → клавиатура (Emscripten).
 *
 * JS-глю — web/mt_web_input.js (globalThis.MTWebInput, без npm):
 *   - navigator.hid.requestDevice/inputreport (EdgeTX Classic 19 Б) — приоритет;
 *   - navigator.getGamepads() → преобразование в тот же 19-байтовый отчёт;
 *   - клавиатура (WASD/QE/Shift/Ctrl/1..3) для hid__be_keyboard_state().
 * Бэкенд забирает готовый отчёт (takeReport) и пушит hid__backend_push в ядро
 * platform_hid; парсинг — существующим hid__extract_report_sample().
 * Ошибки/фолбэки: при отсутствии navigator.hid request_device возвращает
 * ошибку (MT_ERR_CONFIG), перечисление даёт 0 устройств, ядро открывает
 * клавиатурный/виртуальный fallback. Публичный include/mt_api не менялся.
 */
#include "platform_hid_internal.h"

#include <stdio.h>
#include <string.h>

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#else
#define EM_JS(ret, name, args, body) unused_web_backend_##name
#endif

static uint8_t g_wkeys[HID_KB_KEY_COUNT];
static uint64_t g_wnow_us;
static hid_report_layout g_wlayout;
static int g_whave_layout;
static hid_backend g_wactive = HID_BACKEND_AUTO;
static int g_wstarted;

#if defined(__EMSCRIPTEN__)
EM_JS(int, mt_js_input_take_report, (uint8_t* buf, int cap), {
  try {
    if (!globalThis.MTWebInput || typeof globalThis.MTWebInput.takeReport !== 'function') return 0;
    var heap = Module.HEAPU8 || HEAPU8;
    return globalThis.MTWebInput.takeReport(heap.subarray(buf, buf + cap)) | 0;
  } catch (e) { return -1; }
});
EM_JS(void, mt_js_input_fill_keys, (uint8_t* keys), {
  try {
    if (!globalThis.MTWebInput || typeof globalThis.MTWebInput.fillKeys !== 'function') return;
    var heap = Module.HEAPU8 || HEAPU8;
    globalThis.MTWebInput.fillKeys(heap.subarray(keys, keys + 11));
  } catch (e) {}
});
EM_JS(int, mt_js_input_device_count, (void), {
  try {
    if (!globalThis.MTWebInput || typeof globalThis.MTWebInput.deviceCount !== 'function') return 0;
    return globalThis.MTWebInput.deviceCount() | 0;
  } catch (e) { return 0; }
});
EM_JS(int, mt_js_input_device_info, (int idx, int* out6, char* product, int pcap,
                                     char* path, int pathcap), {
  try {
    if (!globalThis.MTWebInput || typeof globalThis.MTWebInput.deviceInfo !== 'function') return 0;
    var d = globalThis.MTWebInput.deviceInfo(idx);
    if (!d) return 0;
    var heap = Module.HEAPU8 || HEAPU8;
    var iv = new Int32Array(heap.buffer, out6, 6);
    iv[0] = d.vid | 0; iv[1] = d.pid | 0; iv[2] = d.backend | 0;
    iv[3] = d.usage_page | 0; iv[4] = d.usage | 0; iv[5] = d.report_len | 0;
    var enc = new TextEncoder();
    var p = enc.encode(String(d.product || ""));
    var pc = Math.min(p.length, pcap - 1);
    heap.set(p.subarray(0, pc), product); heap[product + pc] = 0;
    var q = enc.encode(String(d.path || ""));
    var qc = Math.min(q.length, pathcap - 1);
    heap.set(q.subarray(0, qc), path);
    heap[path + qc] = 0;
    return 1;
  } catch (e) { return 0; }
});
EM_JS(int, mt_js_input_request_hid, (void), {
  try {
    if (!globalThis.MTWebInput || typeof globalThis.MTWebInput.requestHid !== 'function') return -1;
    return globalThis.MTWebInput.requestHid() | 0;
  } catch (e) { return -2; }
});
EM_JS(int, mt_js_input_keyboard_available, (void), {
  try {
    return (globalThis.MTWebInput && globalThis.MTWebInput.keyboardAvailable()) ? 1 : 0;
  } catch (e) { return 0; }
});
#endif

int hid__be_init(void) {
    memset(g_wkeys, 0, sizeof(g_wkeys));
    g_wnow_us = 0u;
    g_whave_layout = 0;
    g_wactive = HID_BACKEND_AUTO;
    g_wstarted = 0;
    hid__default_layout(&g_wlayout);
    return 0;
}

void hid__be_shutdown(void) {
    memset(g_wkeys, 0, sizeof(g_wkeys));
    g_wstarted = 0;
}

int hid__be_enumerate(hid_device_info *out, int cap) {
    int count;
    int n = 0;
    int i;
#if defined(__EMSCRIPTEN__)
    count = mt_js_input_device_count();
#else
    (void)out; (void)cap;
    return 0;
#endif
    if (!out || cap <= 0)
        return 0;
    for (i = 0; i < count && n < cap; i++) {
        int vals[6] = {0, 0, HID_BACKEND_WEBHID, 1, 4, 19};
        int vid = 0, pid = 0, backend = HID_BACKEND_WEBHID;
        int up = 1, u = 4, rlen = 19;
        char product[128];
        char path[256];
        product[0] = '\0';
        path[0] = '\0';
#if defined(__EMSCRIPTEN__)
        if (!mt_js_input_device_info(i, vals, product, (int)sizeof(product), path,
                                     (int)sizeof(path)))
            continue;
        vid = vals[0]; pid = vals[1]; backend = vals[2];
        up = vals[3]; u = vals[4]; rlen = vals[5];
#endif
        memset(&out[n], 0, sizeof(out[n]));
        out[n].vendor_id = (uint16_t)vid;
        out[n].product_id = (uint16_t)pid;
        out[n].usage_page = (uint16_t)up;
        out[n].usage = (uint16_t)u;
        out[n].backend = (uint8_t)backend;
        out[n].is_gamepad = (uint8_t)(backend == HID_BACKEND_GAMEPAD ? 1 : 0);
        out[n].report_len = (uint8_t)(rlen > 0 && rlen < 256 ? rlen : 19);
        out[n].poll_hz_max = (uint16_t)(backend == HID_BACKEND_GAMEPAD ? 60 : 1000);
        out[n].bus = 1u;
        if (product[0]) {
            size_t len = strlen(product);
            if (len >= sizeof(out[n].product)) len = sizeof(out[n].product) - 1u;
            memcpy(out[n].product, product, len);
            out[n].product[len] = '\0';
        } else {
            strncpy(out[n].product, backend == HID_BACKEND_GAMEPAD ? "Web Gamepad" : "WebHID Joystick",
                    sizeof(out[n].product) - 1u);
        }
        if (path[0]) {
            size_t len = strlen(path);
            if (len >= sizeof(out[n].path)) len = sizeof(out[n].path) - 1u;
            memcpy(out[n].path, path, len);
            out[n].path[len] = '\0';
        } else {
            snprintf(out[n].path, sizeof(out[n].path), "%s://%d",
                     backend == HID_BACKEND_GAMEPAD ? "gamepad" : "webhid", i);
        }
        n++;
    }
    return n;
}

uint32_t hid__be_hotplug_generation(void) {
    return 0u;
}

int hid__be_hotplug_devices(hid_device_info *out, int cap) {
    (void)out;
    (void)cap;
    return -1;
}

int hid__be_open(const hid_device_config *cfg, const hid_device_info *info,
                 hid_backend effective_backend) {
    (void)cfg;
    g_wactive = effective_backend;
    if (info && info->backend == (uint8_t)HID_BACKEND_GAMEPAD)
        g_wactive = HID_BACKEND_GAMEPAD;
    else if (info && info->backend == (uint8_t)HID_BACKEND_WEBHID)
        g_wactive = HID_BACKEND_WEBHID;
    if (effective_backend == HID_BACKEND_HIDAPI || effective_backend == HID_BACKEND_SDL_JOYSTICK)
        return -(int)MT_ERR_CONFIG;
    return 0;
}

int hid__be_get_report_descriptor(uint8_t *buf, int cap) {
    (void)buf;
    (void)cap;
    return -1;
}

int hid__be_start(const hid_report_layout *layout, uint8_t report_id, uint8_t report_len,
                  uint32_t poll_hz) {
    (void)report_id;
    (void)report_len;
    (void)poll_hz;
    if (layout) {
        g_wlayout = *layout;
        g_whave_layout = 1;
    } else {
        hid__default_layout(&g_wlayout);
        g_whave_layout = 1;
    }
    g_wstarted = 1;
    return 0;
}

void hid__be_stop(void) {
    g_wstarted = 0;
}

void hid__be_close(void) {}

int hid__be_supported(hid_backend b) {
    switch (b) {
    case HID_BACKEND_AUTO:
    case HID_BACKEND_WEBHID:
    case HID_BACKEND_GAMEPAD:
    case HID_BACKEND_KEYBOARD:
    case HID_BACKEND_REPLAY:
        return 1;
    default:
        return 0;
    }
}

/* WebHID requestDevice должен вызываться из DOM-жеста (кнопка «Подключить
 * пульт» в HTML-оболочке); возврат 0 — запрос отправлен/доступно, <0 — нет
 * navigator.hid (не secure context/браузер) или запрещено. */
int hid__be_request_device(void) {
#if defined(__EMSCRIPTEN__)
    int rc = mt_js_input_request_hid();
    return rc == 0 ? 0 : -(int)MT_ERR_CONFIG;
#else
    return -(int)MT_ERR_CONFIG;
#endif
}

uint64_t hid__be_now_us(void) {
    g_wnow_us += 125u;
    return g_wnow_us;
}

int hid__be_keyboard_state(uint8_t keys[HID_KB_KEY_COUNT]) {
    if (!keys)
        return 0;
#if defined(__EMSCRIPTEN__)
    /* В браузере (MTWebInput загружен) читаем клавиатуру из DOM-событий;
     * в Node/тестовом окружении без MTWebInput используем виртуальные ключи
     * hid__virtual_set_keys (совместимость unit-тестов). */
    if (mt_js_input_keyboard_available()) {
        memset(keys, 0, HID_KB_KEY_COUNT);
        mt_js_input_fill_keys(keys);
        return 1;
    }
#endif
    memcpy(keys, g_wkeys, HID_KB_KEY_COUNT);
    return 1;
}

int hid__virtual_set_keys(const uint8_t keys[HID_KB_KEY_COUNT]) {
    if (!keys)
        return -(int)MT_ERR_INVALID;
    memcpy(g_wkeys, keys, HID_KB_KEY_COUNT);
    return 0;
}

/* Вызывается web-рантаймом перед hid_tick_begin(): забирает свежий отчёт
 * (WebHID или gamepad→EdgeTX) и пушит сэмпл в SPSC-очередь ядра. */
int hid__web_poll(void) {
#if defined(__EMSCRIPTEN__)
    uint8_t report[64];
    hid_raw_sample raw;
    int n;
    if (!g_whave_layout)
        hid__default_layout(&g_wlayout);
    n = mt_js_input_take_report(report, (int)sizeof(report));
    if (n <= 0 || n > (int)sizeof(report))
        return 0;
    memset(&raw, 0, sizeof(raw));
    hid__extract_report_sample(&g_wlayout, report, (size_t)n, &raw);
    if (raw.report_len == 0)
        raw.report_len = (uint8_t)n;
    if (hid__backend_push(&raw) != 0)
        return 0;
    return 1;
#else
    return 0;
#endif
}

int hid__web_keyboard_available(void) {
#if defined(__EMSCRIPTEN__)
    return mt_js_input_keyboard_available();
#else
    return 1;
#endif
}

/* Диагностика: активный web-бэкенд (AUTO/WEBHID/GAMEPAD/KEYBOARD). */
int hid__web_active_backend(void) {
    return (int)g_wactive;
}

int hid__web_started(void) {
    return g_wstarted;
}
