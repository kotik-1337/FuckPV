/* mt_web_runtime.c — T-231: браузерный рантайм FuckPV (WebGL1/ES100).
 *
 * Последовательность: mt_web_rt_init (WebGL1 + rr_init ES100 + UI + HID +
 * storage) → mt_web_rt_set_preset (JSON) → mt_web_rt_set_level (rr_upload_level
 * + спавн) → mt_web_rt_start (cp_world + COLL + FC + камера/видео) →
 * mt_web_rt_frame(dt) из requestAnimationFrame: 8 кГц тики физики/FC,
 * UI/OSD, rr_render_frame, swap. Без звука, файловой системы и Node-only API.
 */
#include "mt_web_runtime.h"
#include "mt_web.h"

#include "app_level_colliders.h"
#include "app_rc_map.h"
#include "app_ui_assets.h"
#include "app_web_audio.h"
#include "app_web_gfx.h"
#include "app_web_storage.h"
#include "mt_api/audio_synth.h"
#include "audio_internal.h" /* T-262: os_factor_cur для диагностики */
#include "camera/camera_profiles.h"
#include "fc_sitl_ext.h"
#include "cp_world_esc.h" /* T-006: события Bluejay ESC */
#include "fc_sitl_events.h" /* T-006: BF beeper / DShot-команды */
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
#define MT_WEB_MAX_LEVELS 16
#define MT_WEB_MAX_PRESETS 32
#define MT_WEB_PTR_EVENTS 64

typedef struct {
    char id[64];
    char name[160];
    char name_ru[160];
    char name_en[160];
    char desc_ru[512];
    char desc_en[512];
    char path[256];
} mt_web_level_entry;

typedef struct {
    char id[64];
    char name[160];
    char subtitle[192];
    char meta_ru[160];
    char meta_en[160];
    char path[256];
    uint16_t auw_g;
    uint8_t tx_power_dbm;
} mt_web_preset_entry;

typedef struct {
    int32_t x, y, buttons, wheel, connected;
} mt_web_ptr_event;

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
    int hid_open;
    int hid_last_backend;
    int hid_last_count;
    uint32_t hid_refresh_frame;
    uint16_t fc_rc_us[16];
    uint32_t hid_reopen_count;
    uint8_t was_crashed;
    /* storage */
    app_web_storage_state storage;
    int storage_bound;
    app_drone_control_state drone_ctl;
    int drone_control_applies;
    int drone_control_external;
    char drone_control_warn[192];
    char error[256];
    uint32_t fps_est;
    /* T-250: каталог и UI-паритет */
    mt_web_level_entry levels[MT_WEB_MAX_LEVELS];
    int level_count;
    mt_web_preset_entry presets[MT_WEB_MAX_PRESETS];
    int preset_count;
    int menu_started;
    int quit_requested;
    int window_focus;
    ui_pointer pointer;
    mt_web_ptr_event ptr_events[MT_WEB_PTR_EVENTS];
    int ptr_ev_head, ptr_ev_tail;
    int loading_active;
    uint8_t loading_pct, loading_stage;
    int action_op;
    int action_level;
    int action_preset;
    int action_start;
    int action_pending;
    char action_error[200];
    ui_settings cur_ui;
    /* T-250: настройки графики (паритет desktop app_sync_gfx_from_ui). */
    ui_gfx_settings applied_gfx;
    ui_gfx_settings attempted_gfx;
    int gfx_have_applied;
    int gfx_have_attempted;
    app_web_gfx_plan gfx_plan;
    int gfx_apply_rev;
    int gfx_apply_error;
    char gfx_last_error[192];
    int gfx_osd_palette_state; /* -1 = не применено */
    int fullscreen_actual;
    int render_loop; /* 0=rAF(vsync), 1=timeout(vsync off), 2=hidden/paused */
    /* T-259: web-аудио (as_render 48 кГц stereo) и интеграция рантайма. */
    int audio_inited;
    int audio_page_visible;
    int audio_page_paused;
    int audio_output_active;
    int audio_muted;
    int audio_last_error_code;
    int audio_desc_sets;
    int audio_profile_target;
    int audio_profile_resolved;
    int audio_block_frames;
    uint32_t audio_config_rev;
    ui_audio_settings audio_settings;
    ui_audio_settings audio_applied_settings;
    int audio_have_applied_settings;
    app_web_audio_mix audio_mix;
    app_web_audio_desc_diag audio_diag;
    int audio_armed_prev;
    int audio_prev_crashed;
    uint32_t audio_prev_contact;
    int audio_prev_respawned;
    int audio_prev_failsafe;
    int audio_startup_sent;
    int audio_last_event_type;
    int audio_last_impact_milli;
    uint64_t audio_disarmed_ticks;
    uint64_t audio_next_beacon_tick;
    /* T-006: реальные BF/ESC события писков. */
    int audio_beeper_on;
    uint32_t audio_beeper_on_time_us;
    uint16_t audio_beeper_freq_hz;
    int audio_esc_dedup_valid;
    uint32_t audio_esc_dedup_tick;
    uint8_t audio_esc_dedup_kind;
    uint8_t audio_esc_dedup_tone;
    uint8_t esc_melody[APP_ESC_MELODY_SIZE];
    uint8_t esc_melody_len;
    uint8_t esc_melody_set;
    uint8_t esc_startup_beep;
    uint32_t audio_events_esc;
    uint32_t audio_render_calls;
    uint64_t audio_render_frames;
    uint64_t audio_telemetry_pushes;
    uint64_t audio_event_pushes;
    uint64_t audio_impact_pushes;
    uint64_t audio_beeper_triggers;
    uint64_t audio_events_startup;
    uint64_t audio_events_arm;
    uint64_t audio_events_disarm;
    uint64_t audio_events_respawn;
    uint64_t audio_events_beacon;
    float audio_out[APP_WEB_AUDIO_MAX_FRAMES * APP_WEB_AUDIO_CHANNELS];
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

/* ----------------------- T-250: графика (паритет desktop) ----------------------- */

static void rt_gfx_fail(const char *what, const char *detail) {
    snprintf(g_rt.gfx_last_error, sizeof(g_rt.gfx_last_error), "%s: %s",
             what ? what : "apply", (detail && detail[0]) ? detail : "failed");
    g_rt.gfx_last_error[sizeof(g_rt.gfx_last_error) - 1u] = '\0';
    g_rt.gfx_apply_error = 1;
    rt_set_error("gfx %s", g_rt.gfx_last_error);
}

static int rt_gfx_equal(const ui_gfx_settings *a, const ui_gfx_settings *b) {
    uint8_t i;
    if (!a || !b)
        return 0;
    if (a->preset != b->preset || a->base_preset != b->base_preset ||
        a->internal_scale_pct != b->internal_scale_pct || a->quality != b->quality ||
        a->post_enabled != b->post_enabled || a->post_passes != b->post_passes ||
        a->post_effects != b->post_effects ||
        a->fx_profile_distortion != b->fx_profile_distortion || a->vis_mode != b->vis_mode ||
        a->vis_contrast != b->vis_contrast || a->vis_presharp != b->vis_presharp ||
        a->osd != b->osd || a->hud != b->hud ||
        a->crosshair_mode != b->crosshair_mode || a->osd_readable != b->osd_readable ||
        a->hud_scale_pct != b->hud_scale_pct || a->osd_alpha_pct != b->osd_alpha_pct ||
        a->camera_profile != b->camera_profile || a->resolution_idx != b->resolution_idx ||
        a->window_mode != b->window_mode || a->vsync != b->vsync ||
        a->camera_fov_deg != b->camera_fov_deg || a->camera_tilt_deg != b->camera_tilt_deg)
        return 0;
    for (i = 0u; i < (uint8_t)UI_GFX_FX_PCT_COUNT; i++) {
        if (a->fx_pct[i] != b->fx_pct[i])
            return 0;
    }
    return 1;
}

/* Применить план к render_retro/камере/OSD. Возвращает 1 при успехе; при
 * отказе graphics_apply (например, RT выше лимита GPU) состояние рендера не
 * меняется (rr_core сохраняет предыдущие валидные значения), ошибка — в
 * gfx_last_error/mt_web_rt_last_error. */
static int rt_apply_gfx_plan(const app_web_gfx_plan *plan, int force) {
    rr__post_controls pc;
    rr__visibility_controls vc;
    mt_lens_desc lens_tmp;
    char lerr[128];
    rr_status rst;
    if (!plan || !g_rt.gl_ready)
        return 0;
    /* Камера: профиль 0..4 (те же id, что desktop) + mt_lens_solve (fill уже
     * вызывает solve; повторный вызов проверяет валидность линзы). */
    memset(&lens_tmp, 0, sizeof(lens_tmp));
    lerr[0] = '\0';
    if (mt_cam_profile_fill((mt_cam_profile_id)plan->camera_profile_id, &lens_tmp) != MT_OK ||
        mt_lens_solve(&lens_tmp, lerr, sizeof(lerr)) != MT_OK) {
        rt_gfx_fail("camera_profile", lerr[0] ? lerr : "mt_cam_profile_fill failed");
        return 0;
    }
    memset(&pc, 0, sizeof(pc));
    pc.struct_size = (uint32_t)sizeof(pc);
    memset(&vc, 0, sizeof(vc));
    vc.struct_size = (uint32_t)sizeof(vc);
    if (plan->post_enabled && (plan->post_passes & (int32_t)RR__POST_PASS_ALL) != 0) {
        pc.enabled = 1u;
        pc.passes = (uint32_t)plan->post_passes;
        pc.effects = (uint32_t)plan->post_effects;
        vc.enabled = plan->vis_enabled ? 1u : 0u;
        vc.contrast_strength = plan->vis_contrast;
        vc.presharp_strength = plan->vis_presharp;
    } else {
        /* T-250 WebGL1: NO_POST без glBlitFramebuffer не выводит сцену в
         * default framebuffer (frame_present_no_post возвращает OK без draw).
         * Для паритета с desktop («пост выкл» = без эффектов, сцена видна)
         * выводим сцену identity-проходом grade без эффектов; visibility при
         * выключенном мастере поста отключён (как в rr_core desktop). */
        pc.enabled = 1u;
        pc.passes = (uint32_t)RR__POST_PASS_GRADE;
        pc.effects = 0u;
        vc.enabled = 0u;
        vc.contrast_strength = 0.0f;
        vc.presharp_strength = 0.0f;
    }
    /* Сначала quality/scale: при ошибке (нет памяти/RT слишком велик) не
     * трогаем остальные параметры и оставляем предыдущее валидное состояние. */
    rst = rr__core_graphics_apply(RR_QUALITY_HIGH, (int32_t)plan->internal_scale_pct);
    if (rst != RR_OK) {
        rt_gfx_fail("graphics_apply", rr_last_error());
        return 0;
    }
    g_rt.lens = lens_tmp;
    g_rt.rig.tilt_deg = (float)plan->camera_tilt_deg;
    g_rt.vl_cfg.feature_mask = mt_post_feature_mask(MT_POST_HIGH);
    rr__core_post_lens_vignette_scale_set(plan->lens_vignette_scale);
    rst = rr__core_post_controls_set(&pc);
    if (rst != RR_OK) {
        rt_gfx_fail("post_controls", rr_last_error());
        return 0;
    }
    rst = rr__core_visibility_controls_set(&vc);
    if (rst != RR_OK) {
        rt_gfx_fail("visibility_controls", rr_last_error());
        return 0;
    }
    rr_osd_set_enabled(plan->osd ? 1u : 0u);
    if (force || g_rt.gfx_osd_palette_state != (int)plan->osd_alpha_pct) {
        rr_osd_set_palette(plan->osd_palette[0], plan->osd_palette[1], plan->osd_palette[2]);
        g_rt.gfx_osd_palette_state = (int)plan->osd_alpha_pct;
    }
    {
        rr__crosshair_controls cc;
        memset(&cc, 0, sizeof(cc));
        cc.struct_size = (uint32_t)sizeof(cc);
        cc.mode = plan->crosshair_mode;
        cc.color = plan->crosshair_color;
        rst = rr__core_crosshair_set(&cc);
        if (rst != RR_OK) {
            rt_gfx_fail("crosshair", rr_last_error());
            return 0;
        }
    }
    return 1;
}

/* Живое применение ui_gfx_settings по образцу desktop app_sync_gfx_from_ui:
 * сравнение снимка UI с применённым, применение только при изменении. */
