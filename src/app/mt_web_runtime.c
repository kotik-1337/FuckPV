/* mt_web_runtime.c — T-231: браузерный рантайм FuckPV (WebGL1/ES100).
 *
 * Последовательность: mt_web_rt_init (WebGL1 + rr_init ES100 + UI + HID +
 * storage) → mt_web_rt_set_preset (JSON) → mt_web_rt_set_level (rr_upload_level
 * + спавн) → mt_web_rt_start (cp_world + COLL + FC + камера/видео) →
 * mt_web_rt_frame(dt) из requestAnimationFrame: 8 кГц тики физики/FC,
 * UI/OSD, rr_render_frame, swap. Без звука, файловой системы и Node-only API.
 */
#include "mt_web_runtime.h"

#include "app_level_colliders.h"
#include "app_ui_assets.h"
#include "app_web_storage.h"
#include "mt_api/camera.h"
#include "mt_api/core_math.h"
#include "mt_api/core_physics.h"
#include "mt_api/fc_sitl.h"
#include "mt_api/mt_platform.h"
#include "mt_api/platform_hid.h"
#include "mt_api/ui_layer.h"
#include "mt_default_desc.h"
#include "mt_preset.h"
#include "mt_sim_fc.h"
#include "platform_hid_internal.h"
#include "rr_core.h"
#include "rr_gl_loader.h"
#include "rr_ui_font.h"
#include "ui_ext.h"
#include "ui_font_data.h"
#include "ui_gfx.h"
#include "video_link.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#else
#define EM_JS(ret, name, args, body) static ret unused_##name args { return (ret)0; }
#endif

#define MT_WEB_PI 3.14159265358979323846f
#define MT_WEB_TICK_HZ 8000u
#define MT_WEB_MAX_STEPS 400u

typedef struct {
    int initialized;
    int gl_ready;
    int width, height;
    mt_window *win;
    mt_gl_context *gl;
    rr_level_gpu *level;
    uint32_t level_id;
    rr_level_info level_info;
    int have_level;
    int have_preset;
    char preset_name[160];
    char preset_sub[192];
    cp_desc desc;
    mt_preset_video_link pvl;
    mt_vl_home home;
    int have_home;
    cp_world *world;
    fc_ctx *fc;
    fc_config fcfg;
    fc_outputs fcout;
    cp_state st;
    int have_out;
    uint64_t fc_tick;
    uint64_t tick;
    uint32_t frame_no;
    float acc;
    int started;
    int flight;
    /* камера/видео */
    mt_lens_desc lens;
    mt_cam_rig rig;
    mt_cam_vib_state vib;
    mt_vl_config vl_cfg;
    mt_vl_state vl_state;
    mt_vl_frame vl_frame;
    float sim_time_s;
    /* UI/OSD */
    ui_ctx *ui;
    ui_state uist;
    ui_config ucfg;
    int ui_ready;
    int ui_cmds;
    uint32_t font_rev;
    int font_loaded;
    int osd_cells;
    app_ui_assets assets;
    int assets_apply_attempted;
    /* HID */
    int hid_ready;
    int input_source;
    /* storage */
    app_web_storage_state storage;
    int storage_bound;
    char error[256];
    uint32_t fps_est;
} mt_web_rt;

static mt_web_rt g_rt;
/* UI asset buffers: 0..8 strikes (R8), 9 panels, 10 icons. */
static uint8_t *g_asset_buf[11];
static size_t g_asset_len[11];
static size_t g_asset_cap[11];

static void rt_set_error(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_rt.error, sizeof(g_rt.error), fmt, ap);
    va_end(ap);
    g_rt.error[sizeof(g_rt.error) - 1u] = '\0';
}

const char *mt_web_rt_last_error(void) {
    return g_rt.error;
}

/* ------------------------------ JS bridge ------------------------------ */

#if defined(__EMSCRIPTEN__)
EM_JS(int, mt_js_storage_get, (const char *key, char *out, int cap), {
  try {
    var h = (Module.HEAPU8 || HEAPU8);
    var mod = globalThis.MTWebStorage;
    if (!mod) return 0;
    var k = mod.readCString(h, key);
    var v = mod.getItem(k);
    if (v === null || v === undefined) return 0;
    var res = mod.writeCString(h, out, cap, String(v));
    return res > 0 ? res : -1;
  } catch (e) { return -1; }
});
EM_JS(int, mt_js_storage_set, (const char *key, const char *val, int len), {
  try {
    var h = (Module.HEAPU8 || HEAPU8);
    var mod = globalThis.MTWebStorage;
    if (!mod) return -1;
    var k = mod.readCString(h, key);
    var v = mod.readCStringLen(h, val, len);
    return mod.setItem(k, v) ? 0 : -2;
  } catch (e) { return -2; }
});
#endif

static int web_io_get(void *user, const char *key, char *out, size_t cap) {
    (void)user;
    if (!key || !out || cap == 0u)
        return -1;
#if defined(__EMSCRIPTEN__)
    return mt_js_storage_get(key, out, (int)cap);
#else
    (void)key;
    out[0] = '\0';
    return 0;
#endif
}

static int web_io_set(void *user, const char *key, const char *data, size_t len) {
    (void)user;
    if (!key || !data)
        return -1;
#if defined(__EMSCRIPTEN__)
    return mt_js_storage_set(key, data, (int)len) == 0 ? 0 : -1;
#else
    (void)key;
    (void)data;
    (void)len;
    return 0;
#endif
}

static app_web_storage_io g_web_io = { NULL, web_io_get, web_io_set };

/* ------------------------------- helpers ------------------------------- */

static void rt_rc_to_fc(const mt_rc_frame *in, fc_rc_input *out) {
    int i;
    if (!in || !out)
        return;
    memset(out, 0, sizeof(*out));
    out->rc_us[0] = in->rc_us[0];
    out->rc_us[1] = in->rc_us[1];
    out->rc_us[2] = in->rc_us[3];
    out->rc_us[3] = in->rc_us[2];
    for (i = 4; i < 16; i++)
        out->rc_us[i] = in->rc_us[i];
    for (i = 0; i < 16; i++)
        out->switch_state[i] = in->switch_state[i];
    out->channel_count = in->channel_count ? in->channel_count : 16u;
}

