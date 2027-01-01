/* mt_web.c — T-229: браузерная WASM-точка входа: приём .mtlvl через fetch-мост.
 *
 * Совместима с desktop и Emscripten/Node: на хосте функции экспортируются как
 * обычные символы, под Emscripten дополнительно помечаются Emscripten KEEPALIVE.
 * Публичный include/mt_api не меняется; загрузчик один — rr_level_load().
 */
#include "mt_web.h"

#include "mt_web_runtime.h"
#include "mt_api/fc_sitl.h"
#include "mt_api/mt_api.h"
#include "mt_api/render_retro.h"

#include <string.h>

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#define MT_WEB_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define MT_WEB_EXPORT
#endif

static rr_level_gpu *g_level;
static mt_web_info g_info;
static int g_loaded;

static void clear_info(void) {
    memset(&g_info, 0, sizeof(g_info));
    g_info.struct_size = (uint32_t)sizeof(g_info);
    g_info.abi_version = MT_WEB_ABI_VERSION;
}

MT_WEB_EXPORT int mt_web_init(void) {
    mt_web_level_unload();
    clear_info();
    return MT_WEB_OK;
}

MT_WEB_EXPORT void mt_web_level_unload(void) {
    if (g_level) {
        rr_level_free(g_level);
        g_level = NULL;
    }
    g_loaded = 0;
    if (g_info.struct_size == (uint32_t)sizeof(g_info)) {
        g_info.loaded = 0u;
        g_info.level_id = 0u;
        g_info.tri_count = 0u;
        g_info.vertex_count = 0u;
        g_info.image_bytes = 0u;
        g_info.content_hash = 0u;
        g_info.source_hash = 0u;
        g_info.format_version = 0u;
        g_info.build_tool_version = 0u;
        g_info.flags = 0u;
        g_info.draw_calls_est = 0u;
        g_info.name[0] = '\0';
    }
}

MT_WEB_EXPORT void mt_web_shutdown(void) {
    mt_web_level_unload();
    mt_web_rt_shutdown();
    clear_info();
}

MT_WEB_EXPORT int mt_web_level_submit(const void *data, size_t size) {
    rr_level_gpu *lvl = NULL;
    rr_level_info info;
    mt_status st;

    if (!data || size == 0u) {
        return MT_WEB_ERR_INVALID;
    }
    if (size > (size_t)MT_WEB_MAX_LEVEL_BYTES) {
        return MT_WEB_ERR_TOO_LARGE;
    }

    /* Предыдущий уровень выгружается до разбора нового (пик памяти). */
    mt_web_level_unload();
    if (g_info.struct_size != (uint32_t)sizeof(g_info)) {
        clear_info();
    }

    st = rr_level_load(data, size, &lvl);
    if (st != (mt_status)RR_OK) {
        switch ((int)st) {
        case (int)RR_ERR_NOMEM:
            return MT_WEB_ERR_NOMEM;
        case (int)RR_ERR_BUDGET:
            return MT_WEB_ERR_BUDGET;
        case (int)RR_ERR_FORMAT:
        case (int)RR_ERR_INVALID:
        case (int)RR_ERR_UNSUPPORTED:
        default:
            return MT_WEB_ERR_FORMAT;
        }
    }
    memset(&info, 0, sizeof(info));
    info.struct_size = (uint32_t)sizeof(info);
    if (rr_level_info_get(lvl, &info) != (mt_status)RR_OK) {
        rr_level_free(lvl);
        return MT_WEB_ERR_FORMAT;
    }

    g_level = lvl;
    g_loaded = 1;
    clear_info();
    g_info.loaded = 1u;
    g_info.level_id = 1u; /* первый загруженный уровень в сессии точки входа */
    g_info.format_version = info.format_version;
    g_info.build_tool_version = info.build_tool_version;
    g_info.flags = info.flags;
    g_info.tri_count = info.tri_count;
    g_info.vertex_count = info.vertex_count;
    g_info.draw_calls_est = info.draw_calls_est;
    g_info.image_bytes = (uint32_t)(size > 0xFFFFFFFFu ? 0xFFFFFFFFu : size);
    g_info.content_hash = info.content_hash;
    g_info.source_hash = info.source_hash;
    memcpy(g_info.name, info.name, sizeof(g_info.name));
    g_info.name[sizeof(g_info.name) - 1u] = '\0';
    if (mt_web_rt_active()) {
        /* T-231: runtime инициализирован — GPU-upload уровня и спавн.
         * Ошибка не отменяет CPU-валидный уровень (код доступен в JS-оболочке
         * через mt_web_last_error и повторный mt_web_runtime_start). */
        if (mt_web_rt_set_level(lvl, data, size, g_info.level_id) != MT_WEB_RT_OK) {
            g_info.flags |= 0x80000000u; /* признак ошибки GPU-upload */
        } else {
            uint32_t lid = rr_level_id();
            if (lid != 0u)
                g_info.level_id = lid; /* T-248 / D-3: id из content_hash */
        }
    }
    return MT_WEB_OK;
}