static void rt_sync_gfx_from_ui(void) {
    ui_gfx_settings g;
    app_web_gfx_plan plan;
    if (!g_rt.ui || !g_rt.ui_ready || !g_rt.gl_ready)
        return;
    ui_gfx_get(g_rt.ui, &g);
    if (g_rt.gfx_have_applied && rt_gfx_equal(&g, &g_rt.applied_gfx))
        return;
    if (g_rt.gfx_apply_error && g_rt.gfx_have_attempted &&
        rt_gfx_equal(&g, &g_rt.attempted_gfx))
        return; /* не повторять отклонённую попытку каждый кадр */
    g_rt.attempted_gfx = g;
    g_rt.gfx_have_attempted = 1;
    app_web_gfx_build_plan(&g, &plan);
    if (!rt_apply_gfx_plan(&plan, !g_rt.gfx_have_applied)) {
        g_rt.gfx_apply_rev++;
        return;
    }
    g_rt.applied_gfx = g;
    g_rt.gfx_plan = plan;
    g_rt.gfx_have_applied = 1;
    g_rt.gfx_apply_error = 0;
    g_rt.gfx_last_error[0] = '\0';
    g_rt.gfx_apply_rev++;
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
    app_rc_frame_to_fc(in, out);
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

static void rt_copy_str(char *dst, size_t cap, const char *src);

/* T-250: списки уровней/пресетов web-бандла → ui_layer (паритет desktop). */
static void rt_ui_apply_lists(void) {
    ui_level_desc lv[MT_WEB_MAX_LEVELS];
    ui_preset_desc pr[MT_WEB_MAX_PRESETS];
    int i;
    if (!g_rt.ui || !g_rt.ui_ready)
        return;
    memset(lv, 0, sizeof(lv));
    memset(pr, 0, sizeof(pr));
    for (i = 0; i < g_rt.level_count && i < MT_WEB_MAX_LEVELS; i++) {
        const mt_web_level_entry *e = &g_rt.levels[i];
        rt_copy_str(lv[i].id, sizeof(lv[i].id), e->id);
        rt_copy_str(lv[i].name, sizeof(lv[i].name), e->name);
        rt_copy_str(lv[i].name_ru, sizeof(lv[i].name_ru), e->name_ru);
        rt_copy_str(lv[i].name_en, sizeof(lv[i].name_en), e->name_en);
        rt_copy_str(lv[i].description, sizeof(lv[i].description), e->desc_ru);
        rt_copy_str(lv[i].description_ru, sizeof(lv[i].description_ru), e->desc_ru);
        rt_copy_str(lv[i].description_en, sizeof(lv[i].description_en), e->desc_en);
        rt_copy_str(lv[i].mode, sizeof(lv[i].mode), "freestyle");
    }
    if (g_rt.level_count > 0)
        ui_levels_set(g_rt.ui, lv, (uint32_t)g_rt.level_count);
    else
        ui_levels_set(g_rt.ui, NULL, 0u);
    for (i = 0; i < g_rt.preset_count && i < MT_WEB_MAX_PRESETS; i++) {
        const mt_web_preset_entry *e = &g_rt.presets[i];
        rt_copy_str(pr[i].id, sizeof(pr[i].id), e->id);
        rt_copy_str(pr[i].name, sizeof(pr[i].name), e->name);
        rt_copy_str(pr[i].subtitle, sizeof(pr[i].subtitle), e->subtitle);
        rt_copy_str(pr[i].meta_ru, sizeof(pr[i].meta_ru), e->meta_ru);
        rt_copy_str(pr[i].meta_en, sizeof(pr[i].meta_en), e->meta_en);
        pr[i].auw_g = e->auw_g;
        pr[i].tx_power_dbm = e->tx_power_dbm;
    }
    if (g_rt.preset_count > 0)
        ui_presets_set(g_rt.ui, pr, (uint32_t)g_rt.preset_count);
    else
        ui_presets_set(g_rt.ui, NULL, 0u);
}

static void rt_catalog_defaults(void) {
    if (g_rt.level_count > 0)
        return;
    memset(&g_rt.levels[0], 0, sizeof(g_rt.levels[0]));
    rt_copy_str(g_rt.levels[0].id, sizeof(g_rt.levels[0].id), "race_ring");
    rt_copy_str(g_rt.levels[0].name, sizeof(g_rt.levels[0].name), "Race Ring");
    rt_copy_str(g_rt.levels[0].name_ru, sizeof(g_rt.levels[0].name_ru),
                "Гоночное кольцо");
    rt_copy_str(g_rt.levels[0].name_en, sizeof(g_rt.levels[0].name_en), "Race Ring");
    rt_copy_str(g_rt.levels[0].path, sizeof(g_rt.levels[0].path),
                "levels/race_ring/race_ring.mtlvl");
    memset(&g_rt.levels[1], 0, sizeof(g_rt.levels[1]));
    rt_copy_str(g_rt.levels[1].id, sizeof(g_rt.levels[1].id), "bando");
    rt_copy_str(g_rt.levels[1].name, sizeof(g_rt.levels[1].name), "Bando");
    rt_copy_str(g_rt.levels[1].name_ru, sizeof(g_rt.levels[1].name_ru), "Бандо");
    rt_copy_str(g_rt.levels[1].name_en, sizeof(g_rt.levels[1].name_en), "Bando");
    rt_copy_str(g_rt.levels[1].path, sizeof(g_rt.levels[1].path),
                "levels/bando/bando.mtlvl");
    g_rt.level_count = 2;
    if (g_rt.preset_count == 0) {
        static const struct {
            const char *id, *name, *sub, *path;
            uint8_t tx_dbm;
        } dp[4] = {{"drone_3_cinewhoop", "3\" Cinewhoop", "4S · Cinelog30",
                    "presets/drone_3_cinewhoop.json", 27u},
                   {"drone_5_freestyle", "5\" Freestyle", "6S 1300 · 51466",
                    "presets/drone_5_freestyle.json", 27u},
                   {"drone_7_longrange", "7\" Long-Range", "6S · 7\" LR",
                    "presets/drone_7_longrange.json", 27u},
                   {"drone_tinywhoop_75", "Tinywhoop 75", "1S LiHV 550 · 75 мм",
                    "presets/drone_tinywhoop_75.json", 14u}};
        int i;
        for (i = 0; i < 4; i++) {
            memset(&g_rt.presets[i], 0, sizeof(g_rt.presets[i]));
            rt_copy_str(g_rt.presets[i].id, sizeof(g_rt.presets[i].id), dp[i].id);
            rt_copy_str(g_rt.presets[i].name, sizeof(g_rt.presets[i].name), dp[i].name);
            rt_copy_str(g_rt.presets[i].subtitle, sizeof(g_rt.presets[i].subtitle), dp[i].sub);
            rt_copy_str(g_rt.presets[i].path, sizeof(g_rt.presets[i].path), dp[i].path);
            g_rt.presets[i].tx_power_dbm = dp[i].tx_dbm;
        }
        g_rt.preset_count = 4;
    }
}

int mt_web_rt_catalog_reset(void) {
    g_rt.level_count = 0;
    g_rt.preset_count = 0;
    rt_ui_apply_lists();
    return MT_WEB_RT_OK;
}

int mt_web_rt_level_add(const char *id, const char *name_ru, const char *name_en,
                        const char *desc_ru, const char *desc_en, const char *path) {
    mt_web_level_entry *e;
    if (g_rt.level_count >= MT_WEB_MAX_LEVELS || !id || !id[0] || !path || !path[0])
        return MT_WEB_RT_ERR_INVALID;
    e = &g_rt.levels[g_rt.level_count++];
    memset(e, 0, sizeof(*e));
    rt_copy_str(e->id, sizeof(e->id), id);
    rt_copy_str(e->path, sizeof(e->path), path);
    if (name_en && name_en[0])
        rt_copy_str(e->name, sizeof(e->name), name_en);
    else if (name_ru && name_ru[0])
        rt_copy_str(e->name, sizeof(e->name), name_ru);
    else
        rt_copy_str(e->name, sizeof(e->name), id);
    rt_copy_str(e->name_ru, sizeof(e->name_ru), name_ru ? name_ru : e->name);
    rt_copy_str(e->name_en, sizeof(e->name_en), name_en ? name_en : e->name);
    rt_copy_str(e->desc_ru, sizeof(e->desc_ru), desc_ru ? desc_ru : "");
    rt_copy_str(e->desc_en, sizeof(e->desc_en), desc_en ? desc_en : "");
    rt_ui_apply_lists();
    return MT_WEB_RT_OK;
}

int mt_web_rt_preset_add(const char *id, const char *name, const char *subtitle,
                         const char *meta_ru, const char *meta_en, const char *path) {
    mt_web_preset_entry *e;
    if (g_rt.preset_count >= MT_WEB_MAX_PRESETS || !id || !id[0] || !path || !path[0])
        return MT_WEB_RT_ERR_INVALID;
    e = &g_rt.presets[g_rt.preset_count++];
    memset(e, 0, sizeof(*e));
    rt_copy_str(e->id, sizeof(e->id), id);
    rt_copy_str(e->path, sizeof(e->path), path);
    rt_copy_str(e->name, sizeof(e->name), name && name[0] ? name : id);
    rt_copy_str(e->subtitle, sizeof(e->subtitle), subtitle ? subtitle : "");
    rt_copy_str(e->meta_ru, sizeof(e->meta_ru), meta_ru ? meta_ru : "");
    rt_copy_str(e->meta_en, sizeof(e->meta_en), meta_en ? meta_en : "");
    e->tx_power_dbm = 27u;
    rt_ui_apply_lists();
    return MT_WEB_RT_OK;
}

int mt_web_rt_ui_select(int level_idx, int preset_idx) {
    if (level_idx >= 0 && level_idx < g_rt.level_count) {
        g_rt.uist.level_id = (uint32_t)level_idx;
        g_rt.uist.level_cursor = (uint32_t)level_idx;
    }
    if (preset_idx >= 0 && preset_idx < g_rt.preset_count) {
        g_rt.uist.drone_preset_id = (uint32_t)preset_idx;
        g_rt.uist.preset_cursor = (uint32_t)preset_idx;
    }
    return MT_WEB_RT_OK;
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

/* --------------------------- T-259: web audio --------------------------- */

static void rt_audio_refresh_gate(void) {
    int want = 0;
    int flight_ok;
    int screen_flight;
    int modal_none;
    if (!g_rt.audio_inited) {
        g_rt.audio_output_active = 0;
        return;
    }
    flight_ok = (g_rt.flight && g_rt.world && g_rt.fc) ? 1 : 0;
    if (g_rt.ui && g_rt.ui_ready) {
        screen_flight = (g_rt.uist.screen == UI_SCREEN_FLIGHT) ? 1 : 0;
        modal_none = (g_rt.uist.modal == UI_MODAL_NONE) ? 1 : 0;
    } else {
        screen_flight = g_rt.flight ? 1 : 0;
        modal_none = 1;
    }
    want = app_web_audio_output_wanted(&g_rt.audio_settings, flight_ok, screen_flight,
                                       modal_none, g_rt.loading_active, g_rt.window_focus,
                                       g_rt.audio_page_visible, g_rt.audio_page_paused);
    if (want != g_rt.audio_output_active) {
        g_rt.audio_output_active = want;
        g_rt.audio_muted = want ? 0 : 1;
        as_set_muted((uint8_t)g_rt.audio_muted);
        g_rt.audio_config_rev++;
    }
}

static void rt_esc_drone_id(char *out, size_t cap);

/* T-006: мелодия/startup_beep из fuckpv.esc.v1 -> audio desc. */
static void rt_audio_sync_esc_config(void) {
    char drone[APP_ESC_DRONE_ID_MAX];
    uint8_t mel[APP_ESC_MELODY_SIZE];
    uint8_t mlen = 0u;
    uint32_t sb = 1u;
    memset(mel, 0, sizeof(mel));
    g_rt.esc_melody_set = 0u;
    g_rt.esc_melody_len = 0u;
    g_rt.esc_startup_beep = 1u;
    if (!g_rt.storage.have_esc || g_rt.storage.corrupt_esc)
        return;
    rt_esc_drone_id(drone, sizeof(drone));
    (void)app_esc_settings_get_melody(&g_rt.storage.esc, drone, 0, mel, sizeof(mel), &mlen);
    if (!app_esc_settings_get_field(&g_rt.storage.esc, drone, 0,
                                    APP_ESC_FIELD_STARTUP_BEEP, &sb))
        sb = 1u;
    if (mlen > 0u) {
        if (mlen > (uint8_t)sizeof(g_rt.esc_melody))
            mlen = (uint8_t)sizeof(g_rt.esc_melody);
        memcpy(g_rt.esc_melody, mel, mlen);
        g_rt.esc_melody_len = mlen;
        g_rt.esc_melody_set = 1u;
    }
    g_rt.esc_startup_beep = sb ? 1u : 0u;
}

static void rt_audio_apply_desc(void) {
    as_drone_desc d;
    app_web_audio_desc_diag diag;
    int rc;
    if (!g_rt.audio_inited)
        return;
    if (!app_web_audio_build_desc(&g_rt.desc, &g_rt.audio_settings, &d, &diag))
        return;
    rt_audio_sync_esc_config();
    app_web_audio_apply_esc_config(&d, g_rt.esc_melody_set ? g_rt.esc_melody : NULL,
                                   g_rt.esc_melody_len, g_rt.esc_startup_beep ? 1 : 0);
    diag.startup_beep_enable = (uint32_t)d.startup_beep_enable;
    rc = as_set_drone_desc(&d);
    if (rc == MT_OK) {
        g_rt.audio_diag = diag;
        g_rt.audio_desc_sets++;
        g_rt.audio_config_rev++;
    } else {
        g_rt.audio_last_error_code = rc;
        rt_set_error("audio desc: %d", rc);
    }
}

/* Перечитать ui_audio_settings -> as_config/as_drone_desc. Смена качества
 * переинициализирует синтезатор (block_frames по профилю); остальные поля
 * применяются без сброса фаз. */
static void rt_audio_sync_from_settings(int force) {
    ui_audio_settings s;
    app_web_audio_mix mix;
    int need_reinit;
    if (g_rt.ui && g_rt.ui_ready)
        ui_audio_get(g_rt.ui, &s);
    else
        s = g_rt.storage.audio;
    ui_audio_clamp(&s);
    if (!force && g_rt.audio_have_applied_settings &&
        memcmp(&s, &g_rt.audio_applied_settings, sizeof(s)) == 0) {
        rt_audio_refresh_gate();
        return;
    }
    app_web_audio_build_mix(&s, &mix);
    need_reinit = !g_rt.audio_inited ||
                  g_rt.audio_profile_resolved != (int)mix.profile_resolved ||
                  g_rt.audio_block_frames != (int)mix.block_frames;
    g_rt.audio_settings = s;
    g_rt.audio_mix = mix;
    g_rt.audio_profile_target = (int)mix.profile;
    g_rt.audio_profile_resolved = (int)mix.profile_resolved;
    g_rt.audio_block_frames = (int)mix.block_frames;
    if (need_reinit) {
        as_config cfg;
        int rc;
        memset(&cfg, 0, sizeof(cfg));
        cfg.struct_size = (uint32_t)sizeof(cfg);
        cfg.sample_rate = APP_WEB_AUDIO_SAMPLE_RATE;
        cfg.max_voices = 0u; /* 0 => 64 по умолчанию */
        cfg.master_gain = mix.master_gain;
        cfg.profile = (uint8_t)mix.profile;
        cfg.channels = (uint8_t)APP_WEB_AUDIO_CHANNELS;
        cfg.block_frames = (uint16_t)mix.api_block_frames;
        cfg.flags = 0u;
        cfg.limiter_ceiling = 0.0f; /* 0 => 0.89 */
        rc = as_init(&cfg, APP_WEB_AUDIO_SAMPLE_RATE, 0u);
        if (rc != MT_OK) {
            g_rt.audio_inited = 0;
            g_rt.audio_last_error_code = rc;
            g_rt.audio_output_active = 0;
            rt_set_error("audio as_init: %d", rc);
            g_rt.audio_applied_settings = s;
            g_rt.audio_have_applied_settings = 1;
            return;
        }
        g_rt.audio_inited = 1;
        g_rt.audio_muted = 1;
        g_rt.audio_output_active = 0;
        as_set_master_gain(mix.master_gain);
        (void)as_set_oversampling((uint32_t)mix.os_factor);
        as_set_muted(1u);
        g_rt.audio_last_error_code = 0;
        g_rt.audio_config_rev++;
    } else {
        as_set_master_gain(mix.master_gain);
        (void)as_set_profile((as_profile)mix.profile);
        (void)as_set_oversampling((uint32_t)mix.os_factor);
        g_rt.audio_config_rev++;
    }
    g_rt.audio_applied_settings = s;
    g_rt.audio_have_applied_settings = 1;
    rt_audio_apply_desc();
    rt_audio_refresh_gate();
}

static void rt_audio_shutdown(void) {
    if (g_rt.audio_inited) {
        as_set_muted(1u);
        as_shutdown();
    }
    g_rt.audio_inited = 0;
    g_rt.audio_output_active = 0;
    g_rt.audio_muted = 1;
}

static void rt_audio_push_event(uint32_t type, float strength) {
    as_event ev;
    if (!g_rt.audio_inited)
        return;
    memset(&ev, 0, sizeof(ev));
    ev.tick = (mt_tick_t)g_rt.tick;
    ev.type = type;
    ev.strength = strength;
    as_push_event(&ev);
    g_rt.audio_event_pushes++;
    g_rt.audio_last_event_type = (int)type;
    switch (type) {
    case AS_EVENT_STARTUP: g_rt.audio_events_startup++; break;
    case AS_EVENT_ARM: g_rt.audio_events_arm++; break;
    case AS_EVENT_DISARM: g_rt.audio_events_disarm++; break;
    case AS_EVENT_BEACON: g_rt.audio_events_beacon++; break;
    case AS_EVENT_RESPAWN: g_rt.audio_events_respawn++; break;
    default: break;
    }
}

static void rt_audio_trigger_beeper(uint16_t freq_hz, uint16_t duration_ms) {
    if (!g_rt.audio_inited)
        return;
    /* T-262: beeps=0 или профиль писков Off глушит FC-бипер (как desktop). */
    if (g_rt.audio_settings.beeps == 0u ||
        g_rt.audio_settings.beep_profile == (uint8_t)UI_AUDIO_BEEP_PROFILE_OFF)
        return;
    as_trigger_beeper(freq_hz, duration_ms);
    g_rt.audio_beeper_triggers++;
}

/* T-006: реальные события BF-бипера и Bluejay ESC -> as_trigger_beeper/as_push_event.
 * SAVE_SETTINGS обновляет fuckpv.esc.v1 (direction) и сохраняется. */
static void rt_audio_poll_real_events(void) {
    cp_esc_event ev;
    if (g_rt.world) {
        while (cp_world_poll_esc_event(g_rt.world, &ev) == 1) {
            g_rt.audio_events_esc++;
            if (ev.kind == (uint8_t)CP_ESC_EV_SAVE_SETTINGS) {
                app_esc_settings_state st_tmp;
                memset(&st_tmp, 0, sizeof(st_tmp));
                st_tmp.settings = g_rt.storage.esc;
                int ch = app_esc_settings_on_event(&st_tmp, &ev);
                if (ch > 0) {
                    g_rt.storage.esc = st_tmp.settings;
                    if (g_rt.storage_bound)
                        (void)mt_web_rt_settings_save();
                }
                continue;
            }
            if (g_rt.audio_esc_dedup_valid &&
                g_rt.audio_esc_dedup_tick == (uint32_t)g_rt.tick &&
                g_rt.audio_esc_dedup_kind == ev.kind &&
                g_rt.audio_esc_dedup_tone == ev.tone_id)
                continue;
            g_rt.audio_esc_dedup_valid = 1;
            g_rt.audio_esc_dedup_tick = (uint32_t)g_rt.tick;
            g_rt.audio_esc_dedup_kind = ev.kind;
            g_rt.audio_esc_dedup_tone = ev.tone_id;
            uint32_t type = 0u;
            if (app_web_audio_map_esc_event(ev.kind, ev.tone_id, &type))
                rt_audio_push_event(type, 1.0f);
        }
    }
    fc_sitl_beeper_event bev;
    while (fc_sitl_beeper_pop(&bev)) {
        if (bev.on) {
            if (!g_rt.audio_beeper_on) {
                g_rt.audio_beeper_on = 1;
                g_rt.audio_beeper_on_time_us = bev.time_us;
                g_rt.audio_beeper_freq_hz = bev.freq_hz ? bev.freq_hz : 2700u;
            }
        } else if (g_rt.audio_beeper_on) {
            g_rt.audio_beeper_on = 0;
            uint32_t dur_us = (bev.time_us >= g_rt.audio_beeper_on_time_us)
                                  ? (bev.time_us - g_rt.audio_beeper_on_time_us)
                                  : 0u;
            if (dur_us < 1000u)
                continue;
            uint32_t dur_ms = (dur_us + 500u) / 1000u;
            if (dur_ms == 0u)
                dur_ms = 1u;
            if (dur_ms > 2000u)
                dur_ms = 2000u;
            rt_audio_trigger_beeper(g_rt.audio_beeper_freq_hz ? g_rt.audio_beeper_freq_hz : 2700u,
                                    (uint16_t)dur_ms);
        }
    }
}

/* Старт сцены/уровня (или quick restart): сброс фаз синтезатора. STARTUP —
 * только реальное событие CP_ESC_EV_STARTUP_MELODY от ESC Bluejay. */
static void rt_audio_scene_start(void) {
    rt_audio_sync_from_settings(0);
    rt_audio_apply_desc();
    g_rt.audio_armed_prev = 0;
    g_rt.audio_prev_crashed = 0;
    g_rt.audio_prev_contact = 0u;
    g_rt.audio_prev_respawned = 0;
    g_rt.audio_prev_failsafe = 0;
    g_rt.audio_startup_sent = 0;
    g_rt.audio_disarmed_ticks = 0u;
    g_rt.audio_next_beacon_tick = 0u;
    g_rt.audio_esc_dedup_valid = 0;
    g_rt.audio_beeper_on = 0;
    if (!g_rt.audio_inited)
        return;
    as_reset();
}

/* События/телеметрия на каждом 8 кГц тике симуляции. */
static void rt_audio_sim_tick(void) {
    as_telemetry t;
    as_impact imp;
    int crashed_now;
    uint32_t flags;
    if (!g_rt.fc)
        return;
    rt_audio_poll_real_events();
    if (!g_rt.audio_inited)
        return;
    flags = g_rt.st.flags;
    crashed_now = (flags & CP_STATE_FLAG_CRASHED) != 0u ? 1 : 0;
    if (app_web_audio_impact_event(&g_rt.st, g_rt.audio_prev_contact, g_rt.audio_prev_crashed,
                                   &imp)) {
        as_push_impact(&imp);
        g_rt.audio_impact_pushes++;
        g_rt.audio_last_impact_milli = (int)(imp.strength * 1000.0f + 0.5f);
        g_rt.audio_last_event_type = 0;
    }
    g_rt.audio_prev_contact = g_rt.st.contact_flags;
    g_rt.audio_prev_crashed = crashed_now;
    if ((flags & CP_STATE_FLAG_RESPAWNED) != 0u && !g_rt.audio_prev_respawned)
        rt_audio_push_event(AS_EVENT_RESPAWN, 1.0f);
    g_rt.audio_prev_respawned = (flags & CP_STATE_FLAG_RESPAWNED) != 0u ? 1 : 0;
    app_web_audio_fill_telemetry(&g_rt.st, &t);
    as_push_telemetry(&t);
    g_rt.audio_telemetry_pushes++;
}

int mt_web_rt_audio_info(struct mt_web_audio_info *out) {
    as_stats st;
    if (!out || out->struct_size != (uint32_t)sizeof(*out))
        return MT_WEB_RT_ERR_INVALID;
    if (!g_rt.initialized)
        return MT_WEB_RT_ERR_STATE;
    rt_audio_refresh_gate();
    memset(out, 0, sizeof(*out));
    out->struct_size = (uint32_t)sizeof(*out);
    out->initialized = g_rt.audio_inited ? 1 : 0;
    out->enabled = g_rt.audio_settings.enabled ? 1 : 0;
    out->output_active = g_rt.audio_output_active ? 1 : 0;
    out->muted = g_rt.audio_muted ? 1 : 0;
    out->paused = g_rt.audio_page_paused ? 1 : 0;
    out->visible = g_rt.audio_page_visible ? 1 : 0;
    out->window_focus = g_rt.window_focus ? 1 : 0;
    out->mute_unfocused = g_rt.audio_settings.mute_unfocused ? 1 : 0;
    out->flight_active = g_rt.flight ? 1 : 0;
    out->profile = g_rt.audio_profile_resolved;
    out->profile_target = g_rt.audio_profile_target;
    out->quality_ui = (int32_t)g_rt.audio_settings.quality;
    out->channels = (int32_t)APP_WEB_AUDIO_CHANNELS;
    out->block_frames = g_rt.audio_block_frames;
    out->sample_rate = (int32_t)APP_WEB_AUDIO_SAMPLE_RATE;
    out->master_pct = (int32_t)g_rt.audio_settings.master;
    out->motors_pct = (int32_t)g_rt.audio_settings.motors;
    out->props_pct = (int32_t)g_rt.audio_settings.props;
    out->wind_pct = (int32_t)g_rt.audio_settings.wind;
    out->beeps_pct = (int32_t)g_rt.audio_settings.beeps;
    out->beep_profile_ui = (int32_t)g_rt.audio_settings.beep_profile;
    out->beep_firmware = (int32_t)g_rt.audio_diag.beep_firmware;
    out->beep_strength = (int32_t)g_rt.audio_diag.beep_strength;
    out->desc_blades0 = (int32_t)g_rt.audio_diag.blades0;
    out->desc_pole_pairs0 = (int32_t)g_rt.audio_diag.pole_pairs0;
    out->desc_pwm_khz0 = (int32_t)g_rt.audio_diag.pwm_khz0;
    out->desc_spin_dir0 = (int32_t)g_rt.audio_diag.spin_dir0;
    out->desc_startup_enable = (int32_t)g_rt.audio_diag.startup_beep_enable;
    out->desc_beacon_enable = (int32_t)g_rt.audio_diag.beacon_enable;
    out->desc_sets = g_rt.audio_desc_sets;
    out->config_rev = (int32_t)g_rt.audio_config_rev;
    out->last_error_code = g_rt.audio_last_error_code;
    out->render_calls = g_rt.audio_render_calls;
    out->render_frames = (uint32_t)(g_rt.audio_render_frames > 0xFFFFFFFFu
                                        ? 0xFFFFFFFFu
                                        : g_rt.audio_render_frames);
    out->telemetry_pushes = (uint32_t)(g_rt.audio_telemetry_pushes > 0xFFFFFFFFu
                                           ? 0xFFFFFFFFu
                                           : g_rt.audio_telemetry_pushes);
    out->event_pushes = (uint32_t)(g_rt.audio_event_pushes > 0xFFFFFFFFu
                                       ? 0xFFFFFFFFu
                                       : g_rt.audio_event_pushes);
    out->impact_pushes = (uint32_t)(g_rt.audio_impact_pushes > 0xFFFFFFFFu
                                        ? 0xFFFFFFFFu
                                        : g_rt.audio_impact_pushes);
    out->beeper_triggers = (uint32_t)(g_rt.audio_beeper_triggers > 0xFFFFFFFFu
                                          ? 0xFFFFFFFFu
                                          : g_rt.audio_beeper_triggers);
    out->events_startup = (uint32_t)g_rt.audio_events_startup;
    out->events_arm = (uint32_t)g_rt.audio_events_arm;
    out->events_disarm = (uint32_t)g_rt.audio_events_disarm;
    out->events_respawn = (uint32_t)g_rt.audio_events_respawn;
    out->events_beacon = (uint32_t)g_rt.audio_events_beacon;
    out->armed = (g_rt.fc && (g_rt.fcout.status_flags & FC_STATUS_ARMED) != 0u) ? 1 : 0;
    out->startup_sent = g_rt.audio_startup_sent;
    out->last_event_type = g_rt.audio_last_event_type;
    out->last_impact_milli = g_rt.audio_last_impact_milli;
    out->desc_prop_dia_mm = (int32_t)g_rt.audio_diag.prop_dia_mm;
    out->desc_prop_pitch_mm = (int32_t)g_rt.audio_diag.prop_pitch_mm;
    out->desc_rpm_max0 = (int32_t)g_rt.audio_diag.rpm_max0;
    out->desc_motor_gain_permille = (int32_t)g_rt.audio_diag.motor_gain_permille;
    out->desc_prop_gain_permille = (int32_t)g_rt.audio_diag.prop_gain_permille;
    out->desc_wind_gain_coeff_micro = (int32_t)g_rt.audio_diag.wind_gain_coeff_micro;
    out->master_gain_permille = (int32_t)(g_rt.audio_mix.master_gain * 1000.0f + 0.5f);
    out->desc_beep_source = (int32_t)g_rt.audio_diag.beep_source;
    memset(&st, 0, sizeof(st));
    st.struct_size = (uint32_t)sizeof(st);
    out->os_setting = (int32_t)g_rt.audio_settings.oversampling;
    if (g_rt.audio_inited) {
        out->os_factor = (int32_t)as__g.os_factor_cur;
        as_get_stats(&st);
        out->as_blocks_rendered = (uint32_t)(st.blocks_rendered > 0xFFFFFFFFu
                                                 ? 0xFFFFFFFFu
                                                 : st.blocks_rendered);
        out->as_events_processed = (uint32_t)(st.events_processed > 0xFFFFFFFFu
                                                  ? 0xFFFFFFFFu
                                                  : st.events_processed);
        out->as_dropped_events = (uint32_t)(st.dropped_events > 0xFFFFFFFFu
                                                ? 0xFFFFFFFFu
                                                : st.dropped_events);
        out->as_dropped_impacts = (uint32_t)(st.dropped_impacts > 0xFFFFFFFFu
                                                 ? 0xFFFFFFFFu
                                                 : st.dropped_impacts);
        out->as_underruns = st.underruns;
        out->as_active_voices = st.active_voices;
        out->as_limiter_blocks = st.limiter_blocks;
    }
    rt_copy_str(out->last_error, sizeof(out->last_error),
                g_rt.error[0] ? g_rt.error : "");
    return MT_WEB_RT_OK;
}

int mt_web_rt_audio_set_page_state(int visible, int paused) {
    if (!g_rt.initialized)
        return MT_WEB_RT_ERR_STATE;
    g_rt.audio_page_visible = visible ? 1 : 0;
    g_rt.audio_page_paused = paused ? 1 : 0;
    rt_audio_refresh_gate();
    return MT_WEB_RT_OK;
}

int mt_web_rt_audio_sync(void) {
    if (!g_rt.initialized)
        return MT_WEB_RT_ERR_STATE;
    /* T-263: rt_audio_sync_from_settings(1) уже применяет desc; второй вызов
     * не нужен (двойной desc-сет при старом parity обнулял применение). */
    rt_audio_sync_from_settings(1);
    return MT_WEB_RT_OK;
}

const float *mt_web_rt_audio_render(uint32_t frames) {
    if (!g_rt.initialized || !g_rt.audio_inited)
        return NULL;
    if (frames == 0u || frames > (uint32_t)APP_WEB_AUDIO_MAX_FRAMES)
        return NULL;
    rt_audio_refresh_gate();
    as_render(g_rt.audio_out, frames, APP_WEB_AUDIO_CHANNELS);
    g_rt.audio_render_calls++;
    g_rt.audio_render_frames += frames;
    return g_rt.audio_out;
}

static void rt_control_push_ui(void);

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
    rt_ui_apply_lists();
    g_rt.uist.level_id = 0u;
    g_rt.uist.level_cursor = 0u;
    g_rt.uist.drone_preset_id = 0u;
    g_rt.uist.preset_cursor = 0u;
    if (g_rt.storage.active_drone_id[0]) {
        int pi;
        for (pi = 0; pi < g_rt.preset_count; pi++) {
            if (strcmp(g_rt.presets[pi].id, g_rt.storage.active_drone_id) == 0) {
                g_rt.uist.drone_preset_id = (uint32_t)pi;
                g_rt.uist.preset_cursor = (uint32_t)pi;
                break;
            }
        }
    }
    if (ui_settings_apply(g_rt.ui, &g_rt.uist, &g_rt.storage.ui) != UI_OK) {
        rt_set_error("ui_settings_apply failed");
        return MT_WEB_RT_ERR_CONFIG;
    }
    ui_gfx_set(g_rt.ui, &g_rt.storage.gfx);
    ui_a11y_set(g_rt.ui, g_rt.storage.a11y_flicker_reduce, g_rt.storage.a11y_flashes);
    ui_flight_log_set(g_rt.ui, g_rt.storage.flight_log);
    ui_vtx_set(g_rt.ui, &g_rt.storage.vtx);
    ui_audio_set(g_rt.ui, &g_rt.storage.audio); /* T-255: fuckpv.audio.v1 */
    rt_control_push_ui();
    return MT_WEB_RT_OK;
}

static void rt_web_profile_sanitize(hid_profile *prof) {
    if (!prof)
        return;
    /* Web-опрос привязан к requestAnimationFrame (16–50+ мс): 50 мс desktop-
     * failsafe даёт ложные срабатывания при просадке кадра; 250 мс сохраняет
     * защиту при реальной потере устройства. */
    if (prof->failsafe_timeout_ms < 250u)
        prof->failsafe_timeout_ms = 250u;
}

/* T-250: приоритет источников web-ввода — WebHID, затем Gamepad, затем
 * клавиатурный fallback. Сохранённый hp_pref_path (например, старый Gamepad)
 * не должен перекрывать доступный WebHID. */
static int rt_hid_open_priority(void) {
    hid_device_config cfg;
    hid_device_info devs[16];
    int n;
    int pick;
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = (uint32_t)sizeof(cfg);
    cfg.channels = 16u;
    cfg.poll_hz = 1000u;
    cfg.backend = HID_BACKEND_AUTO;
    cfg.flags = HID_OPEN_KEYBOARD_FALLBACK | HID_OPEN_AUTO_RECONNECT;
    cfg.read_timeout_ms = 1u;
    memset(devs, 0, sizeof(devs));
    n = hid_enumerate(devs, 16);
    if (n < 0)
        n = 0;
    pick = hid__web_pick_device(devs, n);
    /* Сбрасываем устаревшее предпочтение, чтобы hid_open(AUTO) не выбрал
     * Gamepad по старому пути; выбранный путь запомнится после open. */
    hid__hotplug_set_preference(pick >= 0 ? devs[pick].path : NULL, 0);
    if (pick >= 0 && hid_open((mt_id_t)pick, &cfg) == 0)
        return 1;
    return hid_open(HID_DEVICE_ANY, &cfg) == 0 ? 1 : 0;
}

static int rt_setup_hid(void) {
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
        /* T-250: web-профиль без layout_override использует EdgeTX Classic
         * layout по умолчанию; без него калибровка (hid_calibration_finish)
         * не завершается и настройки калибровки не сохраняются. */
        if (prof.layout.axis_count == 0u)
            hid__default_layout(&prof.layout);
        /* T-250: универсальный аддитивный auto-mapping AUX/ARM для любого
         * пульта/сохранённого профиля (явные свитчи сохраняются). */
        hid__fill_auto_switches(&prof, &prof.layout, &prof);
        rt_web_profile_sanitize(&prof);
        (void)hid_set_profile(&prof);
    }
    if (rt_hid_open_priority()) {
        hid_status hs;
        memset(&hs, 0, sizeof(hs));
        hs.struct_size = (uint32_t)sizeof(hs);
        hid_get_status(&hs);
        g_rt.input_source = (int)hs.backend;
        g_rt.hid_open = 1;
    } else {
        g_rt.input_source = (int)HID_BACKEND_KEYBOARD;
        g_rt.hid_open = 0;
    }
    g_rt.hid_ready = 1;
    g_rt.hid_last_backend = g_rt.input_source;
    g_rt.hid_last_count = -1;
    return MT_WEB_RT_OK;
}