static void rt_neutral_rc(fc_rc_input *out) {
    int i;
    memset(out, 0, sizeof(*out));
    for (i = 0; i < 16; i++)
        out->rc_us[i] = 1500u;
    out->rc_us[2] = 1000u;
    out->rc_us[4] = 1000u;
    out->channel_count = 16u;
}

static void rt_build_rr_camera(rr_camera *cam, const mt_cam_view *v, const mt_lens_desc *lens,
                               const mt_cam_rig *rig, int width, int height) {
    float aspect = (width > 0 && height > 0) ? (float)width / (float)height : 1.0f;
    float near_m = (v->near_m > 0.0f) ? v->near_m : MT_CAM_NEAR_M;
    float far_m = (v->far_m > near_m) ? v->far_m : MT_CAM_FAR_M;
    float fov = (v->hfov_deg > 1.0f && v->hfov_deg < 179.0f) ? v->hfov_deg
                                                              : MT_CAM_HFOV_DEFAULT_DEG;
    float fovx = fov * (MT_WEB_PI / 180.0f);
    float fy = 1.0f / mt_tan(fovx * 0.5f);
    mt_vec3 fwd_local;
    mt_vec3 fwd;
    memset(cam, 0, sizeof(*cam));
    memcpy(cam->view, v->view, sizeof(cam->view));
    cam->proj[0] = fy / aspect;
    cam->proj[5] = fy;
    cam->proj[10] = -(far_m + near_m) / (far_m - near_m);
    cam->proj[11] = -1.0f;
    cam->proj[14] = -2.0f * far_m * near_m / (far_m - near_m);
    cam->fov_deg = fov;
    cam->cam_tilt_deg = rig ? rig->tilt_deg : 0.0f;
    cam->lens_k1 = lens ? lens->k1 : 0.0f;
    cam->lens_k2 = lens ? lens->k2 : 0.0f;
    cam->pos = v->pos;
    fwd_local.x = 0.0f;
    fwd_local.y = 0.0f;
    fwd_local.z = -1.0f;
    mt_quat_rotate_vec3(&fwd, v->rot, fwd_local);
    cam->forward = fwd;
    cam->near_m = near_m;
    cam->far_m = far_m;
    cam->aspect = aspect;
}

/* ------------------------------- UI/HID ------------------------------- */

/* T-248 / D-6: UI показывает имя реально загруженного уровня и пресета. */
static void rt_ui_apply_level(void) {
    ui_level_desc lv;
    const char *nm;
    if (!g_rt.ui || !g_rt.ui_ready)
        return;
    memset(&lv, 0, sizeof(lv));
    if (g_rt.have_level && g_rt.level_info.name[0]) {
        nm = g_rt.level_info.name;
        snprintf(lv.id, sizeof(lv.id), "%s", "web_level");
        snprintf(lv.name, sizeof(lv.name), "%s", nm);
        snprintf(lv.name_ru, sizeof(lv.name_ru), "%s", nm);
        snprintf(lv.name_en, sizeof(lv.name_en), "%s", nm);
    } else {
        snprintf(lv.id, sizeof(lv.id), "%s", "race_ring");
        snprintf(lv.name, sizeof(lv.name), "%s", "Race Ring");
        snprintf(lv.name_ru, sizeof(lv.name_ru), "%s", "Рейс-ринг");
        snprintf(lv.name_en, sizeof(lv.name_en), "%s", "Race Ring");
    }
    snprintf(lv.mode, sizeof(lv.mode), "%s", "freestyle");
    ui_levels_set(g_rt.ui, &lv, 1u);
    g_rt.uist.level_id = 0u;
    g_rt.uist.level_cursor = 0u;
}

static void rt_ui_apply_preset(void) {
    ui_preset_desc pr;
    if (!g_rt.ui || !g_rt.ui_ready)
        return;
    memset(&pr, 0, sizeof(pr));
    if (g_rt.preset_name[0]) {
        snprintf(pr.id, sizeof(pr.id), "%s", "web_preset");
        snprintf(pr.name, sizeof(pr.name), "%s", g_rt.preset_name);
        snprintf(pr.subtitle, sizeof(pr.subtitle), "%s", g_rt.preset_sub);
    } else {
        snprintf(pr.id, sizeof(pr.id), "%s", "5_freestyle");
        snprintf(pr.name, sizeof(pr.name), "%s", "5\" freestyle");
        snprintf(pr.subtitle, sizeof(pr.subtitle), "%s", "6S 1300 · 51466");
    }
    ui_presets_set(g_rt.ui, &pr, 1u);
    g_rt.uist.drone_preset_id = 0u;
    g_rt.uist.preset_cursor = 0u;
}

/* Извлечь строковое значение JSON (с минимальным разбором escape). */
static int rt_json_read_string(const char *json, size_t len, size_t *pos,
                               char *out, size_t cap) {
    size_t p = *pos;
    size_t n = 0u;
    if (!json || !pos || p >= len || json[p] != '"')
        return 0;
    p++;
    while (p < len) {
        char c = json[p++];
        if (c == '"') {
            if (cap > 0u)
                out[n < cap ? n : cap - 1u] = '\0';
            *pos = p;
            return 1;
        }
        if (c == '\\' && p < len) {
            c = json[p++];
            if (c == 'n') c = '\n';
            else if (c == 'r') c = '\r';
            else if (c == 't') c = '\t';
            else if (c == 'u' && p + 4u <= len) {
                p += 4u;
                c = '?';
            }
        }
        if (cap > 0u && n + 1u < cap)
            out[n++] = c;
    }
    return 0;
}

/* Безопасное копирование строки с гарантированным завершением '\0' и
 * усечением по ёмкости приёмника (без предупреждений format-truncation). */
static void rt_copy_str(char *dst, size_t cap, const char *src) {
    size_t n = 0u;
    if (!dst || cap == 0u)
        return;
    if (src) {
        while (n + 1u < cap && src[n]) {
            dst[n] = src[n];
            n++;
        }
    }
    dst[n] = '\0';
}