MT_WEB_EXPORT int mt_web_level_get_info(mt_web_info *out) {
    if (!out || out->struct_size != (uint32_t)sizeof(*out)) {
        return MT_WEB_ERR_INVALID;
    }
    if (!g_loaded || !g_level) {
        return MT_WEB_ERR_STATE;
    }
    *out = g_info;
    out->struct_size = (uint32_t)sizeof(*out);
    return MT_WEB_OK;
}

MT_WEB_EXPORT int mt_web_level_loaded(void) {
    return g_level && g_loaded ? 1 : 0;
}

MT_WEB_EXPORT uint32_t mt_web_level_id(void) {
    return g_loaded ? g_info.level_id : 0u;
}

MT_WEB_EXPORT uint32_t mt_web_level_tri_count(void) {
    return g_loaded ? g_info.tri_count : 0u;
}

MT_WEB_EXPORT uint32_t mt_web_level_vertex_count(void) {
    return g_loaded ? g_info.vertex_count : 0u;
}

MT_WEB_EXPORT uint32_t mt_web_level_image_bytes(void) {
    return g_loaded ? g_info.image_bytes : 0u;
}

MT_WEB_EXPORT uint64_t mt_web_level_content_hash(void) {
    return g_loaded ? g_info.content_hash : 0u;
}

MT_WEB_EXPORT int mt_web_level_name(char *out, size_t cap) {
    size_t n;
    if (!out || cap == 0u) {
        return -1;
    }
    out[0] = '\0';
    if (!g_loaded) {
        return -1;
    }
    n = 0u;
    while (n < sizeof(g_info.name) && g_info.name[n] != '\0') {
        n++;
    }
    if (n >= cap) {
        n = cap - 1u;
    }
    memcpy(out, g_info.name, n);
    out[n] = '\0';
    return (int)n;
}

MT_WEB_EXPORT uint32_t mt_web_max_level_bytes(void) {
    return MT_WEB_MAX_LEVEL_BYTES;
}

MT_WEB_EXPORT uint32_t mt_web_abi_version(void) {
    return MT_WEB_ABI_VERSION;
}

MT_WEB_EXPORT uint32_t mt_web_api_version(void) {
    return (uint32_t)MT_API_VERSION;
}

MT_WEB_EXPORT int mt_web_fc_abi(void) {
    const char *v = fc_version_string();
    uint32_t abi = fc_abi_version();
    if (!v || !v[0] || abi == 0u) {
        return 0;
    }
    return (int)abi;
}

/* --------------------------- T-231: runtime ABI --------------------------- */

static int map_rt_rc(int rc) {
    switch (rc) {
    case MT_WEB_RT_OK: return MT_WEB_OK;
    case MT_WEB_RT_ERR_INVALID: return MT_WEB_ERR_INVALID;
    case MT_WEB_RT_ERR_STATE: return MT_WEB_ERR_STATE;
    case MT_WEB_RT_ERR_GL: return MT_WEB_ERR_GL;
    case MT_WEB_RT_ERR_CONFIG: return MT_WEB_ERR_CONFIG;
    case MT_WEB_RT_ERR_NOMEM: return MT_WEB_ERR_NOMEM;
    case MT_WEB_RT_ERR_RENDER: return MT_WEB_ERR_GL;
    case MT_WEB_RT_ERR_STORAGE: return MT_WEB_ERR_STORAGE;
    default: return MT_WEB_ERR_STATE;
    }
}