/* T-250: реальное переключение источника при появлении/потере WebHID/Gamepad. */
static void rt_hid_reopen(void) {
    hid_status hs;
    if (!g_rt.hid_ready)
        return;
    if (g_rt.hid_open)
        (void)hid_close();
    /* T-250: не отдавать failsafe-сэмпл с AUX1 low на время переключения
     * keyboard fallback -> WebHID: держим последний валидный сэмпл (ZOH). */
    hid__preserve_hold_next_open(1);
    memset(&hs, 0, sizeof(hs));
    hs.struct_size = (uint32_t)sizeof(hs);
    if (rt_hid_open_priority()) {
        hid_get_status(&hs);
        g_rt.input_source = (int)hs.backend;
        g_rt.hid_open = 1;
    } else {
        hid__preserve_hold_next_open(0);
        g_rt.input_source = (int)HID_BACKEND_KEYBOARD;
        g_rt.hid_open = 0;
    }
    g_rt.hid_last_backend = g_rt.input_source;
    g_rt.hid_reopen_count++;
}

static void rt_refresh_hid(int force) {
    hid_device_info devs[16];
    int n;
    int desired = (int)HID_BACKEND_KEYBOARD;
    int pick;
    if (!g_rt.hid_ready)
        return;
    if (!force && g_rt.frame_no < g_rt.hid_refresh_frame + 30u)
        return;
    g_rt.hid_refresh_frame = g_rt.frame_no;
    memset(devs, 0, sizeof(devs));
    n = hid_enumerate(devs, 16);
    if (n < 0)
        n = 0;
    pick = hid__web_pick_device(devs, n);
    if (pick >= 0)
        desired = (int)devs[pick].backend;
    if (force || !g_rt.hid_open || desired != g_rt.input_source) {
        g_rt.hid_last_count = n;
        rt_hid_reopen();
    }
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
    g_rt.window_focus = 1;
    g_rt.font_rev = 0xFFFFFFFFu;
    g_rt.gfx_osd_palette_state = -1;
    rt_catalog_defaults();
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
    (void)quality_low;
#if defined(__EMSCRIPTEN__)
    rc.dialect = RR_SHADER_ES100;
#else
    rc.dialect = RR_SHADER_GLSL120;
#endif
    /* T-250: стартовые значения до применения сохранённых/дефолтных настроек
     * из UI (desktop всегда работает с HIGH; scale задаёт пресет). */
    rc.quality = RR_QUALITY_HIGH;
    rc.internal_scale_pct = 100;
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
    /* T-259: инициализация синтезатора по fuckpv.audio.v1 (дефолты/профиль/
     * block_frames/дескриптор пресета); ошибка аудио не ломает игру. */
    g_rt.audio_page_visible = 1;
    g_rt.audio_page_paused = 0;
    g_rt.audio_have_applied_settings = 0;
    g_rt.audio_inited = 0;
    rt_audio_sync_from_settings(1);
    /* T-250: применить сохранённые/дефолтные настройки графики сразу после
     * загрузки storage и создания UI (quality/scale/пост/visibility/камера/OSD). */
    rt_sync_gfx_from_ui();
    g_rt.initialized = 1;
    return MT_WEB_RT_OK;
}