/* Имя и класс пресета из корневых полей JSON (name/class). */
static void rt_preset_meta_from_json(const char *json, size_t len,
                                     char *name, size_t name_cap,
                                     char *sub, size_t sub_cap) {
    size_t p = 0u;
    int depth = 0;
    if (name && name_cap) name[0] = '\0';
    if (sub && sub_cap) sub[0] = '\0';
    if (!json || len == 0u)
        return;
    while (p < len) {
        char c = json[p];
        if (c == '"') {
            char key[64];
            if (!rt_json_read_string(json, len, &p, key, sizeof(key)))
                return;
            while (p < len && (json[p] == ' ' || json[p] == '\n' ||
                               json[p] == '\r' || json[p] == '\t'))
                p++;
            if (p < len && json[p] == ':') {
                p++;
                while (p < len && (json[p] == ' ' || json[p] == '\n' ||
                                   json[p] == '\r' || json[p] == '\t'))
                    p++;
                if (depth == 1 && p < len && json[p] == '"') {
                    char val[256];
                    if (rt_json_read_string(json, len, &p, val, sizeof(val))) {
                        if (name && name_cap && strcmp(key, "name") == 0)
                            rt_copy_str(name, name_cap, val);
                        else if (sub && sub_cap && strcmp(key, "class") == 0)
                            rt_copy_str(sub, sub_cap, val);
                    }
                }
            }
            continue;
        }
        if (c == '{') depth++;
        else if (c == '}') depth--;
        p++;
    }
}

static int rt_setup_ui(int width, int height) {
    (void)ui_config_defaults(&g_rt.ucfg);
    g_rt.ucfg.width = (uint32_t)(width > 0 ? width : 1280);
    g_rt.ucfg.height = (uint32_t)(height > 0 ? height : 720);
    g_rt.ucfg.lang = UI_LANG_RU;
    g_rt.ucfg.flags = 0u;
    g_rt.ucfg.initial_screen = UI_SCREEN_MAIN;
    g_rt.ucfg.osd_alpha_permille = 800u;
    g_rt.ui = ui_create(&g_rt.ucfg, NULL);
    if (!g_rt.ui) {
        rt_set_error("ui_create failed");
        return MT_WEB_RT_ERR_STATE;
    }
    g_rt.ui_ready = 1;
    if (ui_state_init(g_rt.ui, &g_rt.uist) != UI_OK) {
        g_rt.ui_ready = 0;
        rt_set_error("ui_state_init failed");
        return MT_WEB_RT_ERR_STATE;
    }
    rt_ui_apply_level();
    rt_ui_apply_preset();
    g_rt.uist.level_id = 0u;
    g_rt.uist.level_cursor = 0u;
    g_rt.uist.drone_preset_id = 0u;
    g_rt.uist.preset_cursor = 0u;
    if (ui_settings_apply(g_rt.ui, &g_rt.uist, &g_rt.storage.ui) != UI_OK) {
        rt_set_error("ui_settings_apply failed");
        return MT_WEB_RT_ERR_CONFIG;
    }
    ui_gfx_set(g_rt.ui, &g_rt.storage.gfx);
    return MT_WEB_RT_OK;
}