MT_WEB_EXPORT int mt_web_runtime_init(int width, int height, int quality_low) {
    return map_rt_rc(mt_web_rt_init(width, height, quality_low));
}

MT_WEB_EXPORT int mt_web_runtime_resize(int width, int height) {
    return map_rt_rc(mt_web_rt_resize(width, height));
}

MT_WEB_EXPORT int mt_web_preset_submit(const void *json, size_t len) {
    return map_rt_rc(mt_web_rt_set_preset((const char *)json, len));
}

MT_WEB_EXPORT int mt_web_runtime_start(void) {
    int rc;
    if (!g_level || !g_loaded)
        return MT_WEB_ERR_STATE;
    if (mt_web_rt_level_ready() == 0) {
        /* повторная попытка привязки уровня, если submit был до init runtime */
        if (mt_web_rt_set_level(g_level, NULL, 0u, g_info.level_id) != MT_WEB_RT_OK)
            return map_rt_rc(MT_WEB_RT_ERR_GL);
    }
    {
        uint32_t lid = rr_level_id();
        if (lid != 0u)
            g_info.level_id = lid;
    }
    rc = mt_web_rt_start();
    return map_rt_rc(rc);
}

MT_WEB_EXPORT int mt_web_frame(float dt_s) {
    return map_rt_rc(mt_web_rt_frame(dt_s));
}

MT_WEB_EXPORT int mt_web_asset_submit(int kind, const void *data, size_t len) {
    int rc = mt_web_rt_asset_submit(kind, data, len);
    if (rc == MT_WEB_RT_OK && mt_web_rt_ready() != 0) {
        /* попытка применить ассеты, если все 11 частей уже получены */
        (void)mt_web_rt_assets_apply();
    }
    return map_rt_rc(rc);
}

MT_WEB_EXPORT int mt_web_assets_apply(void) {
    return map_rt_rc(mt_web_rt_assets_apply());
}

MT_WEB_EXPORT int mt_web_request_hid(void) {
    return map_rt_rc(mt_web_rt_request_hid());
}

MT_WEB_EXPORT int mt_web_settings_load(void) {
    return map_rt_rc(mt_web_rt_settings_load());
}

MT_WEB_EXPORT int mt_web_settings_save(void) {
    return map_rt_rc(mt_web_rt_settings_save());
}

MT_WEB_EXPORT int mt_web_get_status(mt_web_status *out) {
    mt_web_status s;
    if (!out || out->struct_size != (uint32_t)sizeof(*out)) {
        return MT_WEB_ERR_INVALID;
    }
    memset(&s, 0, sizeof(s));
    s.struct_size = (uint32_t)sizeof(s);
    (void)mt_web_rt_info(&s.width, &s.height, &s.frames, &s.triangles, &s.fps,
                         &s.input_source, &s.osd_cells, &s.ui_cmds, &s.assets_loaded,
                         &s.storage_loads, &s.storage_saves);
    s.ticks = (uint32_t)mt_web_rt_ticks();
    s.flight_active = mt_web_rt_flight_active();
    s.level_ready = mt_web_rt_level_ready();
    *out = s;
    out->struct_size = (uint32_t)sizeof(*out);
    return MT_WEB_OK;
}

MT_WEB_EXPORT int mt_web_last_error(char *out, size_t cap) {
    const char *e = mt_web_rt_last_error();
    size_t n;
    if (!out || cap == 0u)
        return -1;
    out[0] = '\0';
    if (!e || !e[0])
        return 0;
    n = strlen(e);
    if (n >= cap)
        n = cap - 1u;
    memcpy(out, e, n);
    out[n] = '\0';
    return (int)n;
}

MT_WEB_EXPORT uint32_t mt_web_frame_count(void) {
    return mt_web_rt_frame_count();
}

MT_WEB_EXPORT uint64_t mt_web_tick_count(void) {
    return mt_web_rt_ticks();
}

/* --------------------------- T-250: UI parity -------------------------- */