void mt_web_rt_shutdown(void) {
    int i;
    if (g_rt.started) {
        (void)mt_web_rt_settings_save();
    }
    rt_audio_shutdown();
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
    rt_audio_apply_desc();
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
    return MT_WEB_RT_OK;
}

/* T-219: карта профилей localStorage (fuckpv.drone_control.v1): поиск/создание
 * профиля активного дрона, применение в in-memory BF, сохранение ключа и
 * публикация состояния в UI-экран «Профиль управления». */
static int rt_find_drone_idx(const char *id) {
    int i;
    if (!id || !id[0])
        return -1;
    for (i = 0; i < g_rt.storage.drone_count; i++) {
        if (strcmp(g_rt.storage.drones[i].drone_id, id) == 0)
            return i;
    }
    return -1;
}

static int rt_ensure_drone_idx(const char *id) {
    int idx;
    const char *use = (id && id[0]) ? id : "drone_5_freestyle";
    idx = rt_find_drone_idx(use);
    if (idx >= 0)
        return idx;
    if (g_rt.storage.drone_count >= APP_DRONE_CONTROL_STORE_MAX)
        return 0;
    idx = g_rt.storage.drone_count;
    memset(&g_rt.storage.drones[idx], 0, sizeof(g_rt.storage.drones[idx]));
    {
        char err[160];
        err[0] = '\0';
        if (app_drone_control_load_for_drone(NULL, NULL, use, &g_rt.storage.drones[idx], err,
                                             sizeof(err), NULL, 0u) < 0)
            app_drone_control_default_for_drone_id(use, &g_rt.storage.drones[idx]);
    }
    g_rt.storage.drone_count++;
    return idx;
}

static void rt_control_push_ui(void) {
    ui_control_info info;
    int i;
    const app_drone_control_profile *p;
    int idx;
    if (!g_rt.ui || !g_rt.ui_ready)
        return;
    memset(&info, 0, sizeof(info));
    /* T-250: профиль активного дрона создаётся/публикуется и до старта полёта
     * (меню SETTINGS > ДРОН/VTX > PID/рейты > ОТКРЫТЬ), а не только в полёте. */
    if (!g_rt.storage.active_drone_id[0])
        snprintf(g_rt.storage.active_drone_id, sizeof(g_rt.storage.active_drone_id), "%s",
                 "drone_5_freestyle");
    idx = rt_ensure_drone_idx(g_rt.storage.active_drone_id);
    if (idx < 0 && g_rt.storage.drone_count > 0)
        idx = 0;
    p = (g_rt.drone_ctl.active_drone_id[0] || g_rt.drone_ctl.dirty)
            ? &g_rt.drone_ctl.draft
            : (idx >= 0 ? &g_rt.storage.drones[idx] : NULL);
    if (p) {
        snprintf(info.drone_id, sizeof(info.drone_id), "%s", p->drone_id);
        snprintf(info.name, sizeof(info.name), "%s", p->name);
        snprintf(info.source, sizeof(info.source), "%s", p->source);
        info.has_profile = 1;
        for (i = 0; i < UI_CONTROL_FIELDS; i++) {
            int v = 0;
            if (app_drone_control_field_get(p, i, &v))
                info.field[i] = v;
        }
    }
    info.dirty = g_rt.drone_ctl.dirty ? 1 : 0;
    info.armed = g_rt.fc ? fc_control_is_armed(g_rt.fc) : 0;
    info.external_change = g_rt.drone_control_external ? 1 : 0;
    snprintf(info.warning, sizeof(info.warning), "%s", g_rt.drone_control_warn);
    snprintf(info.error, sizeof(info.error), "%s", g_rt.drone_ctl.last_error);
    ui_control_info_set(g_rt.ui, &info);
}

static void rt_control_save_key(void) {
    char err[160];
    if (!g_rt.storage_bound)
        return;
    if (app_web_storage_save_drone_control(&g_rt.storage, &g_web_io, err, sizeof(err)) != 0) {
        snprintf(g_rt.drone_control_warn, sizeof(g_rt.drone_control_warn), "%s",
                 err[0] ? err : "drone_control save failed");
        rt_set_error("drone_control save: %s", err[0] ? err : "failed");
    }
}

/* Сделать дрон активным в карте профилей (старт/смена дрона): профиль из карты
 * или дефолт класса, active_drone_id сохраняется в fuckpv.drone_control.v1. */
static void rt_set_active_drone(const char *id) {
    int idx;
    char err[160];
    if (!id || !id[0])
        return;
    idx = rt_ensure_drone_idx(id);
    snprintf(g_rt.storage.active_drone_id, sizeof(g_rt.storage.active_drone_id), "%s", id);
    if (g_rt.storage.corrupt_drone_control)
        return;
    snprintf(g_rt.drone_ctl.active_drone_id, sizeof(g_rt.drone_ctl.active_drone_id), "%s", id);
    g_rt.drone_ctl.dirty = 0;
    g_rt.drone_ctl.committed = g_rt.storage.drones[idx];
    g_rt.drone_ctl.draft = g_rt.storage.drones[idx];
    rt_control_save_key();
    (void)err;
}

/* T-218/T-219: применить активный per-drone профиль управления из
 * fuckpv.drone_control.v1 в in-memory BF (старт/смена дрона). В web нет файлового
 * NVM — профиль живёт в localStorage; при отсутствии/повреждении ключа
 * используется дефолт класса. */
static void rt_apply_stored_drone_control(void) {
    const app_drone_control_profile *prof = NULL;
    char err[160];
    int rolled = 0;
    int rc;
    int idx;
    if (!g_rt.fc)
        return;
    if (!g_rt.storage.active_drone_id[0])
        snprintf(g_rt.storage.active_drone_id, sizeof(g_rt.storage.active_drone_id), "%s",
                 "drone_5_freestyle");
    idx = rt_ensure_drone_idx(g_rt.storage.active_drone_id);
    if (g_rt.storage.drone_count <= 0)
        idx = 0;
    prof = &g_rt.storage.drones[idx];
    app_drone_control_state_init(&g_rt.drone_ctl);
    if (app_drone_control_set_active(&g_rt.drone_ctl, prof, err, sizeof(err)) != 0)
        snprintf(g_rt.drone_control_warn, sizeof(g_rt.drone_control_warn), "%s", err);
    rc = app_drone_control_apply_to_fc(g_rt.fc, prof, 0, &rolled, err, sizeof(err));
    if (rc == 0) {
        g_rt.drone_control_applies++;
        g_rt.drone_control_external = 0;
        g_rt.drone_control_warn[0] = '\0';
    } else {
        snprintf(g_rt.drone_control_warn, sizeof(g_rt.drone_control_warn), "%s", err);
        snprintf(g_rt.storage.drone_warn, sizeof(g_rt.storage.drone_warn), "%s", err);
    }
    rt_control_push_ui();
}

/* T-001: активный drone_id для effective-настроек ESC (localStorage). */
static void rt_esc_drone_id(char *out, size_t cap) {
    int pid;
    if (!out || cap == 0u)
        return;
    out[0] = '\0';
    if (g_rt.storage.active_drone_id[0]) {
        rt_copy_str(out, cap, g_rt.storage.active_drone_id);
        return;
    }
    pid = (int)g_rt.uist.drone_preset_id;
    if (pid >= 0 && pid < g_rt.preset_count && g_rt.presets[pid].id[0]) {
        rt_copy_str(out, cap, g_rt.presets[pid].id);
        return;
    }
    rt_copy_str(out, cap, "drone_5_freestyle");
}