static int rt_setup_hid(void) {
    hid_device_config cfg;
    if (hid_init() != 0) {
        rt_set_error("hid_init failed");
        return MT_WEB_RT_ERR_STATE;
    }
    {
        hid_profile prof;
        if (g_rt.storage.have_hid) {
            prof = g_rt.storage.hid;
        } else {
            hid__default_profile(&prof);
        }
        /* Дефолтный/браузерный профиль не содержит свитчей: добавляем ARM на
         * кнопку 0 (кнопка A геймпада / клавиша «1» в клавиатурном fallback)
         * → AUX1 (канонический канал 4), иначе FC не армится во free-flight. */
        if (prof.switch_count == 0u) {
            hid_switch_cfg *sw = &prof.switches[0];
            memset(sw, 0, sizeof(*sw));
            strcpy(sw->name, "arm");
            sw->source = 1u; /* button */
            sw->index = 0u;
            sw->positions = 2u;
            sw->aux_channel = 0u; /* canonical channel 4 = AUX1 */
            sw->threshold_milli[0] = 0;
            sw->threshold_milli[1] = 500;
            prof.switch_count = 1u;
        }
        (void)hid_set_profile(&prof);
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = (uint32_t)sizeof(cfg);
    cfg.channels = 16u;
    cfg.poll_hz = 1000u;
    cfg.backend = HID_BACKEND_AUTO;
    cfg.flags = HID_OPEN_KEYBOARD_FALLBACK | HID_OPEN_AUTO_RECONNECT;
    cfg.read_timeout_ms = 1u;
    if (hid_open(HID_DEVICE_ANY, &cfg) == 0) {
        hid_status hs;
        memset(&hs, 0, sizeof(hs));
        hs.struct_size = (uint32_t)sizeof(hs);
        hid_get_status(&hs);
        g_rt.input_source = (int)hs.backend;
    } else {
        g_rt.input_source = (int)HID_BACKEND_KEYBOARD;
    }
    g_rt.hid_ready = 1;
    return MT_WEB_RT_OK;
}

/* --------------------------- assets (memory) -------------------------- */

int mt_web_rt_asset_submit(int kind, const void *data, size_t len) {
    uint8_t *copy;
    if (kind < 0 || kind > 10 || !data || len == 0u)
        return MT_WEB_RT_ERR_INVALID;
    copy = (uint8_t *)malloc(len);
    if (!copy)
        return MT_WEB_RT_ERR_NOMEM;
    memcpy(copy, data, len);
    free(g_asset_buf[kind]);
    g_asset_buf[kind] = copy;
    g_asset_len[kind] = len;
    g_asset_cap[kind] = len;
    return MT_WEB_RT_OK;
}

static int upload_rgba8_rt(int w, int h, const uint8_t *rgba, mt_id_t *out_id,
                           uint32_t *vram) {
    rr_texture_desc d;
    memset(&d, 0, sizeof(d));
    d.struct_size = (uint32_t)sizeof(d);
    d.width = w;
    d.height = h;
    d.format = (uint32_t)RR_TEX_RGBA8;
    d.flags = RR_TEX_FILTER_NEAREST | RR_TEX_WRAP_CLAMP;
    d.mip_count = 1u;
    d.pixels = rgba;
    d.pixels_size = (size_t)w * (size_t)h * 4u;
    if (rr_upload_texture(&d, out_id) != MT_OK)
        return -1;
    if (vram)
        *vram += (uint32_t)d.pixels_size;
    return 0;
}

/* kind 9 = panels 128x32 RGBA4444, kind 10 = icons 128x128 RGBA4444. */
static int apply_collection_asset(int kind, int w, int h, mt_id_t *out_tex, uint32_t *vram) {
    uint8_t *rgba;
    size_t pixels = (size_t)w * (size_t)h;
    size_t i;
    if (!g_asset_buf[kind] || g_asset_len[kind] != pixels * 2u)
        return -1;
    rgba = (uint8_t *)malloc(pixels * 4u);
    if (!rgba)
        return -1;
    for (i = 0u; i < pixels; i++) {
        uint32_t v = (uint32_t)g_asset_buf[kind][i * 2u] |
                     ((uint32_t)g_asset_buf[kind][i * 2u + 1u] << 8);
        rgba[i * 4u + 0u] = (uint8_t)(((v >> 12) & 0xFu) * 17u);
        rgba[i * 4u + 1u] = (uint8_t)(((v >> 8) & 0xFu) * 17u);
        rgba[i * 4u + 2u] = (uint8_t)(((v >> 4) & 0xFu) * 17u);
        rgba[i * 4u + 3u] = (uint8_t)((v & 0xFu) * 17u);
    }
    if (upload_rgba8_rt(w, h, rgba, out_tex, vram) != 0) {
        free(rgba);
        return -1;
    }
    free(rgba);
    return 0;
}

int mt_web_rt_assets_apply(void) {
    rr_ui_font_strike strikes[APP_UI_STRIKE_COUNT];
    uint32_t vram = 0u;
    int i;
    int complete = 1;
    if (!g_rt.gl_ready || !g_rt.ui)
        return MT_WEB_RT_ERR_STATE;
    for (i = 0; i < APP_UI_STRIKE_COUNT; i++) {
        if (!g_asset_buf[i])
            complete = 0;
    }
    if (!complete || !g_asset_buf[9] || !g_asset_buf[10]) {
        rt_set_error("ui assets incomplete");
        return MT_WEB_RT_ERR_STATE;
    }
    g_rt.assets_apply_attempted = 1;
    memset(&g_rt.assets, 0, sizeof(g_rt.assets));
    memset(strikes, 0, sizeof(strikes));
    for (i = 0; i < APP_UI_STRIKE_COUNT; i++) {
        const ui_font_strike_data *s = &ui_font_strikes[i];
        size_t expect = (size_t)s->atlas_w * (size_t)s->atlas_h;
        uint8_t *rgba;
        size_t p;
        if (g_asset_len[i] != expect) {
            rt_set_error("strike %d size mismatch", i);
            return MT_WEB_RT_ERR_INVALID;
        }
        rgba = (uint8_t *)malloc(expect * 4u);
        if (!rgba)
            return MT_WEB_RT_ERR_NOMEM;
        for (p = 0u; p < expect; p++) {
            rgba[p * 4u + 0u] = 255u;
            rgba[p * 4u + 1u] = 255u;
            rgba[p * 4u + 2u] = 255u;
            rgba[p * 4u + 3u] = g_asset_buf[i][p];
        }
        if (upload_rgba8_rt(s->atlas_w, s->atlas_h, rgba, &g_rt.assets.tex_strike[i],
                            &vram) != 0) {
            free(rgba);
            rt_set_error("upload strike %d failed", i);
            return MT_WEB_RT_ERR_GL;
        }
        free(rgba);
        strikes[i].texture = g_rt.assets.tex_strike[i];
        strikes[i].atlas_w = s->atlas_w;
        strikes[i].atlas_h = s->atlas_h;
        strikes[i].cell_w = s->cell_w;
        strikes[i].cell_h = s->cell_h;
        strikes[i].origin_x = s->origin_x;
        strikes[i].origin_y = s->origin_y;
        strikes[i].line_height = s->line_height;
        strikes[i].letter_spacing_px = s->letter_spacing_px;
        strikes[i].charset = ui_font_charset;
        strikes[i].charset_count = ui_font_charset_count;
        strikes[i].advance = s->advance;
        strikes[i].col = s->col;
        strikes[i].row = s->row;
    }
    if (apply_collection_asset(9, 128, 32, &g_rt.assets.tex_panels, &vram) != 0) {
        rt_set_error("panels upload failed");
        return MT_WEB_RT_ERR_GL;
    }
    if (apply_collection_asset(10, 128, 128, &g_rt.assets.tex_icons, &vram) != 0) {
        rt_set_error("icons upload failed");
        return MT_WEB_RT_ERR_GL;
    }
    g_rt.assets.vram_bytes = vram;
    g_rt.assets.files_ok = 1;
    if (rr__ui_font_register(strikes, APP_UI_STRIKE_COUNT) != 0) {
        rt_set_error("rr__ui_font_register failed");
        return MT_WEB_RT_ERR_GL;
    }
    g_rt.assets.gl_uploaded = 1;
    app_ui_assets_apply_theme(&g_rt.assets, g_rt.ui);
    return MT_WEB_RT_OK;
}

/* ------------------------------ GL / RR ------------------------------- */

int mt_web_rt_init(int width, int height, int quality_low) {
    mt_window_desc wd;
    mt_gl_desc gd;
    rr_config rc;
    rr_gl_api api;
    mt_status rst;
    int w = width > 0 ? width : 1280;
    int h = height > 0 ? height : 720;
    int rcst;
#if !defined(__EMSCRIPTEN__)
    (void)quality_low;
#endif
    if (g_rt.initialized) {
        if (g_rt.width != w || g_rt.height != h)
            return mt_web_rt_resize(w, h);
        return MT_WEB_RT_OK;
    }
    memset(&g_rt, 0, sizeof(g_rt));
    memset(g_asset_buf, 0, sizeof(g_asset_buf));
    memset(g_asset_len, 0, sizeof(g_asset_len));
    app_web_storage_init(&g_rt.storage);
    g_rt.width = w;
    g_rt.height = h;
    g_rt.storage_bound = 1;
    g_rt.font_rev = 0xFFFFFFFFu;
    if (mt_platform_init() != 0) {
        rt_set_error("mt_platform_init failed");
        return MT_WEB_RT_ERR_GL;
    }
    memset(&wd, 0, sizeof(wd));
    wd.title = "FuckPV";
    wd.width = w;
    wd.height = h;
    if (mt_window_create(&wd, &g_rt.win) != MT_OK || !g_rt.win) {
        rt_set_error("mt_window_create failed");
        return MT_WEB_RT_ERR_GL;
    }
    memset(&gd, 0, sizeof(gd));
    gd.struct_size = (uint32_t)sizeof(gd);
#if defined(__EMSCRIPTEN__)
    gd.webgl = 1u;
    gd.opengl_major = 2u;
    gd.opengl_minor = 0u;
#else
    gd.webgl = 0u;
    gd.opengl_major = 2u;
    gd.opengl_minor = 1u;
#endif
    if (mt_gl_create(g_rt.win, &gd, &g_rt.gl) != MT_OK || !g_rt.gl) {
        rt_set_error("GL/WebGL context creation failed");
        return MT_WEB_RT_ERR_GL;
    }
    memset(&api, 0, sizeof(api));
    rst = (mt_status)rr_gl_api_load(&api);
    if (rst != MT_OK) {
        rt_set_error("rr_gl_api_load: %s", rr_last_error());
        return MT_WEB_RT_ERR_GL;
    }
    rst = (mt_status)rr__core_bind_gl(&api);
    if (rst != MT_OK) {
        rt_set_error("rr__core_bind_gl: %s", rr_last_error());
        return MT_WEB_RT_ERR_GL;
    }
    memset(&rc, 0, sizeof(rc));
    rc.struct_size = (uint32_t)sizeof(rc);
    rc.window = g_rt.win;
    rc.gl = g_rt.gl;
#if defined(__EMSCRIPTEN__)
    rc.dialect = RR_SHADER_ES100;
    rc.quality = quality_low ? RR_QUALITY_LOW : RR_QUALITY_MEDIUM;
    rc.internal_scale_pct = 75;
#else
    rc.dialect = RR_SHADER_GLSL120;
    rc.quality = RR_QUALITY_MEDIUM;
    rc.internal_scale_pct = 100;
#endif
    rc.flags = 0u;
    rc.width = w;
    rc.height = h;
    rst = rr_init(&rc);
    if (rst != MT_OK) {
        rt_set_error("rr_init: %s", rr_last_error());
        return MT_WEB_RT_ERR_GL;
    }
    g_rt.gl_ready = 1;
    /* Browser storage (localStorage) before applying UI settings. */
    (void)mt_web_rt_settings_load();
    rcst = rt_setup_ui(w, h);
    if (rcst != MT_WEB_RT_OK) {
        rt_set_error("ui setup failed");
        return rcst;
    }
    rcst = rt_setup_hid();
    if (rcst != MT_WEB_RT_OK)
        return rcst;
    mt_lens_default(&g_rt.lens);
    {
        char lerr[128];
        (void)mt_lens_solve(&g_rt.lens, lerr, sizeof(lerr));
    }
    memset(&g_rt.rig, 0, sizeof(g_rt.rig));
    g_rt.rig.tilt_deg = MT_CAM_TILT_DEFAULT_DEG;
    mt_cam_vib_init(&g_rt.vib);
    mt_vl_config_default(&g_rt.vl_cfg);
    mt_vl_state_init(&g_rt.vl_state);
    mt_vl_home_default(&g_rt.home);
    mt_default_desc(&g_rt.desc);
    g_rt.initialized = 1;
    return MT_WEB_RT_OK;
}

void mt_web_rt_shutdown(void) {
    int i;
    if (g_rt.started) {
        (void)mt_web_rt_settings_save();
    }
    if (g_rt.fc)
        fc_destroy(g_rt.fc);
    if (g_rt.world)
        cp_destroy(g_rt.world);
    if (g_rt.ui)
        ui_destroy(g_rt.ui);
    if (g_rt.hid_ready)
        hid_shutdown();
    rr_shutdown();
    if (g_rt.gl_ready) {
        (void)rr__core_unbind_gl();
        rr__ui_font_reset();
    }
    if (g_rt.gl)
        mt_gl_destroy(g_rt.gl);
    if (g_rt.win)
        mt_window_destroy(g_rt.win);
    mt_platform_shutdown();
    for (i = 0; i < 11; i++) {
        free(g_asset_buf[i]);
        g_asset_buf[i] = NULL;
        g_asset_len[i] = 0u;
    }
    memset(&g_rt, 0, sizeof(g_rt));
}

int mt_web_rt_resize(int width, int height) {
    if (!g_rt.initialized || width <= 0 || height <= 0)
        return MT_WEB_RT_ERR_INVALID;
    if (width == g_rt.width && height == g_rt.height)
        return MT_WEB_RT_OK;
    if (g_rt.gl_ready) {
        if (rr_resize(width, height) != MT_OK) {
            rt_set_error("rr_resize: %s", rr_last_error());
            return MT_WEB_RT_ERR_GL;
        }
    }
    g_rt.width = width;
    g_rt.height = height;
    if (g_rt.ui_ready) {
        /* ui_config пересоздание не требуется: кадр получает width/height. */
    }
    return MT_WEB_RT_OK;
}

int mt_web_rt_active(void) { return g_rt.initialized; }
int mt_web_rt_ready(void) { return g_rt.initialized && g_rt.started ? 1 : 0; }
int mt_web_rt_level_ready(void) { return g_rt.have_level ? 1 : 0; }
int mt_web_rt_flight_active(void) { return g_rt.flight ? 1 : 0; }

int mt_web_rt_set_preset(const char *json, size_t len) {
    cp_desc desc;
    mt_preset_video_link pvl;
    char err[160];
    if (!json || len == 0u)
        return MT_WEB_RT_ERR_INVALID;
    if (mt_preset_load_text(json, len, &desc, err, sizeof(err)) != MT_OK) {
        rt_set_error("preset: %s", err);
        return MT_WEB_RT_ERR_CONFIG;
    }
    (void)mt_preset_video_link_default(&pvl);
    (void)mt_preset_load_video_link_text(json, len, &pvl, err, sizeof(err));
    g_rt.desc = desc;
    g_rt.pvl = pvl;
    g_rt.have_preset = 1;
    g_rt.preset_name[0] = '\0';
    g_rt.preset_sub[0] = '\0';
    rt_preset_meta_from_json(json, len, g_rt.preset_name, sizeof(g_rt.preset_name),
                             g_rt.preset_sub, sizeof(g_rt.preset_sub));
    rt_ui_apply_preset();
    return MT_WEB_RT_OK;
}

int mt_web_rt_set_level(rr_level_gpu *lvl, const void *bytes, size_t size, uint32_t level_id) {
    if (!lvl)
        return MT_WEB_RT_ERR_INVALID;
    if (!g_rt.initialized)
        return MT_WEB_RT_ERR_STATE;
    if (g_rt.gl_ready) {
        mt_status st = rr_upload_level(lvl);
        if (st != MT_OK) {
            rt_set_error("rr_upload_level: %s", rr_last_error());
            return MT_WEB_RT_ERR_GL;
        }
    }
    memset(&g_rt.level_info, 0, sizeof(g_rt.level_info));
    g_rt.level_info.struct_size = (uint32_t)sizeof(g_rt.level_info);
    (void)rr_level_info_get(lvl, &g_rt.level_info);
    g_rt.level = lvl;
    /* T-248 / D-3: rr_render_frame проверяет level_id против rr_level_id()
     * (id из content_hash), а не счётчик ABI уровня. */
    g_rt.level_id = rr_level_id();
    if (g_rt.level_id == 0u)
        g_rt.level_id = level_id;
    g_rt.have_level = 1;
    if (bytes && size > 0u) {
        if (mt_vl_home_from_mtlvl(bytes, size, MT_VL_SPAWN_ANY, &g_rt.home) == MT_OK)
            g_rt.have_home = 1;
    }
    rt_ui_apply_level();
    return MT_WEB_RT_OK;
}

static int rt_build_scene(void) {
    cp_desc desc;
    cp_desc desc_sp;
    mt_vl_home home;
    mt_vec3 grounded;
    char err[200];
    uint32_t ncoll = 0u;
    cp_world *nw;
    fc_config fcfg;
    if (!g_rt.have_level || !g_rt.level)
        return MT_WEB_RT_ERR_STATE;
    desc = g_rt.desc;
    mt_vl_config_default(&g_rt.vl_cfg);
    if (g_rt.have_preset)
        mt_vl_config_apply_preset(&g_rt.vl_cfg, &g_rt.pvl);
    g_rt.vl_cfg.feature_mask = mt_post_feature_mask(MT_POST_HIGH);
    if (g_rt.have_home) {
        home = g_rt.home;
    } else if (mt_vl_home_from_cp_desc(&desc, &home) != MT_OK) {
        mt_vl_home_default(&home);
    }
    grounded = home.pos;
    /* Посадка спавна на опору: луч вниз по COLL уровня. */
    {
        float origin[3];
        const float dir[3] = {0.0f, -1.0f, 0.0f};
        rr_ray_hit hit;
        origin[0] = home.pos.x;
        origin[1] = home.pos.y + 2.0f;
        origin[2] = home.pos.z;
        memset(&hit, 0, sizeof(hit));
        hit.struct_size = (uint32_t)sizeof(hit);
        if (rr_level_raycast(g_rt.level, origin, dir, 200.0f, &hit) == (mt_status)RR_OK) {
            grounded.y = origin[1] - hit.t + desc.body.body_radius_m;
        }
    }
    home.pos = grounded;
    g_rt.home = home;
    desc_sp = desc;
    desc_sp.spawn_pos = home.pos;
    desc_sp.spawn_rot = home.rot;
    if (cp_validate(&desc_sp, err, sizeof(err)) != MT_OK) {
        rt_set_error("grounded spawn invalid: %s", err);
        return MT_WEB_RT_ERR_CONFIG;
    }
    desc = desc_sp;
    g_rt.desc = desc;
    mt_sim_fc_default_config(&desc, desc.master_seed, &fcfg);
    fcfg.osd.mode = (uint8_t)FC_OSD_MODE_MAX7456;
    fcfg.osd.cols = (uint8_t)FC_OSD_COLS;
    fcfg.osd.rows = (uint8_t)FC_OSD_ROWS;
    fcfg.osd.video_system = (uint8_t)FC_VIDEO_PAL;
    fcfg.osd.framerate_hz = 12u;
    fcfg.osd.invert = 0u;
    fcfg.osd.los = 0u;
    if (fc_validate_config(&fcfg, err, sizeof(err)) < 0) {
        rt_set_error("fc_validate_config: %s", err);
        return MT_WEB_RT_ERR_CONFIG;
    }
    nw = cp_create(&desc, NULL);
    if (!nw) {
        rt_set_error("cp_create failed");
        return MT_WEB_RT_ERR_NOMEM;
    }
    if (app_level_colliders_apply(nw, g_rt.level, &ncoll) < 0) {
        cp_destroy(nw);
        rt_set_error("level colliders failed");
        return MT_WEB_RT_ERR_CONFIG;
    }
    cp_reset(nw, &desc, desc.master_seed);
    if (g_rt.world)
        cp_destroy(g_rt.world);
    g_rt.world = nw;
    if (!g_rt.fc) {
        g_rt.fc = fc_create(&fcfg, NULL);
        if (!g_rt.fc) {
            rt_set_error("fc_create failed");
            return MT_WEB_RT_ERR_NOMEM;
        }
    } else {
        fc_reset(g_rt.fc, &fcfg);
    }
    g_rt.fcfg = fcfg;
    g_rt.have_out = 0;
    g_rt.fc_tick = 0u;
    g_rt.tick = 0u;
    g_rt.acc = 0.0f;
    g_rt.sim_time_s = 0.0f;
    g_rt.font_rev = 0xFFFFFFFFu;
    g_rt.font_loaded = 0;
    memset(&g_rt.fcout, 0, sizeof(g_rt.fcout));
    cp_get_state(g_rt.world, &g_rt.st);
    {
        fc_rc_input rc0;
        rt_neutral_rc(&rc0);
        fc_set_rc(g_rt.fc, &rc0);
    }
    mt_vl_state_init(&g_rt.vl_state);
    mt_cam_vib_init(&g_rt.vib);
    (void)desc_sp;
    g_rt.started = 1;
    return MT_WEB_RT_OK;
}

int mt_web_rt_start(void) {
    int rc;
    if (!g_rt.initialized)
        return MT_WEB_RT_ERR_STATE;
    rc = rt_build_scene();
    if (rc != MT_WEB_RT_OK)
        return rc;
    g_rt.flight = 1;
    if (g_rt.ui_ready) {
        (void)ui_go(g_rt.ui, &g_rt.uist, UI_SCREEN_FLIGHT, (mt_tick_t)g_rt.tick);
    }
    return MT_WEB_RT_OK;
}

/* ------------------------------- frame -------------------------------- */

static void rt_sim_tick(void) {
    mt_input_tick_sample ts;
    mt_rc_frame rf;
    fc_rc_input fc_rc;
    cp_esc_input in;
    fc_sensors fs;
    int ok = 0;
    if (g_rt.hid_ready) {
#if defined(__EMSCRIPTEN__)
        (void)hid__web_poll();
#endif
        memset(&ts, 0, sizeof(ts));
        memset(&rf, 0, sizeof(rf));
        if (hid_tick_begin((mt_tick_t)g_rt.tick, &ts) == 0) {
            hid_to_rc(&ts, &rf);
            ok = 1;
        }
        if (!ok) {
            rt_neutral_rc(&fc_rc);
        } else {
            rt_rc_to_fc(&rf, &fc_rc);
        }
    } else {
        rt_neutral_rc(&fc_rc);
    }
    if (g_rt.fc)
        fc_set_rc(g_rt.fc, &fc_rc);
    memset(&in, 0, sizeof(in));
    if (g_rt.have_out) {
        int k;
        for (k = 0; k < 4; k++)
            in.dshot[k] = g_rt.fcout.dshot[k];
        in.dshot_valid = 0x0Fu;
    }
    cp_step(g_rt.world, &in, &g_rt.st);
    if (g_rt.fc) {
        mt_sim_fc_fill_sensors(&g_rt.st, g_rt.fc_tick, &fs);
        fc_step(g_rt.fc, &fs, &g_rt.fcout);
        g_rt.have_out = 1;
        g_rt.fc_tick++;
    }
    g_rt.tick++;
    if (g_rt.tick % 8000u == 0u)
        g_rt.sim_time_s += 1.0f;
}

static void rt_osd_sync(int *osd_cells) {
    const fc_osd_frame *ofr;
    int r, c;
    size_t fsz = 0u;
    *osd_cells = 0;
    if (!g_rt.fc)
        return;
    ofr = fc_osd_get(g_rt.fc);
    if (!ofr)
        return;
    if (ofr->font_rev != g_rt.font_rev) {
        const uint8_t *font = fc_osd_font(g_rt.fc, &fsz);
        if (font && fsz == (size_t)FC_OSD_FONT_BYTES) {
            if (rr_osd_set_font(font, fsz) == (mt_status)RR_OK) {
                g_rt.font_rev = ofr->font_rev;
                g_rt.font_loaded = 1;
            }
        }
    }
    if (g_rt.gl_ready) {
        (void)rr_osd_upload(ofr);
        rr_osd_set_invert((uint8_t)((ofr->flags & FC_OSD_FLAG_INVERT) ? 1u : 0u));
    }
    for (r = 0; r < FC_OSD_ROWS; r++) {
        for (c = 0; c < FC_OSD_COLS; c++) {
            if (ofr->ch[r][c] != 0x20u && ofr->ch[r][c] != 0u)
                (*osd_cells)++;
        }
    }
}

static int rt_build_ui(int width, int height, int *ui_present) {
    ui_frame_in fin;
    ui_input_frame in;
    ui_result r;
    *ui_present = 0;
    if (!g_rt.ui || !g_rt.ui_ready)
        return 1;
    memset(&in, 0, sizeof(in));
    in.struct_size = (uint32_t)sizeof(in);
    in.tick = (mt_tick_t)g_rt.tick;
    in.hid = NULL;
    in.pad_connected = (g_rt.input_source == (int)HID_BACKEND_WEBHID ||
                        g_rt.input_source == (int)HID_BACKEND_GAMEPAD) ? 1u : 0u;
    in.window_focus = 1u;
    (void)ui_update(g_rt.ui, &g_rt.uist, &in);
    memset(&fin, 0, sizeof(fin));
    fin.struct_size = (uint32_t)sizeof(fin);
    fin.tick = (mt_tick_t)g_rt.tick;
    fin.drone = &g_rt.st;
    fin.osd = g_rt.fc ? fc_osd_get(g_rt.fc) : NULL;
    fin.cells_series = g_rt.desc.powertrain.battery.cells_series;
    fin.units_aviation = g_rt.storage.ui.units;
    fin.flags = UI_FRAME_OSD_VISIBLE | UI_FRAME_DRAW_HINTS;
    if (g_rt.storage.ui.show_hints)
        fin.flags |= (uint8_t)UI_FRAME_DRAW_HINTS;
    fin.perf_fps = g_rt.fps_est ? g_rt.fps_est : 60u;
    fin.width = width;
    fin.height = height;
    r = ui_build(g_rt.ui, &g_rt.uist, &fin);
    if (r != UI_OK) {
        rt_set_error("ui_build failed: %d", (int)r);
        return 0;
    }
    if (g_rt.gl_ready) {
        ui_build_stats st;
        memset(&st, 0, sizeof(st));
        st.struct_size = (uint32_t)sizeof(st);
        ui_build_stats_get(g_rt.ui, &st);
        g_rt.ui_cmds = (int)st.cmds;
        if (st.cmds > 0u) {
            rr_draw_list *dl = rr_draw_list_begin(RR_PASS_UI);
            if (dl) {
                (void)ui_emit(g_rt.ui, dl);
                rr_draw_list_end(dl);
                *ui_present = 1;
            }
        }
    }
    return 1;
}

int mt_web_rt_frame(float dt_s) {
    float steps_f;
    int steps;
    int i;
    int ui_present = 0;
    int osd_cells = 0;
    rr_frame_desc fd;
    mt_cam_vib_in vin;
    mt_cam_view camv;
    const fc_osd_frame *ofr;
    int osd_visible;
    if (!g_rt.initialized || !g_rt.started || !g_rt.flight)
        return MT_WEB_RT_ERR_STATE;
    if (!(dt_s > 0.0f) || dt_s > 0.25f)
        dt_s = 1.0f / 60.0f;
    if (dt_s > 0.0f)
        g_rt.fps_est = (uint32_t)(1.0f / dt_s + 0.5f);
    steps_f = dt_s * (float)MT_WEB_TICK_HZ + g_rt.acc;
    steps = (int)steps_f;
    if (steps > (int)MT_WEB_MAX_STEPS) {
        steps = (int)MT_WEB_MAX_STEPS;
        g_rt.acc = 0.0f;
    } else {
        g_rt.acc = steps_f - (float)steps;
    }
    for (i = 0; i < steps; i++) {
        rt_sim_tick();
    }
    rt_osd_sync(&osd_cells);
    g_rt.osd_cells = osd_cells;
    if (!rt_build_ui(g_rt.width, g_rt.height, &ui_present))
        return MT_WEB_RT_ERR_RENDER;
    memset(&vin, 0, sizeof(vin));
    for (i = 0; i < 4; i++) {
        vin.rpm[i] = g_rt.st.rpm[i];
        vin.motor_cmd[i] = g_rt.st.motor_cmd_applied[i];
    }
    vin.blades = 3;
    vin.contact_flags = g_rt.st.contact_flags;
    vin.armed = (g_rt.fcout.status_flags & FC_STATUS_ARMED) ? 1u : 0u;
    mt_cam_vib_step(&g_rt.vib, &vin, dt_s);
    mt_cam_build_view(&camv, &g_rt.lens, &g_rt.rig, &g_rt.st.pose,
                      &g_rt.st.pose.ang_vel, &g_rt.vib, 60.0f, g_rt.width, g_rt.height);
    memset(&g_rt.vl_frame, 0, sizeof(g_rt.vl_frame));
    (void)mt_vl_update(&g_rt.vl_state, &g_rt.vl_cfg, &g_rt.home, &g_rt.st, g_rt.level,
                       g_rt.sim_time_s, dt_s, &g_rt.vl_frame);
    ofr = g_rt.fc ? fc_osd_get(g_rt.fc) : NULL;
    osd_visible = (ofr && g_rt.font_loaded && g_rt.storage.gfx.osd) ? 1 : 0;
    memset(&fd, 0, sizeof(fd));
    fd.struct_size = (uint32_t)sizeof(fd);
    fd.states = &g_rt.st;
    fd.states_prev = NULL;
    fd.state_count = 1;
    fd.alpha = 0.0f;
    fd.osd = osd_visible ? ofr : NULL;
    rt_build_rr_camera(&fd.cam, &camv, &g_rt.lens, &g_rt.rig, g_rt.width, g_rt.height);
    fd.level_id = g_rt.level_id;
    fd.time_of_day = 12.0f;
    fd.time_s = g_rt.sim_time_s;
    fd.flags = 0u;
    if (fd.osd)
        fd.flags |= RR_FLAG_OSD;
    if (fd.osd && g_rt.storage.gfx.osd_readable)
        fd.flags |= RR_FLAG_OSD_READABLE;
    if (ui_present)
        fd.flags |= RR_FLAG_UI;
    fd.analog = &g_rt.vl_frame.analog;
    fd.motion_x = camv.motion_x;
    fd.motion_y = camv.motion_y;
    fd.roll_shear = camv.roll_shear;
    fd.roll_shift_y = camv.roll_shift_y;
    if (rr_render_frame(&fd) != (mt_status)RR_OK) {
        rt_set_error("rr_render_frame: %s", rr_last_error());
        return MT_WEB_RT_ERR_RENDER;
    }
    mt_gl_swap(g_rt.gl);
    g_rt.frame_no++;
    return MT_WEB_RT_OK;
}

/* ----------------------------- input/API ------------------------------ */

int mt_web_rt_input_report(const void *data, size_t len) {
    if (!data || len == 0u)
        return MT_WEB_RT_ERR_INVALID;
    (void)data;
    (void)len;
    /* JS кладёт отчёт в MTWebInput; hid__web_poll заберёт его на тике. */
    return MT_WEB_RT_OK;
}

int mt_web_rt_request_hid(void) {
    if (!g_rt.hid_ready)
        return MT_WEB_RT_ERR_STATE;
    return hid_request_device() == 0 ? MT_WEB_RT_OK : MT_WEB_RT_ERR_CONFIG;
}

int mt_web_rt_settings_load(void) {
    char err[160];
    int n;
    if (!g_rt.storage_bound)
        return MT_WEB_RT_ERR_STATE;
    n = app_web_storage_load(&g_rt.storage, &g_web_io, err, sizeof(err));
    if (n < 0)
        return MT_WEB_RT_ERR_STORAGE;
    if (g_rt.ui_ready) {
        if (g_rt.storage.have_ui)
            (void)ui_settings_apply(g_rt.ui, &g_rt.uist, &g_rt.storage.ui);
        if (g_rt.storage.have_gfx)
            ui_gfx_set(g_rt.ui, &g_rt.storage.gfx);
        if (g_rt.storage.have_hid && g_rt.hid_ready)
            (void)hid_set_profile(&g_rt.storage.hid);
    }
    return n;
}

int mt_web_rt_settings_save(void) {
    char err[160];
    if (!g_rt.storage_bound)
        return MT_WEB_RT_ERR_STATE;
    if (g_rt.ui_ready) {
        ui_gfx_get(g_rt.ui, &g_rt.storage.gfx);
        ui_settings s;
        if (ui_settings_defaults(&s) == UI_OK) {
            /* ui_state хранит актуальные поля; берём зеркало storage.ui */
        }
    }
    if (app_web_storage_save(&g_rt.storage, &g_web_io, err, sizeof(err)) != 0) {
        rt_set_error("storage save: %s", err);
        return MT_WEB_RT_ERR_STORAGE;
    }
    return MT_WEB_RT_OK;
}

int mt_web_rt_info(int *width, int *height, uint32_t *frames, uint32_t *triangles,
                   float *fps, int *input_source, int *osd_cells, int *ui_cmds,
                   int *assets_loaded, uint32_t *storage_loads, uint32_t *storage_saves) {
    if (width) *width = g_rt.width;
    if (height) *height = g_rt.height;
    if (frames) *frames = g_rt.frame_no;
    if (triangles) *triangles = (uint32_t)g_rt.level_info.tri_count;
    if (fps) *fps = (float)g_rt.fps_est;
    if (input_source) *input_source = g_rt.input_source;
    if (osd_cells) *osd_cells = g_rt.osd_cells;
    if (ui_cmds) *ui_cmds = g_rt.ui_cmds;
    if (assets_loaded) *assets_loaded = g_rt.assets.gl_uploaded ? 1 : 0;
    if (storage_loads) *storage_loads = g_rt.storage.loads;
    if (storage_saves) *storage_saves = g_rt.storage.saves;
    return MT_WEB_RT_OK;
}

uint64_t mt_web_rt_ticks(void) { return g_rt.tick; }
uint32_t mt_web_rt_frame_count(void) { return g_rt.frame_no; }
int mt_web_rt_last_input_source(void) { return g_rt.input_source; }