MT_WEB_EXPORT int mt_web_runtime_menu_start(void) {
    return map_rt_rc(mt_web_rt_menu_start());
}

MT_WEB_EXPORT int mt_web_catalog_reset(void) {
    return map_rt_rc(mt_web_rt_catalog_reset());
}

MT_WEB_EXPORT int mt_web_level_add(const char *id, const char *name_ru, const char *name_en,
                                   const char *desc_ru, const char *desc_en, const char *path) {
    return map_rt_rc(mt_web_rt_level_add(id, name_ru, name_en, desc_ru, desc_en, path));
}

MT_WEB_EXPORT int mt_web_preset_add(const char *id, const char *name, const char *subtitle,
                                    const char *meta_ru, const char *meta_en, const char *path) {
    return map_rt_rc(mt_web_rt_preset_add(id, name, subtitle, meta_ru, meta_en, path));
}

MT_WEB_EXPORT int mt_web_select_level_path(const char *path) {
    return map_rt_rc(mt_web_rt_select_level_path(path));
}

MT_WEB_EXPORT int mt_web_parity_render_cam(float x, float y, float z, float yaw_deg,
                                           float pitch_deg, float fov_deg) {
    return map_rt_rc(mt_web_rt_parity_render_cam(x, y, z, yaw_deg, pitch_deg, fov_deg));
}

MT_WEB_EXPORT int mt_web_ui_select(int level_idx, int preset_idx) {
    return map_rt_rc(mt_web_rt_ui_select(level_idx, preset_idx));
}

MT_WEB_EXPORT int mt_web_ui_key(int key, int pressed, int repeat) {
    return map_rt_rc(mt_web_rt_ui_key(key, pressed, repeat));
}

MT_WEB_EXPORT int mt_web_ui_pointer(int x, int y, int buttons, int wheel, int connected) {
    return map_rt_rc(mt_web_rt_ui_pointer(x, y, buttons, wheel, connected));
}

MT_WEB_EXPORT int mt_web_set_focus(int focused) {
    return map_rt_rc(mt_web_rt_set_focus(focused));
}

MT_WEB_EXPORT int mt_web_get_ui_info(mt_web_ui_info *out) {
    return map_rt_rc(mt_web_rt_ui_info(out));
}

MT_WEB_EXPORT int mt_web_get_action(mt_web_action *out) {
    int rc = mt_web_rt_get_action(out);
    if (rc < 0)
        return MT_WEB_ERR_INVALID;
    return rc;
}

MT_WEB_EXPORT int mt_web_action_finish(int ok, const char *msg) {
    return map_rt_rc(mt_web_rt_action_finish(ok, msg));
}

MT_WEB_EXPORT int mt_web_get_hid_info(mt_web_hid_info *out) {
    return map_rt_rc(mt_web_rt_hid_info(out));
}

MT_WEB_EXPORT int mt_web_get_gfx_info(mt_web_gfx_info *out) {
    return map_rt_rc(mt_web_rt_gfx_info(out));
}

MT_WEB_EXPORT int mt_web_display_sync(int fullscreen_actual) {
    return map_rt_rc(mt_web_rt_display_sync(fullscreen_actual));
}

MT_WEB_EXPORT int mt_web_set_loop_mode(int mode) {
    return map_rt_rc(mt_web_rt_set_loop_mode(mode));
}

MT_WEB_EXPORT int mt_web_ui_flush_pointer(void) {
    return map_rt_rc(mt_web_rt_ui_flush_pointer());
}

/* --------------------------- T-259: web audio -------------------------- */

MT_WEB_EXPORT int mt_web_get_audio_info(mt_web_audio_info *out) {
    return map_rt_rc(mt_web_rt_audio_info(out));
}

MT_WEB_EXPORT int mt_web_audio_set_page_state(int visible, int paused) {
    return map_rt_rc(mt_web_rt_audio_set_page_state(visible, paused));
}

MT_WEB_EXPORT int mt_web_audio_sync(void) {
    return map_rt_rc(mt_web_rt_audio_sync());
}

MT_WEB_EXPORT const float *mt_web_audio_render(uint32_t frames) {
    return mt_web_rt_audio_render(frames);
}