/* T-001: применить fuckpv.esc.v1 к 4 ESC мира (детерминированная точка). */
static void rt_esc_apply_world(cp_world *w) {
    char drone[APP_ESC_DRONE_ID_MAX];
    if (!w || !g_rt.storage.have_esc || g_rt.storage.corrupt_esc)
        return;
    rt_esc_drone_id(drone, sizeof(drone));
    if (app_esc_settings_apply_to_world(&g_rt.storage.esc, w, drone) != 0)
        rt_set_error("esc settings apply failed");
    else {
        rt_audio_sync_esc_config();
        rt_audio_apply_desc();
    }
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
    /* T-003-esc_simulation_bluejay: bidir DShot telemetry + RPM filter в web. */
    fcfg.enable_dshot_telemetry = 1u;
    fcfg.enable_rpm_filter = 1u;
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
    rt_esc_apply_world(nw);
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
    /* T-218: профиль активного дрона из localStorage применяется к in-memory BF. */
    rt_apply_stored_drone_control();
    g_rt.have_out = 0;
    g_rt.fc_tick = 0u;
    g_rt.tick = 0u;
    g_rt.was_crashed = 0u;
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
    rt_audio_scene_start();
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
    g_rt.loading_active = 0;
    if (g_rt.ui_ready) {
        (void)ui_go(g_rt.ui, &g_rt.uist, UI_SCREEN_FLIGHT, (mt_tick_t)g_rt.tick);
    }
    rt_audio_refresh_gate();
    return MT_WEB_RT_OK;
}

/* T-250: запуск без уровня — меню MAIN (паритет desktop). */
int mt_web_rt_menu_start(void) {
    if (!g_rt.initialized)
        return MT_WEB_RT_ERR_STATE;
    g_rt.started = 1;
    g_rt.menu_started = 1;
    g_rt.flight = 0;
    g_rt.loading_active = 0;
    if (g_rt.ui_ready)
        (void)ui_go(g_rt.ui, &g_rt.uist, UI_SCREEN_MAIN, (mt_tick_t)g_rt.tick);
    rt_audio_refresh_gate();
    return MT_WEB_RT_OK;
}

static void rt_reset_flight_state(void) {
    if (g_rt.world) {
        cp_reset(g_rt.world, &g_rt.desc, g_rt.desc.master_seed);
        rt_esc_apply_world(g_rt.world);
    }
    if (g_rt.fc) {
        fc_reset(g_rt.fc, &g_rt.fcfg);
        /* T-250: quick restart — как desktop app_reset_flight: arm_lock до
         * явного AUX low->high (защита от удержанного ARM-тумблера). */
        (void)fc_force_disarm(g_rt.fc);
    }
    g_rt.was_crashed = 0u;
    g_rt.have_out = 0;
    g_rt.fc_tick = 0u;
    g_rt.sim_time_s = 0.0f;
    g_rt.font_rev = 0xFFFFFFFFu;
    g_rt.font_loaded = 0;
    memset(&g_rt.fcout, 0, sizeof(g_rt.fcout));
    if (g_rt.world)
        cp_get_state(g_rt.world, &g_rt.st);
    if (g_rt.fc) {
        fc_rc_input rc0;
        rt_neutral_rc(&rc0);
        fc_set_rc(g_rt.fc, &rc0);
    }
    mt_vl_state_init(&g_rt.vl_state);
    mt_cam_vib_init(&g_rt.vib);
    rt_audio_scene_start();
}

/* ------------------------------- frame -------------------------------- */

static void rt_apply_stick_mode(mt_rc_frame *rf, uint8_t mode) {
    app_rc_apply_stick_mode(rf, mode);
}

static void rt_sim_tick(void) {
    mt_input_tick_sample ts;
    mt_rc_frame rf;
    fc_rc_input fc_rc;
    cp_esc_input in;
    fc_sensors fs;
    int ok = 0;
    if (g_rt.hid_ready) {
#if defined(__EMSCRIPTEN__)
        if ((g_rt.tick & 7u) == 0u)
            (void)hid__web_poll();
#endif
        memset(&ts, 0, sizeof(ts));
        memset(&rf, 0, sizeof(rf));
        if (hid_tick_begin((mt_tick_t)g_rt.tick, &ts) == 0) {
            hid_to_rc(&ts, &rf);
            rt_apply_stick_mode(&rf, g_rt.cur_ui.stick_mode);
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
    {
        int k;
        for (k = 0; k < 16; k++)
            g_rt.fc_rc_us[k] = fc_rc.rc_us[k];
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
    /* T-006: BF DShot-команды -> cp_esc_input (валидный кадр для целевых моторов). */
    {
        fc_sitl_dshot_cmd cmd;
        while (fc_sitl_dshot_cmd_pop(&cmd)) {
            int k;
            for (k = 0; k < 4; k++) {
                if (cmd.motor_mask & (uint8_t)(1u << k))
                    in.dshot[k] = cmd.command;
            }
            if (cmd.motor_mask != 0u)
                in.dshot_valid = 0x0Fu;
        }
    }
    cp_step(g_rt.world, &in, &g_rt.st);
    /* T-250: защита после crash/respawn паритетна desktop T-212 — force disarm
     * (arm_lock до явного AUX low->high) и сброс контура FC при respawn. */
    if (g_rt.fc) {
        if ((g_rt.st.flags & CP_STATE_FLAG_CRASHED) != 0u) {
            if (!g_rt.was_crashed)
                (void)fc_force_disarm(g_rt.fc);
            g_rt.was_crashed = 1u;
        } else {
            g_rt.was_crashed = 0u;
        }
        if ((g_rt.st.flags & CP_STATE_FLAG_RESPAWNED) != 0u) {
            rt_esc_apply_world(g_rt.world);
            (void)fc_on_respawn(g_rt.fc);
        }
        mt_sim_fc_fill_sensors(&g_rt.st, g_rt.fc_tick, &fs);
        fc_step(g_rt.fc, &fs, &g_rt.fcout);
        g_rt.have_out = 1;
        g_rt.fc_tick++;
    }
    rt_audio_sim_tick();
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

static void rt_sync_storage_from_runtime(void) {
    if (g_rt.ui_ready) {
        ui_settings_get(g_rt.ui, &g_rt.storage.ui);
        ui_gfx_get(g_rt.ui, &g_rt.storage.gfx);
        ui_a11y_get(g_rt.ui, &g_rt.storage.a11y_flicker_reduce, &g_rt.storage.a11y_flashes);
        g_rt.storage.flight_log = ui_flight_log_get(g_rt.ui);
        ui_vtx_get(g_rt.ui, &g_rt.storage.vtx);
        ui_audio_get(g_rt.ui, &g_rt.storage.audio); /* T-255 */
        g_rt.cur_ui = g_rt.storage.ui;
    }
    if (g_rt.hid_ready) {
        const hid_profile *p = hid_get_profile();
        if (p && p->struct_size == (uint32_t)sizeof(hid_profile))
            g_rt.storage.hid = *p;
    }
}

/* T-219: события экрана «Профиль управления» в web (draft -> apply в
 * in-memory BF -> карта профилей + fuckpv.drone_control.v1, BF wins при
 * обновлении/открытии). */
static void rt_control_ui_event(const ui_event *ev) {
    uint32_t a;
    char err[160];
    if (!ev || ev->type != UI_EVT_VALUE_CHANGED)
        return;
    a = ev->a;
    if (a >= UI_CTRL_EVT_FIELD_BASE &&
        a < UI_CTRL_EVT_FIELD_BASE + (uint32_t)APP_DRONE_CONTROL_FIELD_COUNT) {
        int field = (int)(a - UI_CTRL_EVT_FIELD_BASE);
        int delta = (int)(int32_t)ev->b;
        if (!g_rt.drone_ctl.active_drone_id[0]) {
            int idx = rt_find_drone_idx(g_rt.storage.active_drone_id);
            if (idx < 0) {
                const char *id = g_rt.storage.active_drone_id[0]
                                     ? g_rt.storage.active_drone_id
                                     : "drone_5_freestyle";
                idx = rt_ensure_drone_idx(id);
                if (!g_rt.storage.active_drone_id[0])
                    snprintf(g_rt.storage.active_drone_id, sizeof(g_rt.storage.active_drone_id),
                             "%s", id);
            }
            app_drone_control_state_init(&g_rt.drone_ctl);
            app_drone_control_set_active(&g_rt.drone_ctl, &g_rt.storage.drones[idx], err,
                                         sizeof(err));
        }
        if (app_drone_control_field_step(&g_rt.drone_ctl.draft, field, delta)) {
            app_drone_control_mark_dirty(&g_rt.drone_ctl, &g_rt.drone_ctl.draft);
            rt_control_push_ui();
        }
        return;
    }
    switch (a) {
    case UI_CTRL_EVT_APPLY: {
        int rolled = 0;
        int rc;
        int idx;
        if (!g_rt.drone_ctl.dirty)
            break;
        if (!g_rt.fc) {
            /* T-250: до старта полёта применяем черновик в storage (карта профилей). */
            idx = rt_ensure_drone_idx(g_rt.drone_ctl.active_drone_id[0]
                                          ? g_rt.drone_ctl.active_drone_id
                                          : g_rt.storage.active_drone_id);
            if (!g_rt.drone_ctl.active_drone_id[0])
                snprintf(g_rt.drone_ctl.active_drone_id, sizeof(g_rt.drone_ctl.active_drone_id),
                         "%s", g_rt.storage.drones[idx].drone_id);
            g_rt.storage.drones[idx] = g_rt.drone_ctl.draft;
            g_rt.storage.drones[idx].source[0] = '\0';
            snprintf(g_rt.storage.drones[idx].source, sizeof(g_rt.storage.drones[idx].source),
                     "%s", "snapshot");
            g_rt.drone_ctl.committed = g_rt.storage.drones[idx];
            g_rt.drone_ctl.draft = g_rt.storage.drones[idx];
            g_rt.drone_ctl.dirty = 0;
            g_rt.drone_ctl.applies++;
            g_rt.drone_ctl.last_error[0] = '\0';
            g_rt.drone_control_applies++;
            snprintf(g_rt.storage.active_drone_id, sizeof(g_rt.storage.active_drone_id), "%s",
                     g_rt.storage.drones[idx].drone_id);
            rt_control_save_key();
            rt_control_push_ui();
            break;
        }
        err[0] = '\0';
        rc = app_drone_control_apply_to_fc(g_rt.fc, &g_rt.drone_ctl.draft, 0, &rolled, err,
                                           sizeof(err));
        if (rc == 0) {
            bf_host_parity_cfg cfg;
            app_drone_control_profile rb;
            if (fc_control_read(g_rt.fc, &cfg) == 0) {
                memset(&rb, 0, sizeof(rb));
                app_drone_control_from_cfg(&cfg, &rb);
                snprintf(rb.drone_id, sizeof(rb.drone_id), "%s", g_rt.drone_ctl.draft.drone_id);
                snprintf(rb.name, sizeof(rb.name), "%s", g_rt.drone_ctl.draft.name);
                snprintf(rb.class_name, sizeof(rb.class_name), "%s",
                         g_rt.drone_ctl.draft.class_name);
                if (rb.profile_version <= 0)
                    rb.profile_version = 1;
                rb.source[0] = '\0';
                snprintf(rb.source, sizeof(rb.source), "%s", "snapshot");
                g_rt.drone_ctl.committed = rb;
                g_rt.drone_ctl.draft = rb;
            } else {
                g_rt.drone_ctl.committed = g_rt.drone_ctl.draft;
            }
            g_rt.drone_ctl.dirty = 0;
            g_rt.drone_ctl.applies++;
            g_rt.drone_ctl.last_error[0] = '\0';
            g_rt.drone_control_applies++;
            g_rt.drone_control_external = 0;
            g_rt.drone_control_warn[0] = '\0';
            idx = rt_ensure_drone_idx(g_rt.drone_ctl.active_drone_id);
            g_rt.storage.drones[idx] = g_rt.drone_ctl.committed;
            snprintf(g_rt.storage.active_drone_id, sizeof(g_rt.storage.active_drone_id), "%s",
                     g_rt.drone_ctl.active_drone_id);
            rt_control_save_key();
        } else {
            snprintf(g_rt.drone_ctl.last_error, sizeof(g_rt.drone_ctl.last_error), "%s",
                     err[0] ? err : "apply failed");
            snprintf(g_rt.drone_control_warn, sizeof(g_rt.drone_control_warn), "%s",
                     err[0] ? err : "apply failed");
            g_rt.drone_ctl.last_error_code = rc;
        }
        rt_control_push_ui();
        break;
    }
    case UI_CTRL_EVT_DISCARD:
    case UI_CTRL_EVT_DISCARD_CONFIRMED:
        app_drone_control_discard_dirty(&g_rt.drone_ctl);
        rt_control_push_ui();
        break;
    case UI_CTRL_EVT_RESET: {
        app_drone_control_profile def;
        const char *id = g_rt.drone_ctl.active_drone_id[0] ? g_rt.drone_ctl.active_drone_id
                                                            : g_rt.storage.active_drone_id;
        app_drone_control_default_for_drone_id(id[0] ? id : "drone_5_freestyle", &def);
        app_drone_control_mark_dirty(&g_rt.drone_ctl, &def);
        rt_control_push_ui();
        break;
    }
    case UI_CTRL_EVT_REFRESH:
    case UI_CTRL_EVT_OPEN: {
        int idx;
        if (!g_rt.fc) {
            /* T-250: до старта полёта BF ещё не создан — профиль из storage/дефолта. */
            idx = rt_ensure_drone_idx(g_rt.storage.active_drone_id[0]
                                          ? g_rt.storage.active_drone_id
                                          : "drone_5_freestyle");
            if (!g_rt.storage.active_drone_id[0])
                snprintf(g_rt.storage.active_drone_id, sizeof(g_rt.storage.active_drone_id),
                         "%s", "drone_5_freestyle");
            g_rt.drone_ctl.dirty = 0;
            g_rt.drone_ctl.committed = g_rt.storage.drones[idx];
            g_rt.drone_ctl.draft = g_rt.storage.drones[idx];
            snprintf(g_rt.drone_ctl.active_drone_id, sizeof(g_rt.drone_ctl.active_drone_id),
                     "%s", g_rt.storage.drones[idx].drone_id);
            rt_control_push_ui();
            break;
        }
        {
            bf_host_parity_cfg cfg;
            app_drone_control_profile bf;
            app_drone_control_profile old;
            int external = 0;
            if (fc_control_read(g_rt.fc, &cfg) != 0)
                break;
            memset(&bf, 0, sizeof(bf));
            app_drone_control_from_cfg(&cfg, &bf);
            idx = rt_ensure_drone_idx(g_rt.storage.active_drone_id);
            old = g_rt.storage.drones[idx];
            external = app_drone_control_cfg_matches(&old, &cfg) ? 0 : 1;
            snprintf(bf.drone_id, sizeof(bf.drone_id), "%s", old.drone_id);
            snprintf(bf.name, sizeof(bf.name), "%s", old.name);
            snprintf(bf.class_name, sizeof(bf.class_name), "%s", old.class_name);
            snprintf(bf.source, sizeof(bf.source), "%s", "snapshot");
            if (bf.profile_version <= 0)
                bf.profile_version = old.profile_version > 0 ? old.profile_version : 1;
            if (g_rt.drone_ctl.dirty) {
                g_rt.drone_ctl.committed = bf;
            } else {
                g_rt.drone_ctl.committed = bf;
                g_rt.drone_ctl.draft = bf;
            }
            g_rt.storage.drones[idx] = bf;
            g_rt.drone_control_external = external;
            if (external)
                snprintf(g_rt.drone_control_warn, sizeof(g_rt.drone_control_warn), "%s",
                         "BF changed externally: snapshot updated from BF");
            rt_control_save_key();
            rt_control_push_ui();
        }
        break;
    }
    default:
        break;
    }
}

/* T-255: зеркало UI -> storage.audio + сохранение fuckpv.audio.v1 (и остальных
 * ключей тем же mt_web_rt_settings_save, как на desktop). */
static void rt_audio_ui_sync(void) {
    if (!g_rt.ui || !g_rt.ui_ready)
        return;
    ui_audio_get(g_rt.ui, &g_rt.storage.audio);
    rt_audio_sync_from_settings(0);
    if (g_rt.storage_bound)
        (void)mt_web_rt_settings_save();
}

static void rt_poll_ui_events(void) {
    ui_event evs[16];
    uint32_t n;
    uint32_t i;
    if (!g_rt.ui || !g_rt.ui_ready)
        return;
    for (;;) {
        n = ui_poll_events(g_rt.ui, evs, 16u);
        if (n == 0u)
            break;
        for (i = 0u; i < n; i++) {
            rt_control_ui_event(&evs[i]);
            if (evs[i].type == UI_EVT_VALUE_CHANGED) {
                uint32_t ea = evs[i].a;
                if ((ea >= UI_AUDIO_EVT_FIELD_BASE &&
                     ea < UI_AUDIO_EVT_FIELD_BASE + (uint32_t)UI_AUDIO_FIELD_COUNT) ||
                    ea == UI_AUDIO_EVT_CLOSE)
                    rt_audio_ui_sync();
            }
            if (evs[i].type == UI_EVT_SCREEN_CHANGED &&
                evs[i].b == (uint32_t)UI_SCREEN_SETTINGS) {
                ui_event ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = UI_EVT_VALUE_CHANGED;
                ev.a = UI_CTRL_EVT_REFRESH;
                rt_control_ui_event(&ev);
            }
        }
    }
}

static void rt_ui_set_loading(int active, uint8_t pct, uint8_t stage) {
    g_rt.loading_active = active ? 1 : 0;
    g_rt.loading_pct = pct;
    g_rt.loading_stage = stage;
    if (g_rt.ui && g_rt.ui_ready)
        ui_loading_set(g_rt.ui, (uint8_t)(active ? 1u : 0u), pct, stage);
}

static void rt_process_ui_requests(void) {
    uint32_t req;
    if (!g_rt.ui || !g_rt.ui_ready)
        return;
    req = g_rt.uist.pending_request;
    if (req == 0u)
        return;
    g_rt.uist.pending_request = 0u;
    if (req & (UI_REQ_CALIBRATION_SAVE | UI_REQ_SAVE_HID_PROFILE)) {
        rt_sync_storage_from_runtime();
        (void)mt_web_rt_settings_save();
    }
    if (req & UI_REQ_SAVE_SETTINGS) {
        rt_sync_storage_from_runtime();
        (void)mt_web_rt_settings_save();
    }
    if (req & (UI_REQ_LOAD_LEVEL | UI_REQ_START_FLIGHT)) {
        int lid = (int)g_rt.uist.level_id;
        int pid = (int)g_rt.uist.drone_preset_id;
        if (lid < 0 || lid >= g_rt.level_count)
            lid = 0;
        if (pid < 0 || pid >= g_rt.preset_count)
            pid = 0;
        if (pid < g_rt.preset_count && g_rt.presets[pid].id[0])
            rt_set_active_drone(g_rt.presets[pid].id);
        g_rt.action_op = 1;
        g_rt.action_level = lid;
        g_rt.action_preset = pid;
        g_rt.action_start = (req & UI_REQ_START_FLIGHT) ? 1 : 0;
        g_rt.action_pending = 1;
        g_rt.action_error[0] = '\0';
        rt_ui_set_loading(1, 10u, UI_LOAD_STAGE_READ);
    } else if (req & UI_REQ_APPLY_PRESET) {
        int pid = (int)g_rt.uist.drone_preset_id;
        if (pid < 0 || pid >= g_rt.preset_count)
            pid = 0;
        if (pid < g_rt.preset_count && g_rt.presets[pid].id[0]) {
            rt_set_active_drone(g_rt.presets[pid].id);
            if (g_rt.fc)
                rt_apply_stored_drone_control();
        }
        g_rt.action_op = 2;
        g_rt.action_level = 0;
        g_rt.action_preset = pid;
        g_rt.action_start = 0;
        g_rt.action_pending = 1;
        g_rt.action_error[0] = '\0';
    }
    if (req & UI_REQ_RESUME_FLIGHT) {
        /* экран уже переключён ui_layer; тики возобновятся по screen==FLIGHT */
        rt_audio_refresh_gate();
    }
    if (req & (UI_REQ_RESTART_FLIGHT | UI_REQ_QUICK_RESTART)) {
        rt_reset_flight_state();
        g_rt.flight = 1;
        rt_ui_set_loading(0, 100u, UI_LOAD_STAGE_READY);
        if (g_rt.ui_ready && g_rt.uist.screen != UI_SCREEN_FLIGHT)
            (void)ui_go(g_rt.ui, &g_rt.uist, UI_SCREEN_FLIGHT, (mt_tick_t)g_rt.tick);
        rt_audio_refresh_gate();
    }
    if (req & UI_REQ_EXIT_FLIGHT) {
        g_rt.flight = 0;
        rt_ui_set_loading(0, 100u, UI_LOAD_STAGE_READY);
        rt_audio_refresh_gate();
    }
    if (req & UI_REQ_QUIT_APP)
        g_rt.quit_requested = 1;
    if (req & (UI_REQ_SAVE_PRESET | UI_REQ_DELETE_PRESET | UI_REQ_OPEN_REPLAY |
               UI_REQ_SAVE_RESULT | UI_REQ_SFX_UI | UI_REQ_SAVE_RECORDS | UI_REQ_TOGGLE_PAUSE)) {
        /* desktop: no-op/лог; на web сохранений записей/пресетов нет (No post-MVP). */
    }
}

int mt_web_rt_action_finish(int ok, const char *msg) {
    int op = g_rt.action_op;
    int start = g_rt.action_start;
    if (!g_rt.action_pending && op == 0)
        return MT_WEB_RT_OK;
    g_rt.action_pending = 0;
    g_rt.action_op = 0;
    if (!ok) {
        rt_copy_str(g_rt.action_error, sizeof(g_rt.action_error), msg ? msg : "load failed");
        rt_set_error("action: %s", g_rt.action_error);
        rt_ui_set_loading(0, 0u, UI_LOAD_STAGE_READ);
        if (g_rt.ui_ready && g_rt.uist.screen == UI_SCREEN_FLIGHT)
            (void)ui_go(g_rt.ui, &g_rt.uist, UI_SCREEN_LEVELS, (mt_tick_t)g_rt.tick);
        return MT_WEB_RT_ERR_CONFIG;
    }
    if (op == 1 && start) {
        int rc = rt_build_scene();
        if (rc != MT_WEB_RT_OK) {
            rt_ui_set_loading(0, 0u, UI_LOAD_STAGE_READ);
            if (g_rt.ui_ready && g_rt.uist.screen == UI_SCREEN_FLIGHT)
                (void)ui_go(g_rt.ui, &g_rt.uist, UI_SCREEN_LEVELS, (mt_tick_t)g_rt.tick);
            return rc;
        }
        g_rt.flight = 1;
        rt_ui_set_loading(0, 100u, UI_LOAD_STAGE_READY);
        if (g_rt.ui_ready)
            (void)ui_go(g_rt.ui, &g_rt.uist, UI_SCREEN_FLIGHT, (mt_tick_t)g_rt.tick);
    } else {
        rt_ui_set_loading(0, 100u, UI_LOAD_STAGE_READY);
    }
    rt_audio_refresh_gate();
    return MT_WEB_RT_OK;
}

int mt_web_rt_get_action(mt_web_action *out) {
    if (!out || out->struct_size != (uint32_t)sizeof(*out))
        return MT_WEB_RT_ERR_INVALID;
    if (!g_rt.action_pending || g_rt.action_op == 0)
        return 0;
    out->op = g_rt.action_op;
    out->level_index = g_rt.action_level;
    out->preset_index = g_rt.action_preset;
    out->start = g_rt.action_start;
    out->level_path[0] = '\0';
    out->preset_path[0] = '\0';
    if (g_rt.action_level >= 0 && g_rt.action_level < g_rt.level_count)
        rt_copy_str(out->level_path, sizeof(out->level_path),
                    g_rt.levels[g_rt.action_level].path);
    if (g_rt.action_preset >= 0 && g_rt.action_preset < g_rt.preset_count)
        rt_copy_str(out->preset_path, sizeof(out->preset_path),
                    g_rt.presets[g_rt.action_preset].path);
    return 1;
}

int mt_web_rt_select_level_path(const char *path) {
    int i;
    const char *p = path;
    if (!path || !path[0])
        return MT_WEB_RT_ERR_INVALID;
    while (*p == '/')
        p++;
    for (i = 0; i < g_rt.level_count; i++) {
        const char *lp = g_rt.levels[i].path;
        while (*lp == '/')
            lp++;
        if (strcmp(lp, p) == 0) {
            g_rt.uist.level_id = (uint32_t)i;
            g_rt.uist.level_cursor = (uint32_t)i;
            return MT_WEB_RT_OK;
        }
    }
    return MT_WEB_RT_ERR_INVALID;
}

/* T-250: тестовый рендер вида камерой из спецификации mt_test_frames
 * ("x,y,z,yaw,pitch,fov": метры/градусы, yaw 0 -> -Z, +yaw -> +X,
 * +pitch вверх, fov горизонтальный). Повторяет build_rr_camera стенда
 * mt_test_frames: medium-качество, 100 % внутренний RT, clean-аналог,
 * 3 post-прохода, без OSD/UI — для сравнения desktop↔web. */
int mt_web_rt_parity_render_cam(float x, float y, float z, float yaw_deg,
                                float pitch_deg, float fov_deg) {
    rr_camera cam;
    rr_frame_desc fd;
    mt_analog_params analog;
    mt_status st;
    float pos[3];
    float f[3];
    float up[3] = {0.0f, 1.0f, 0.0f};
    float s[3];
    float u[3];
    float slen2;
    float aspect;
    float fovx;
    float fy;
    float yaw;
    float pitch;
    float sy, cy, sp, cp;
    const float near_m = 0.05f;
    const float far_m = 400.0f;
    if (!g_rt.initialized || !g_rt.gl_ready || !g_rt.have_level || !g_rt.level)
        return MT_WEB_RT_ERR_STATE;
    if (!mt_is_finite(x) || !mt_is_finite(y) || !mt_is_finite(z) ||
        !mt_is_finite(yaw_deg) || !mt_is_finite(pitch_deg) ||
        !mt_is_finite(fov_deg) || !(fov_deg > 1.0f && fov_deg < 179.0f))
        return MT_WEB_RT_ERR_INVALID;
    /* T-250: clean-состояние mt_test_frames (MEDIUM/100 %, полный пост,
     * visibility off, lens vignette 1.0) независимо от живых настроек UI;
     * живые настройки восстанавливаются после рендера. */
    rr__core_post_controls_reset();
    rr__core_visibility_controls_reset();
    rr__core_post_lens_vignette_scale_set(1.0f);
    rr__core_crosshair_reset();
    {
        rr_status rst = rr__core_graphics_apply(RR_QUALITY_MEDIUM, 100);
        if (rst != RR_OK) {
            rt_set_error("parity graphics_apply: %s", rr_last_error());
            if (g_rt.gfx_have_applied)
                (void)rt_apply_gfx_plan(&g_rt.gfx_plan, 1);
            return MT_WEB_RT_ERR_GL;
        }
    }
    yaw = yaw_deg * (MT_WEB_PI / 180.0f);
    pitch = pitch_deg * (MT_WEB_PI / 180.0f);
    sy = mt_sincos(yaw, &cy);
    sp = mt_sincos(pitch, &cp);
    pos[0] = x;
    pos[1] = y;
    pos[2] = z;
    f[0] = sy * cp;
    f[1] = sp;
    f[2] = -cy * cp;
    {
        float len2 = f[0] * f[0] + f[1] * f[1] + f[2] * f[2];
        if (!(len2 > 1.0e-12f))
            return MT_WEB_RT_ERR_INVALID;
        {
            float inv = 1.0f / mt_sqrt(len2);
            f[0] *= inv;
            f[1] *= inv;
            f[2] *= inv;
        }
    }
    s[0] = f[1] * up[2] - f[2] * up[1];
    s[1] = f[2] * up[0] - f[0] * up[2];
    s[2] = f[0] * up[1] - f[1] * up[0];
    slen2 = s[0] * s[0] + s[1] * s[1] + s[2] * s[2];
    if (slen2 < 1.0e-12f) {
        up[0] = 0.0f;
        up[1] = 0.0f;
        up[2] = 1.0f;
        s[0] = f[1] * up[2] - f[2] * up[1];
        s[1] = f[2] * up[0] - f[0] * up[2];
        s[2] = f[0] * up[1] - f[1] * up[0];
        slen2 = s[0] * s[0] + s[1] * s[1] + s[2] * s[2];
    }
    if (!(slen2 > 1.0e-12f))
        return MT_WEB_RT_ERR_INVALID;
    {
        float inv = 1.0f / mt_sqrt(slen2);
        s[0] *= inv;
        s[1] *= inv;
        s[2] *= inv;
    }
    u[0] = s[1] * f[2] - s[2] * f[1];
    u[1] = s[2] * f[0] - s[0] * f[2];
    u[2] = s[0] * f[1] - s[1] * f[0];
    memset(&cam, 0, sizeof(cam));
    cam.view[0] = s[0];
    cam.view[4] = s[1];
    cam.view[8] = s[2];
    cam.view[12] = -(s[0] * pos[0] + s[1] * pos[1] + s[2] * pos[2]);
    cam.view[1] = u[0];
    cam.view[5] = u[1];
    cam.view[9] = u[2];
    cam.view[13] = -(u[0] * pos[0] + u[1] * pos[1] + u[2] * pos[2]);
    cam.view[2] = -f[0];
    cam.view[6] = -f[1];
    cam.view[10] = -f[2];
    cam.view[14] = f[0] * pos[0] + f[1] * pos[1] + f[2] * pos[2];
    cam.view[15] = 1.0f;
    aspect = (g_rt.height > 0) ? (float)g_rt.width / (float)g_rt.height : 1.0f;
    fovx = fov_deg * (MT_WEB_PI / 180.0f);
    fy = 1.0f / mt_tan(fovx * 0.5f);
    cam.proj[0] = fy / aspect;
    cam.proj[5] = fy;
    cam.proj[10] = -(far_m + near_m) / (far_m - near_m);
    cam.proj[11] = -1.0f;
    cam.proj[14] = -2.0f * far_m * near_m / (far_m - near_m);
    cam.fov_deg = fov_deg;
    cam.cam_tilt_deg = 0.0f;
    cam.lens_k1 = 0.0f;
    cam.lens_k2 = 0.0f;
    cam.pos.x = pos[0];
    cam.pos.y = pos[1];
    cam.pos.z = pos[2];
    cam.forward.x = f[0];
    cam.forward.y = f[1];
    cam.forward.z = f[2];
    cam.near_m = near_m;
    cam.far_m = far_m;
    cam.aspect = aspect;
    memset(&analog, 0, sizeof(analog));
    mt_analog_clean(&analog);
    memset(&fd, 0, sizeof(fd));
    fd.struct_size = (uint32_t)sizeof(fd);
    fd.states = NULL;
    fd.states_prev = NULL;
    fd.state_count = 0;
    fd.alpha = 0.0f;
    fd.osd = NULL;
    fd.cam = cam;
    fd.level_id = g_rt.level_id;
    fd.time_of_day = 12.0f;
    fd.time_s = 1.0f;
    fd.analog = &analog;
    fd.motion_x = 0.0f;
    fd.motion_y = 0.0f;
    fd.roll_shear = 0.0f;
    fd.roll_shift_y = 0.0f;
    fd.flags = RR_FLAG_CAPTURE;
    st = rr_render_frame(&fd);
    /* Восстановить живые настройки графики (паритет с UI/полётом). */
    if (g_rt.gfx_have_applied)
        (void)rt_apply_gfx_plan(&g_rt.gfx_plan, 1);
    if (st != MT_OK) {
        rt_set_error("parity rr_render_frame: %s", rr_last_error());
        return MT_WEB_RT_ERR_RENDER;
    }
    return MT_WEB_RT_OK;
}

int mt_web_rt_ui_key(int key, int pressed, int repeat) {
    ui_key_event ev;
    if (!g_rt.ui || !g_rt.ui_ready)
        return MT_WEB_RT_ERR_STATE;
    if (key <= (int)UI_KEY_NONE || key >= (int)UI_KEY_COUNT)
        return MT_WEB_RT_ERR_INVALID;
    memset(&ev, 0, sizeof(ev));
    ev.struct_size = (uint32_t)sizeof(ev);
    ev.key = (ui_key)key;
    ev.pressed = pressed ? 1u : 0u;
    ev.repeat = repeat ? 1u : 0u;
    ev.source = (uint8_t)UI_SRC_SYSTEM;
    ev.tick = (mt_tick_t)g_rt.tick;
    (void)ui_input_key(g_rt.ui, &g_rt.uist, &ev);
    rt_poll_ui_events();
    rt_process_ui_requests();
    rt_poll_ui_events();
    /* T-250: live-применение изменений графики из UI (в т.ч. до следующего кадра). */
    rt_sync_gfx_from_ui();
    rt_audio_refresh_gate();
    return MT_WEB_RT_OK;
}

int mt_web_rt_ui_pointer(int x, int y, int buttons, int wheel, int connected) {
    mt_web_ptr_event *e;
    int next;
    if (!g_rt.ui || !g_rt.ui_ready)
        return MT_WEB_RT_ERR_STATE;
    next = (g_rt.ptr_ev_tail + 1) % MT_WEB_PTR_EVENTS;
    if (next != g_rt.ptr_ev_head) {
        e = &g_rt.ptr_events[g_rt.ptr_ev_tail];
        e->x = x;
        e->y = y;
        e->buttons = buttons & 7;
        e->wheel = wheel;
        e->connected = connected ? 1 : 0;
        g_rt.ptr_ev_tail = next;
    }
    g_rt.pointer.x_px = x;
    g_rt.pointer.y_px = y;
    g_rt.pointer.buttons = (uint8_t)(buttons & 7);
    g_rt.pointer.connected = (uint8_t)(connected ? 1u : 0u);
    return MT_WEB_RT_OK;
}

int mt_web_rt_set_focus(int focused) {
    g_rt.window_focus = focused ? 1 : 0;
    if (g_rt.window_focus && g_rt.ui && g_rt.ui_ready)
        ui_input_reset(g_rt.ui);
    rt_audio_refresh_gate();
    return MT_WEB_RT_OK;
}

int mt_web_rt_ui_info(struct mt_web_ui_info *out) {
    if (!out || out->struct_size != (uint32_t)sizeof(*out))
        return MT_WEB_RT_ERR_INVALID;
    memset(out, 0, sizeof(*out));
    out->struct_size = (uint32_t)sizeof(*out);
    /* T-250: выбранный курсор/уровень каталога доступны и без UI-контекста
     * (юнит-тест синхронизации direct ?level=). */
    out->level_id = g_rt.uist.level_id;
    out->drone_preset_id = g_rt.uist.drone_preset_id;
    out->level_cursor = g_rt.uist.level_cursor;
    out->preset_cursor = g_rt.uist.preset_cursor;
    if (g_rt.ui && g_rt.ui_ready) {
        out->screen = (int32_t)g_rt.uist.screen;
        out->modal = (int32_t)g_rt.uist.modal;
        out->focus = (int32_t)g_rt.uist.focus;
        out->focus_count = (int32_t)g_rt.uist.focus_count;
        out->tab = (int32_t)g_rt.uist.tab;
        out->tab_count = (int32_t)g_rt.uist.tab_count;
        out->dirty = (int32_t)g_rt.uist.dirty;
        out->flags = (int32_t)g_rt.uist.flags;
        out->armed = g_rt.fc ? fc_control_is_armed(g_rt.fc) : 0;
        {
            ui_control_info ci;
            memset(&ci, 0, sizeof(ci));
            ui_control_info_get(g_rt.ui, &ci);
            out->control_screen = ui_control_screen_get(g_rt.ui);
            out->control_dirty = ci.dirty ? 1 : 0;
            out->control_has_profile = ci.has_profile ? 1 : 0;
            out->control_field0 = ci.field[0];
        }
        rt_copy_str(out->screen_id, sizeof(out->screen_id), ui_screen_id(g_rt.uist.screen));
    }
    out->loading = g_rt.loading_active;
    out->window_focus = g_rt.window_focus;
    out->pointer_connected = g_rt.pointer.connected ? 1 : 0;
    out->flight_active = g_rt.flight ? 1 : 0;
    out->quit_requested = g_rt.quit_requested ? 1 : 0;
    out->level_count = g_rt.level_count;
    out->preset_count = g_rt.preset_count;
    out->window_visible = 1;
    rt_copy_str(out->error, sizeof(out->error),
                g_rt.action_error[0] ? g_rt.action_error : g_rt.error);
    return MT_WEB_RT_OK;
}

int mt_web_rt_hid_info(struct mt_web_hid_info *out) {
    hid_status hs;
    mt_input_tick_sample last;
    if (!out || out->struct_size != (uint32_t)sizeof(*out))
        return MT_WEB_RT_ERR_INVALID;
    memset(out, 0, sizeof(*out));
    out->struct_size = (uint32_t)sizeof(*out);
    if (!g_rt.hid_ready)
        return MT_WEB_RT_OK;
    memset(&hs, 0, sizeof(hs));
    hs.struct_size = (uint32_t)sizeof(hs);
    hid_get_status(&hs);
    out->backend = (int32_t)hs.backend;
    out->connected = (int32_t)hs.connected;
    out->device_open = g_rt.hid_open;
    out->has_sample = (hs.flags & HID_STATUS_HAS_SAMPLE) ? 1 : 0;
    out->input_source = g_rt.input_source;
    out->keyboard_fallback = (hs.backend == (uint8_t)HID_BACKEND_KEYBOARD) ? 1 : 0;
    out->samples_produced = hs.samples_produced;
    out->samples_consumed = hs.samples_consumed;
    out->timeouts = hs.timeouts;
    memset(&last, 0, sizeof(last));
    if (hid_get_last_sample(&last) == 0) {
        out->ch[0] = last.ch[0];
        out->ch[1] = last.ch[1];
        out->ch[2] = last.ch[2];
        out->ch[3] = last.ch[3];
    }
    out->rc_us[0] = g_rt.fc_rc_us[0];
    out->rc_us[1] = g_rt.fc_rc_us[1];
    out->rc_us[2] = g_rt.fc_rc_us[2];
    out->rc_us[3] = g_rt.fc_rc_us[3];
    memcpy(out->fc_rc_us, g_rt.fc_rc_us, sizeof(out->fc_rc_us));
    {
        hid_device_info di;
        if (hid__device_active_info(&di)) {
            out->vid = di.vendor_id;
            out->pid = di.product_id;
            rt_copy_str(out->product, sizeof(out->product), di.product);
            rt_copy_str(out->path, sizeof(out->path), di.path);
        }
    }
    return MT_WEB_RT_OK;
}

static void rt_collect_hid_sample(mt_input_sample *out) {
    mt_input_tick_sample ts;
    memset(out, 0, sizeof(*out));
    if (!g_rt.hid_ready)
        return;
    memset(&ts, 0, sizeof(ts));
    if (hid_get_last_sample(&ts) == 0 && (ts.flags & HID_TICK_VALID) != 0u) {
        memcpy(out->ch, ts.ch, sizeof(out->ch));
        out->seq = ts.seq;
        out->switches = ts.switches;
        out->connected = ((ts.flags & (HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED)) == 0u) ? 1u : 0u;
    }
}

static void rt_drain_ptr_events(void) {
    while (g_rt.ptr_ev_head != g_rt.ptr_ev_tail) {
        mt_web_ptr_event *e = &g_rt.ptr_events[g_rt.ptr_ev_head];
        ui_pointer p;
        memset(&p, 0, sizeof(p));
        p.tick = (mt_tick_t)g_rt.tick;
        /* T-250: raw canvas px; ui_pointer_process maps to virtual 1280x720. */
        p.x_px = e->x;
        p.y_px = e->y;
        p.buttons = (uint8_t)(e->buttons & 7);
        p.wheel = (int8_t)(e->wheel > 0 ? 1 : (e->wheel < 0 ? -1 : 0));
        p.connected = (uint8_t)(e->connected ? 1u : 0u);
        ui_pointer_input(g_rt.ui, &g_rt.uist, &p, (mt_tick_t)g_rt.tick);
        g_rt.ptr_ev_head = (g_rt.ptr_ev_head + 1) % MT_WEB_PTR_EVENTS;
    }
}

/* T-250: немедленная обработка очереди указателя из JS-обработчика жеста
 * (pointerdown/pointerup): UI меняет window_mode, а Fullscreen API вызывается
 * синхронно в пределах user activation. */
int mt_web_rt_ui_flush_pointer(void) {
    if (!g_rt.ui || !g_rt.ui_ready)
        return MT_WEB_RT_ERR_STATE;
    rt_drain_ptr_events();
    rt_poll_ui_events();
    rt_process_ui_requests();
    rt_poll_ui_events();
    rt_sync_gfx_from_ui();
    rt_audio_refresh_gate();
    return MT_WEB_RT_OK;
}

static int rt_build_ui(int width, int height, int *ui_present) {
    ui_frame_in fin;
    ui_input_frame in;
    ui_result r;
    ui_pointer pin;
    mt_input_sample hs;
    *ui_present = 0;
    if (!g_rt.ui || !g_rt.ui_ready)
        return 1;
    if (g_rt.hid_ready) {
        hid_device_info di;
        if (hid__device_active_info(&di) && di.product[0])
            ui_hid_device_name_set(g_rt.ui, di.product);
    }
    /* T-250: очередь событий указателя проигрывается до ui_update (клик не теряется). */
    rt_drain_ptr_events();
    memset(&pin, 0, sizeof(pin));
    pin.tick = (mt_tick_t)g_rt.tick;
    if (g_rt.pointer.connected) {
        pin.x_px = g_rt.pointer.x_px;
        pin.y_px = g_rt.pointer.y_px;
        pin.buttons = g_rt.pointer.buttons;
        pin.wheel = 0;
        pin.connected = 1u;
    }
    rt_collect_hid_sample(&hs);
    memset(&in, 0, sizeof(in));
    in.struct_size = (uint32_t)sizeof(in);
    in.tick = (mt_tick_t)g_rt.tick;
    in.hid = &hs;
    in.pointer = pin;
    in.pad_connected = (hs.connected &&
                        (g_rt.input_source == (int)HID_BACKEND_WEBHID ||
                         g_rt.input_source == (int)HID_BACKEND_GAMEPAD)) ? 1u : 0u;
    in.window_focus = g_rt.window_focus ? 1u : 0u;
    (void)ui_update(g_rt.ui, &g_rt.uist, &in);
    rt_poll_ui_events();
    rt_process_ui_requests();
    rt_poll_ui_events();
    ui_settings_get(g_rt.ui, &g_rt.cur_ui);
    if (g_rt.ui_ready) {
        uint8_t link = in.pad_connected ? (uint8_t)UI_HID_LINK_CONNECTED : (uint8_t)UI_HID_LINK_NONE;
        ui_hid_link_set(g_rt.ui, link, "");
    }
    memset(&fin, 0, sizeof(fin));
    fin.struct_size = (uint32_t)sizeof(fin);
    fin.tick = (mt_tick_t)g_rt.tick;
    fin.drone = &g_rt.st;
    fin.osd = g_rt.fc ? fc_osd_get(g_rt.fc) : NULL;
    fin.cells_series = g_rt.desc.powertrain.battery.cells_series;
    fin.units_aviation = g_rt.cur_ui.units;
    fin.flags = 0u;
    {
        ui_gfx_settings live_gfx;
        ui_gfx_get(g_rt.ui, &live_gfx);
        if (live_gfx.osd && !(g_rt.uist.flags & UI_STATE_FLAG_OSD_HIDDEN))
            fin.flags |= (uint8_t)UI_FRAME_OSD_VISIBLE;
    }
    if (g_rt.uist.flags & UI_STATE_FLAG_SHOW_HINTS)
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
        ui_build_stats stt;
        memset(&stt, 0, sizeof(stt));
        stt.struct_size = (uint32_t)sizeof(stt);
        ui_build_stats_get(g_rt.ui, &stt);
        g_rt.ui_cmds = (int)stt.cmds;
        if (stt.cmds > 0u) {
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
    int in_menu;
    int screen;
    int modal;
    rr_frame_desc fd;
    mt_cam_vib_in vin;
    mt_cam_view camv;
    const fc_osd_frame *ofr;
    int osd_visible;
    ui_gfx_settings gfx;
    ui_gfx_settings live_gfx;
    if (!g_rt.initialized || !g_rt.started)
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
    if (g_rt.ui && g_rt.ui_ready)
        ui_settings_get(g_rt.ui, &g_rt.cur_ui);
    rt_audio_refresh_gate();
    if (g_rt.ui && g_rt.ui_ready)
        ui_gfx_get(g_rt.ui, &live_gfx);
    else
        ui_gfx_defaults(&live_gfx);
    if (g_rt.storage_bound) {
        g_rt.storage.gfx = live_gfx;
    }
    if (g_rt.hid_ready)
        rt_refresh_hid(0);
    screen = g_rt.ui_ready ? (int)g_rt.uist.screen : (int)UI_SCREEN_FLIGHT;
    modal = g_rt.ui_ready ? (int)g_rt.uist.modal : 0;
    in_menu = !g_rt.flight || !g_rt.world || !g_rt.fc || screen != (int)UI_SCREEN_FLIGHT ||
              modal != (int)UI_MODAL_NONE || g_rt.loading_active;
    if (g_rt.ui_ready && (screen == (int)UI_SCREEN_CALIBRATION ||
                          screen == (int)UI_SCREEN_BINDINGS)) {
#if defined(__EMSCRIPTEN__)
        if (g_rt.hid_ready)
            (void)hid__web_poll();
#endif
        for (i = 0; i < steps; i++) {
            g_rt.tick++;
            if (g_rt.hid_ready)
                hid__keyboard_poll_raw((mt_tick_t)g_rt.tick);
        }
    } else if (in_menu || !g_rt.flight) {
#if defined(__EMSCRIPTEN__)
        if (g_rt.hid_ready) {
            mt_input_tick_sample ts;
            (void)hid__web_poll();
            memset(&ts, 0, sizeof(ts));
            (void)hid_tick_begin((mt_tick_t)g_rt.tick, &ts);
        }
#endif
        for (i = 0; i < steps; i++)
            g_rt.tick++;
    } else {
        for (i = 0; i < steps; i++) {
            rt_sim_tick();
        }
    }
    if (!in_menu && g_rt.flight) {
        rt_osd_sync(&osd_cells);
        g_rt.osd_cells = osd_cells;
    }
    if (!rt_build_ui(g_rt.width, g_rt.height, &ui_present))
        return MT_WEB_RT_ERR_RENDER;
    /* T-250: после ui_update применить изменения графики (клики/события) и
     * использовать применённый снимок для рендера кадра. */
    rt_sync_gfx_from_ui();
    if (g_rt.gfx_have_applied)
        gfx = g_rt.applied_gfx;
    else if (g_rt.ui && g_rt.ui_ready)
        ui_gfx_get(g_rt.ui, &gfx);
    else
        ui_gfx_defaults(&gfx);
    screen = g_rt.ui_ready ? (int)g_rt.uist.screen : (int)UI_SCREEN_FLIGHT;
    modal = g_rt.ui_ready ? (int)g_rt.uist.modal : 0;
    in_menu = !g_rt.flight || !g_rt.world || !g_rt.fc || screen != (int)UI_SCREEN_FLIGHT ||
              modal != (int)UI_MODAL_NONE || g_rt.loading_active;
    rt_audio_refresh_gate();
    if (in_menu) {
        memset(&fd, 0, sizeof(fd));
        fd.struct_size = (uint32_t)sizeof(fd);
        if (g_rt.gfx_have_applied ? g_rt.gfx_plan.vsync : gfx.vsync)
            fd.flags |= RR_FLAG_VSYNC;
        if (ui_present)
            fd.flags |= RR_FLAG_UI;
        if (rr_render_ui_only(&fd) != (mt_status)RR_OK) {
            rt_set_error("rr_render_ui_only: %s", rr_last_error());
            return MT_WEB_RT_ERR_RENDER;
        }
        mt_gl_swap(g_rt.gl);
        g_rt.frame_no++;
        return MT_WEB_RT_OK;
    }
    memset(&vin, 0, sizeof(vin));
    for (i = 0; i < 4; i++) {
        vin.rpm[i] = g_rt.st.rpm[i];
        vin.motor_cmd[i] = g_rt.st.motor_cmd_applied[i];
    }
    vin.blades = 3;
    vin.contact_flags = g_rt.st.contact_flags;
    vin.armed = (g_rt.fcout.status_flags & FC_STATUS_ARMED) ? 1u : 0u;
    if (g_rt.gfx_have_applied) {
        g_rt.rig.tilt_deg = (float)g_rt.gfx_plan.camera_tilt_deg;
    } else if (gfx.camera_tilt_deg <= 60u) {
        g_rt.rig.tilt_deg = (float)gfx.camera_tilt_deg;
    }
    mt_cam_vib_step(&g_rt.vib, &vin, dt_s);
    mt_cam_build_view(&camv, &g_rt.lens, &g_rt.rig, &g_rt.st.pose,
                      &g_rt.st.pose.ang_vel, &g_rt.vib, 60.0f, g_rt.width, g_rt.height);
    if (g_rt.gfx_have_applied) {
        camv.hfov_deg = (float)g_rt.gfx_plan.camera_fov_deg;
    } else if (gfx.camera_fov_deg >= UI_GFX_CAM_FOV_MIN &&
               gfx.camera_fov_deg <= UI_GFX_CAM_FOV_MAX) {
        camv.hfov_deg = (float)gfx.camera_fov_deg;
    }
    memset(&g_rt.vl_frame, 0, sizeof(g_rt.vl_frame));
    (void)mt_vl_update(&g_rt.vl_state, &g_rt.vl_cfg, &g_rt.home, &g_rt.st, g_rt.level,
                       g_rt.sim_time_s, dt_s, &g_rt.vl_frame);
    /* T-250: силы пост-эффектов из gfx.fx_pct (motion blur / rolling shutter /
     * шум / виньетка и т.д.) применяются к аналогу и motion-векторам так же,
     * как desktop mt_app (T-240). */
    {
        const uint16_t *fx_pct = g_rt.gfx_have_applied ? g_rt.applied_gfx.fx_pct : gfx.fx_pct;
        mt_vl_post_strength ps;
        mt_vl_post_strength_from_gfx(&ps, fx_pct);
        mt_vl_apply_post_strength(&g_rt.vl_frame.analog, &ps, &camv.motion_x, &camv.motion_y,
                                  &camv.roll_shear, &camv.roll_shift_y);
    }
    ofr = g_rt.fc ? fc_osd_get(g_rt.fc) : NULL;
    osd_visible = (ofr && g_rt.font_loaded && gfx.osd &&
                   !(g_rt.uist.flags & UI_STATE_FLAG_OSD_HIDDEN))
                      ? 1
                      : 0;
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
    if (fd.osd && gfx.osd_readable)
        fd.flags |= RR_FLAG_OSD_READABLE;
    if (g_rt.gfx_have_applied ? g_rt.gfx_plan.vsync : gfx.vsync)
        fd.flags |= RR_FLAG_VSYNC;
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
    if (hid_request_device() != 0)
        return MT_WEB_RT_ERR_CONFIG;
    return MT_WEB_RT_OK;
}

int mt_web_rt_settings_load(void) {
    char err[160];
    int n;
    if (!g_rt.storage_bound)
        return MT_WEB_RT_ERR_STATE;
    n = app_web_storage_load(&g_rt.storage, &g_web_io, err, sizeof(err));
    if (n < 0)
        return MT_WEB_RT_ERR_STORAGE;
    /* T-218: карта профилей управления + активный id (отсутствие/повреждение -> дефолт). */
    (void)app_web_storage_load_drone_control(&g_rt.storage, &g_web_io, err, sizeof(err));
    if (g_rt.storage.drone_warn[0])
        snprintf(g_rt.drone_control_warn, sizeof(g_rt.drone_control_warn), "%s",
                 g_rt.storage.drone_warn);
    if (g_rt.fc)
        rt_apply_stored_drone_control();
    if (g_rt.ui_ready) {
        if (g_rt.storage.have_ui)
            (void)ui_settings_apply(g_rt.ui, &g_rt.uist, &g_rt.storage.ui);
        if (g_rt.storage.have_gfx)
            ui_gfx_set(g_rt.ui, &g_rt.storage.gfx);
        ui_a11y_set(g_rt.ui, g_rt.storage.a11y_flicker_reduce, g_rt.storage.a11y_flashes);
        ui_flight_log_set(g_rt.ui, g_rt.storage.flight_log);
        ui_vtx_set(g_rt.ui, &g_rt.storage.vtx);
        ui_audio_set(g_rt.ui, &g_rt.storage.audio); /* T-255 */
        ui_settings_get(g_rt.ui, &g_rt.cur_ui);
        rt_audio_sync_from_settings(0); /* T-259: fuckpv.audio.v1 -> as_config */
        /* T-250: повторный вызов загрузки настроек из JS — применить gfx сразу. */
        rt_sync_gfx_from_ui();
    }
    if (g_rt.storage.have_hid && g_rt.hid_ready) {
        hid_profile hp = g_rt.storage.hid;
        if (hp.layout.axis_count == 0u)
            hid__default_layout(&hp.layout);
        /* T-250: универсальный аддитивный auto-mapping AUX/ARM для любого
         * пульта/сохранённого профиля (явные свитчи сохраняются). */
        hid__fill_auto_switches(&hp, &hp.layout, &hp);
        rt_web_profile_sanitize(&hp);
        (void)hid_set_profile(&hp);
    }
    return n;
}

int mt_web_rt_settings_save(void) {
    char err[160];
    if (!g_rt.storage_bound)
        return MT_WEB_RT_ERR_STATE;
    rt_sync_storage_from_runtime();
    if (app_web_storage_save(&g_rt.storage, &g_web_io, err, sizeof(err)) != 0) {
        rt_set_error("storage save: %s", err);
        return MT_WEB_RT_ERR_STORAGE;
    }
    if (app_web_storage_save_drone_control(&g_rt.storage, &g_web_io, err, sizeof(err)) != 0) {
        rt_set_error("storage save: %s", err);
        return MT_WEB_RT_ERR_STORAGE;
    }
    return MT_WEB_RT_OK;
}

/* T-250: диагностика применённого графического состояния для JS/e2e. */
int mt_web_rt_gfx_info(struct mt_web_gfx_info *out) {
    ui_gfx_settings defaults_g;
    app_web_gfx_plan plan;
    const ui_gfx_settings *src;
    if (!out || out->struct_size != (uint32_t)sizeof(*out))
        return MT_WEB_RT_ERR_INVALID;
    if (!g_rt.initialized)
        return MT_WEB_RT_ERR_STATE;
    memset(out, 0, sizeof(*out));
    out->struct_size = (uint32_t)sizeof(*out);
    if (!g_rt.gfx_have_applied) {
        ui_gfx_defaults(&defaults_g);
        app_web_gfx_build_plan(&defaults_g, &plan);
        src = &defaults_g;
    } else {
        src = &g_rt.applied_gfx;
        plan = g_rt.gfx_plan;
    }
    out->preset = (int32_t)src->preset;
    out->base_preset = (int32_t)src->base_preset;
    out->internal_scale_pct = (int32_t)plan.internal_scale_pct;
    out->quality = 2; /* legacy quality всегда HIGH */
    out->post_enabled = plan.post_enabled;
    out->post_passes = plan.post_passes;
    out->post_effects = plan.post_effects;
    out->vis_mode = (int32_t)plan.vis_mode;
    out->camera_profile = (int32_t)plan.camera_profile;
    out->camera_fov_deg = (int32_t)plan.camera_fov_deg;
    out->camera_tilt_deg = (int32_t)plan.camera_tilt_deg;
    out->osd = plan.osd ? 1 : 0;
    out->osd_readable = plan.osd_readable ? 1 : 0;
    out->osd_alpha_pct = (int32_t)plan.osd_alpha_pct;
    out->hud = plan.hud ? 1 : 0;
    out->hud_scale_pct = (int32_t)plan.hud_scale_pct;
    out->crosshair_mode = (int32_t)plan.crosshair_mode;
    out->resolution_idx = (int32_t)plan.resolution_idx;
    out->window_mode = (int32_t)plan.window_mode;
    out->vsync = (int32_t)plan.vsync;
    out->runtime_w = g_rt.width;
    out->runtime_h = g_rt.height;
    out->fullscreen_actual = g_rt.fullscreen_actual;
    out->render_loop = g_rt.render_loop;
    out->apply_rev = g_rt.gfx_apply_rev;
    out->apply_error = g_rt.gfx_apply_error;
    {
        int i;
        for (i = 0; i < (int)UI_GFX_FX_PCT_COUNT; i++)
            out->fx_pct[i] = (int32_t)src->fx_pct[i];
    }
    out->vis_contrast = plan.vis_contrast;
    out->vis_presharp = plan.vis_presharp;
    out->lens_vignette_scale = plan.lens_vignette_scale;
    rt_copy_str(out->last_error, sizeof(out->last_error),
                g_rt.gfx_last_error[0] ? g_rt.gfx_last_error : g_rt.error);
    return MT_WEB_RT_OK;
}

/* T-250: синхронизация фактического состояния Fullscreen API с настройками UI.
 * Выход из полноэкранного режима (Esc/exitFullscreen) при window_mode=2
 * возвращает window_mode=0 в UI и сохраняет настройки (desktop-паритет). */
int mt_web_rt_display_sync(int fullscreen_actual) {
    if (!g_rt.initialized)
        return MT_WEB_RT_ERR_STATE;
    g_rt.fullscreen_actual = fullscreen_actual ? 1 : 0;
    if (!g_rt.fullscreen_actual && g_rt.ui && g_rt.ui_ready) {
        ui_gfx_settings g;
        ui_gfx_get(g_rt.ui, &g);
        if (g.window_mode == 2u) {
            g.window_mode = 0u;
            ui_gfx_set(g_rt.ui, &g);
            if (g_rt.storage_bound)
                g_rt.storage.gfx = g;
            (void)mt_web_rt_settings_save();
            rt_sync_gfx_from_ui();
        }
    }
    return MT_WEB_RT_OK;
}

/* T-250: JS сообщает фактический цикл кадров (0=rAF/vsync, 1=timeout/vsync off,
 * 2=hidden/paused) для статуса/диагностики. */
int mt_web_rt_set_loop_mode(int mode) {
    if (mode < 0 || mode > 2)
        return MT_WEB_RT_ERR_INVALID;
    g_rt.render_loop = mode;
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
