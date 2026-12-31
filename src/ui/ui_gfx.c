/* ui_gfx.c — графические настройки, пресеты и Custom (T-098, T-114). */
#include "ui_internal.h"

#include <string.h>

/* ------------------------------------------------------------ пресеты */

typedef struct {
    uint8_t internal_scale_pct;
    uint8_t post_enabled;
    uint8_t post_passes;
    uint8_t post_effects; /* CRT/dither bool-биты; остальные синхронизируются */
    uint16_t fx_pct[UI_GFX_FX_PCT_COUNT];
    uint8_t vis_mode;
    float vis_contrast;
    float vis_presharp;
} ui_gfx_preset_values_t;

#define FX_DEFAULT_LINK 100u
/* T-242: виньетка разделена на две настройки (аналоговая VTX + линзовая
 * оптика). В пресетах, где виньетка раньше была >0, обе виньетки получают
 * одно и то же значение (прежний вид); где 0 — обе 0. */
#define PRESET_PCT(agc, vig, sat, ca)                                                              \
    { (agc), (vig), (sat), (ca), FX_DEFAULT_LINK, FX_DEFAULT_LINK, FX_DEFAULT_LINK,                \
      FX_DEFAULT_LINK, FX_DEFAULT_LINK, FX_DEFAULT_LINK, FX_DEFAULT_LINK, FX_DEFAULT_LINK,         \
      FX_DEFAULT_LINK, FX_DEFAULT_LINK, (vig) }
/* T-242: Performance без VTX. VTX-эффекты (agc/vignette/saturation и
 * link-эффекты шума/снега/цветного размытия/звона/призрака/синхро/грязи/
 * интерлейса) обнулены, чтобы производные биты проходов остались без VTX
 * (optics: motion blur; rolling shutter вне групп; грейд с 0 эффектов ->
 * проход выключен). */
#define PERF_PCT                                                                                   \
    { 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, FX_DEFAULT_LINK, FX_DEFAULT_LINK, 0u }

/* Общие для всех пресетов пользовательские значения OSD/HUD/камеры. */
static const uint8_t k_common_osd = 1u;
static const uint8_t k_common_hud = 1u;
static const uint8_t k_common_osd_readable = 1u;
static const uint8_t k_common_hud_scale = UI_GFX_HUD_SCALE_DEFAULT;
static const uint8_t k_common_osd_alpha = UI_GFX_OSD_ALPHA_DEFAULT;
static const uint8_t k_common_camera = 0u;

/* Маппинг из RESEARCH-09 §12.3, адаптированный к фактическим controls main:
 * внутренний масштаб (T-117), rr__post_controls (T-115), visibility (T-116),
 * fused/compat-варианты (T-118/T-120). Performance — без тяжёлых FPV-эффектов
 * (только visibility contrast+presharp), Competitive — лёгкие FPV-эффекты
 * (виньетка+AGC), Ultra/True — только вручную, True = SSAA 1.25x. */
static const ui_gfx_preset_values_t k_presets[7] = {
    /* Performance */
    {25u, 1u, (uint8_t)UI_GFX_POST_PASS_OPTICS, 0u, PERF_PCT, UI_GFX_VIS_CONTRAST_PRESHARP, 1.5f,
     1.0f},
    /* Competitive */
    {30u, 1u, (uint8_t)UI_GFX_POST_PASS_ALL, 0u, PRESET_PCT(100u, 100u, 0u, 0u),
     UI_GFX_VIS_CONTRAST_PRESHARP, 1.5f, 1.0f},
    /* Balanced */
    {35u, 1u, (uint8_t)UI_GFX_POST_PASS_ALL, (uint8_t)UI_GFX_POST_FX_DITHER,
     PRESET_PCT(100u, 100u, 100u, 0u), UI_GFX_VIS_CONTRAST_PRESHARP, 1.5f, 1.0f},
    /* Quality */
    {40u, 1u, (uint8_t)UI_GFX_POST_PASS_ALL, (uint8_t)UI_GFX_POST_FX_DITHER,
     PRESET_PCT(100u, 100u, 100u, 0u), UI_GFX_VIS_CONTRAST_PRESHARP, 1.5f, 1.0f},
    /* High: полный FPV-пост без scanlines/CRT */
    {50u, 1u, (uint8_t)UI_GFX_POST_PASS_ALL, (uint8_t)UI_GFX_POST_FX_DITHER,
     PRESET_PCT(100u, 100u, 100u, 100u), UI_GFX_VIS_CONTRAST_PRESHARP, 1.5f, 1.0f},
    /* Ultra: 100 % nominal + полный пост + CRT/scanlines */
    {100u, 1u, (uint8_t)UI_GFX_POST_PASS_ALL,
     (uint8_t)(UI_GFX_POST_FX_CRT | UI_GFX_POST_FX_DITHER), PRESET_PCT(100u, 100u, 100u, 100u),
     UI_GFX_VIS_OFF, 1.5f, 1.0f},
    /* True: SSAA 1.25x (internal_scale_pct=125) + полный пост */
    {125u, 1u, (uint8_t)UI_GFX_POST_PASS_ALL,
     (uint8_t)(UI_GFX_POST_FX_CRT | UI_GFX_POST_FX_DITHER), PRESET_PCT(100u, 100u, 100u, 100u),
     UI_GFX_VIS_OFF, 1.5f, 1.0f}};

/* T-242: таблицы постобработки вынесены выше, чтобы производная
 * синхронизация проходов (post_sync_all) использовалась и в пресетах, и в
 * clamp. Индексы элементов (0..16) — порядок экрана «Постобработка». */
static const uint8_t k_post_pass_bits[3] = {UI_GFX_POST_PASS_OPTICS, UI_GFX_POST_PASS_VTX,
                                            UI_GFX_POST_PASS_GRADE};
static const uint8_t k_post_bool_bits[UI_GFX_POST_TOTAL] = {
    UI_GFX_POST_FX_PROFILE, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u,                     0u, 0u, 0u, 0u, 0u, 0u, UI_GFX_POST_FX_CRT,
    UI_GFX_POST_FX_DITHER};
/* Индекс в fx_pct для числовых элементов; 0xFF — не числовой. */
static const uint8_t k_post_item_pct[UI_GFX_POST_TOTAL] = {
    0xFFu,                                /* 0 profile distortion (bool) */
    (uint8_t)UI_GFX_FX_LENS_VIGNETTE_IDX, /* 1 lens vignette */
    (uint8_t)UI_GFX_FX_CA_IDX,            /* 2 ca */
    (uint8_t)UI_GFX_FX_MOTION_BLUR_IDX,   /* 3 motion blur */
    (uint8_t)UI_GFX_FX_ROLLING_SHUT_IDX,  /* 4 rolling shutter */
    (uint8_t)UI_GFX_FX_AGC_IDX,           /* 5 agc */
    (uint8_t)UI_GFX_FX_VIGNETTE_IDX,      /* 6 analog vignette (VTX) */
    (uint8_t)UI_GFX_FX_SATURATION_IDX,    /* 7 saturation */
    (uint8_t)UI_GFX_FX_NOISE_IDX,         /* 8 noise */
    (uint8_t)UI_GFX_FX_SNOW_IDX,          /* 9 snow */
    (uint8_t)UI_GFX_FX_CHROMA_IDX,        /* 10 chroma */
    (uint8_t)UI_GFX_FX_RINGING_IDX,       /* 11 ringing */
    (uint8_t)UI_GFX_FX_GHOST_IDX,         /* 12 ghost */
    (uint8_t)UI_GFX_FX_SYNC_IDX,          /* 13 sync */
    (uint8_t)UI_GFX_FX_DIRT_IDX,          /* 14 dirt */
    (uint8_t)UI_GFX_FX_INTERLACE_IDX,     /* 15 interlace */
    0xFFu,                                /* 16 crt */
    0xFFu                                 /* 17 dither */
};
/* T-243: принадлежность элементов (0..17) группам проходов. Rolling shutter
 * (4) вне групп; профиль-дисторсия (0) и lens vignette (1) — оптика; analog
 * vignette (6) — VTX. */
static const uint8_t k_post_item_groups[UI_GFX_POST_TOTAL] = {
    UI_GFX_POST_PASS_OPTICS, /* 0 profile distortion */
    UI_GFX_POST_PASS_OPTICS, /* 1 lens vignette */
    UI_GFX_POST_PASS_OPTICS, /* 2 ca */
    UI_GFX_POST_PASS_OPTICS, /* 3 motion blur */
    0u,                      /* 4 rolling shutter: вне групп */
    UI_GFX_POST_PASS_VTX,    /* 5 agc */
    UI_GFX_POST_PASS_VTX,    /* 6 analog vignette */
    UI_GFX_POST_PASS_VTX,    /* 7 saturation */
    UI_GFX_POST_PASS_VTX,    /* 8 noise */
    UI_GFX_POST_PASS_VTX,    /* 9 snow */
    UI_GFX_POST_PASS_VTX,    /* 10 chroma */
    UI_GFX_POST_PASS_VTX,    /* 11 ringing */
    UI_GFX_POST_PASS_VTX,    /* 12 ghost */
    UI_GFX_POST_PASS_VTX,    /* 13 sync */
    UI_GFX_POST_PASS_VTX,    /* 14 dirt */
    UI_GFX_POST_PASS_VTX,    /* 15 interlace */
    UI_GFX_POST_PASS_GRADE,  /* 16 crt */
    UI_GFX_POST_PASS_GRADE   /* 17 dither */
};
static const char *const k_post_item_keys[UI_GFX_POST_TOTAL] = {
    "gfx.fx_profile_distortion", "gfx.fx_lens_vignette", "gfx.fx_ca",        "gfx.fx_motion_blur",
    "gfx.fx_rolling_shut",       "gfx.fx_agc",           "gfx.fx_vignette",  "gfx.fx_saturation",
    "gfx.fx_noise",              "gfx.fx_snow",          "gfx.fx_chroma",    "gfx.fx_ringing",
    "gfx.fx_ghost",              "gfx.fx_sync",          "gfx.fx_dirt",      "gfx.fx_interlace",
    "gfx.fx_crt",                "gfx.fx_dither"};
static const char *const k_post_item_tip_keys[UI_GFX_POST_TOTAL] = {
    "gfx.fx_profile_distortion_tip", "gfx.fx_lens_vignette_tip", "gfx.fx_ca_tip",
    "gfx.fx_motion_blur_tip",        "gfx.fx_rolling_shut_tip",  "gfx.fx_agc_tip",
    "gfx.fx_vignette_tip",           "gfx.fx_saturation_tip",    "gfx.fx_noise_tip",
    "gfx.fx_snow_tip",               "gfx.fx_chroma_tip",        "gfx.fx_ringing_tip",
    "gfx.fx_ghost_tip",              "gfx.fx_sync_tip",          "gfx.fx_dirt_tip",
    "gfx.fx_interlace_tip",          "gfx.fx_crt_tip",           "gfx.fx_dither_tip"};

/* T-242: централизованная синхронизация поста: legacy-биты эффектов
 * (AGC/vignette/saturation/CA) зеркалят fx_pct > 0 (VIGNETTE — любая из двух
 * виньеток), CRT/dither остаются bool-битами; биты проходов ПРОИЗВОДНЫЕ от
 * состава групп (бит = есть эффект группы с x > 0); master: при выключенном
 * всё 0, при 0 включённых эффектов — выключен. */
static void post_sync_all(ui_gfx_settings *io) {
    uint8_t e, passes = 0u, pass_i, i;
    if (!io)
        return;
    io->fx_profile_distortion = io->fx_profile_distortion ? 1u : 0u;
    if (!io->post_enabled) {
        io->post_passes = 0u;
        io->post_effects = 0u;
        io->fx_profile_distortion = 0u;
        memset(io->fx_pct, 0, sizeof(io->fx_pct));
        return;
    }
    e = (uint8_t)(io->post_effects & (uint8_t)(UI_GFX_POST_FX_CRT | UI_GFX_POST_FX_DITHER));
    if (io->fx_profile_distortion)
        e |= (uint8_t)UI_GFX_POST_FX_PROFILE;
    if (io->fx_pct[UI_GFX_FX_AGC_IDX] > 0u)
        e |= (uint8_t)UI_GFX_POST_FX_AGC;
    if (io->fx_pct[UI_GFX_FX_VIGNETTE_IDX] > 0u ||
        io->fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] > 0u)
        e |= (uint8_t)UI_GFX_POST_FX_VIGNETTE;
    if (io->fx_pct[UI_GFX_FX_SATURATION_IDX] > 0u)
        e |= (uint8_t)UI_GFX_POST_FX_SATURATION;
    if (io->fx_pct[UI_GFX_FX_CA_IDX] > 0u)
        e |= (uint8_t)UI_GFX_POST_FX_CA;
    io->post_effects = e;
    if (ui_gfx_post_count(io) == 0u) {
        io->post_enabled = 0u;
        io->post_passes = 0u;
        io->post_effects = 0u;
        io->fx_profile_distortion = 0u;
        memset(io->fx_pct, 0, sizeof(io->fx_pct));
        return;
    }
    for (pass_i = 0u; pass_i < 3u; pass_i++) {
        uint8_t bit = k_post_pass_bits[pass_i];
        for (i = 0u; i < (uint8_t)UI_GFX_POST_TOTAL; i++) {
            if ((k_post_item_groups[i] & bit) != 0u && ui_gfx_post_item_get(io, i)) {
                passes |= bit;
                break;
            }
        }
    }
    io->post_passes = (uint8_t)(passes & UI_GFX_POST_PASS_ALL);
}

static int preset_index_valid(uint8_t preset) {
    return preset < 7u;
}

void ui_gfx_defaults(ui_gfx_settings *out) {
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    out->resolution_idx = 0u;
    out->window_mode = 0u;
    out->vsync = 1u;
    out->hud = k_common_hud; /* T-176: независимое поле, дефолт ВКЛ */
    out->camera_fov_deg = (uint8_t)UI_GFX_CAM_FOV_DEFAULT;
    out->camera_tilt_deg = (uint8_t)UI_GFX_CAM_TILT_DEFAULT;
    (void)ui_gfx_select_preset(out, 0u);
}

int ui_gfx_preset_values(uint8_t preset, ui_gfx_settings *out) {
    const ui_gfx_preset_values_t *p;
    if (!out || !preset_index_valid(preset))
        return 0;
    p = &k_presets[preset];
    out->preset = preset;
    out->base_preset = preset;
    out->internal_scale_pct = p->internal_scale_pct;
    out->quality = 2u; /* T-240: legacy, to remove — всегда high */
    out->post_enabled = p->post_enabled;
    out->post_passes = p->post_passes;
    out->post_effects = p->post_effects;
    out->fx_profile_distortion = 1u; /* T-243: во всех пресетах ВКЛ */
    memcpy(out->fx_pct, p->fx_pct, sizeof(out->fx_pct));
    post_sync_all(out);
    out->vis_mode = p->vis_mode;
    out->vis_contrast = p->vis_contrast;
    out->vis_presharp = p->vis_presharp;
    out->osd = k_common_osd;
    out->hud = k_common_hud;
    out->osd_readable = k_common_osd_readable;
    out->hud_scale_pct = k_common_hud_scale;
    out->osd_alpha_pct = k_common_osd_alpha;
    out->camera_profile = k_common_camera;
    return 1;
}

int ui_gfx_select_preset(ui_gfx_settings *io, uint8_t preset) {
    ui_gfx_settings tmp;
    if (!io || !preset_index_valid(preset))
        return 0;
    tmp = *io;
    if (!ui_gfx_preset_values(preset, &tmp))
        return 0;
    tmp.resolution_idx = io->resolution_idx;
    tmp.window_mode = io->window_mode;
    tmp.vsync = io->vsync;
    /* T-176: «HUD в полёте» перенесён на вкладку «Интерфейс» и не зависит
     * от пресетов графики (как окно/разрешение/VSync). T-252: прицел — тоже
     * независимая настройка вкладки «Интерфейс». */
    tmp.hud = io->hud;
    tmp.crosshair_mode = io->crosshair_mode;
    tmp.camera_fov_deg = io->camera_fov_deg;
    tmp.camera_tilt_deg = io->camera_tilt_deg;
    *io = tmp;
    ui_gfx_clamp(io);
    return 1;
}

int ui_gfx_reset_to_base(ui_gfx_settings *io) {
    if (!io)
        return 0;
    if (!preset_index_valid(io->base_preset))
        io->base_preset = 0u;
    return ui_gfx_select_preset(io, io->base_preset);
}

static float gf_abs(float v) {
    return v < 0.0f ? -v : v;
}

static int strength_eq(float a, float b) {
    return gf_abs(a - b) <= 1e-4f;
}

int ui_gfx_preset_fields_equal(const ui_gfx_settings *a, const ui_gfx_settings *b) {
    if (!a || !b)
        return 0;
    return a->internal_scale_pct == b->internal_scale_pct &&
           a->post_enabled == b->post_enabled && a->post_passes == b->post_passes &&
           a->post_effects == b->post_effects &&
           a->fx_profile_distortion == b->fx_profile_distortion &&
           memcmp(a->fx_pct, b->fx_pct, sizeof(a->fx_pct)) == 0 && a->vis_mode == b->vis_mode &&
           strength_eq(a->vis_contrast, b->vis_contrast) &&
           strength_eq(a->vis_presharp, b->vis_presharp) && a->osd == b->osd &&
           /* T-176: HUD в полёте — настройка «Интерфейса», не входит в пресет. */
           a->osd_readable == b->osd_readable && a->hud_scale_pct == b->hud_scale_pct &&
           a->osd_alpha_pct == b->osd_alpha_pct && a->camera_profile == b->camera_profile;
}

uint8_t ui_gfx_match_preset(const ui_gfx_settings *s) {
    ui_gfx_settings ref;
    uint8_t i;
    if (!s)
        return UI_GFX_PRESET_CUSTOM;
    for (i = 0u; i < 7u; i++) {
        memset(&ref, 0, sizeof(ref));
        (void)ui_gfx_preset_values(i, &ref);
        if (ui_gfx_preset_fields_equal(s, &ref))
            return i;
    }
    return (uint8_t)UI_GFX_PRESET_CUSTOM;
}

static float clamp_strength(float v, float def) {
    if (!(v == v) || v > 3.4028234e38f || v < -3.4028234e38f)
        return def;
    if (v < 0.0f)
        return 0.0f;
    if (v > UI_GFX_STRENGTH_MAX)
        return UI_GFX_STRENGTH_MAX;
    return v;
}

void ui_gfx_clamp(ui_gfx_settings *io) {
    uint8_t i;
    if (!io)
        return;
    if (io->preset >= UI_GFX_PRESET_COUNT)
        io->preset = (uint8_t)UI_GFX_PRESET_CUSTOM;
    if (!preset_index_valid(io->base_preset))
        io->base_preset = 0u;
    if (io->internal_scale_pct < UI_GFX_SCALE_MIN)
        io->internal_scale_pct = UI_GFX_SCALE_MIN;
    if (io->internal_scale_pct > UI_GFX_SCALE_MAX)
        io->internal_scale_pct = UI_GFX_SCALE_MAX;
    io->quality = 2u; /* T-240: legacy, to remove — фиксировано high */
    io->post_enabled = io->post_enabled ? 1u : 0u;
    io->post_passes &= (uint8_t)UI_GFX_POST_PASS_ALL;
    io->post_effects &= (uint8_t)UI_GFX_POST_FX_ALL;
    for (i = 0u; i < (uint8_t)UI_GFX_FX_PCT_COUNT; i++) {
        if (io->fx_pct[i] > (uint16_t)UI_GFX_FX_PCT_MAX)
            io->fx_pct[i] = (uint16_t)UI_GFX_FX_PCT_MAX;
    }
    /* Совместимость со старыми bool-битами: бит задан, а сила 0 -> 100 %.
     * T-242: бит VIGNETTE включает обе виньетки (линзовую и аналоговую). */
    if ((io->post_effects & UI_GFX_POST_FX_AGC) && io->fx_pct[UI_GFX_FX_AGC_IDX] == 0u)
        io->fx_pct[UI_GFX_FX_AGC_IDX] = (uint8_t)UI_GFX_FX_PCT_DEFAULT;
    if ((io->post_effects & UI_GFX_POST_FX_VIGNETTE) &&
        io->fx_pct[UI_GFX_FX_VIGNETTE_IDX] == 0u &&
        io->fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] == 0u) {
        /* T-242: legacy-бит VIGNETTE при обеих нулевых виньетках -> обе 100 %.
         * Если одна из виньеток уже > 0, бит производный (post_sync_all) и
         * вторую включать нельзя — иначе теряется раздельность настроек. */
        io->fx_pct[UI_GFX_FX_VIGNETTE_IDX] = (uint16_t)UI_GFX_FX_PCT_DEFAULT;
        io->fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] = (uint16_t)UI_GFX_FX_PCT_DEFAULT;
    }
    if ((io->post_effects & UI_GFX_POST_FX_SATURATION) &&
        io->fx_pct[UI_GFX_FX_SATURATION_IDX] == 0u)
        io->fx_pct[UI_GFX_FX_SATURATION_IDX] = (uint16_t)UI_GFX_FX_PCT_DEFAULT;
    if ((io->post_effects & UI_GFX_POST_FX_CA) && io->fx_pct[UI_GFX_FX_CA_IDX] == 0u)
        io->fx_pct[UI_GFX_FX_CA_IDX] = (uint16_t)UI_GFX_FX_PCT_DEFAULT;
    io->fx_profile_distortion = io->fx_profile_distortion ? 1u : 0u;
    /* T-242: централизованная синхронизация — legacy-биты эффектов,
     * производные биты проходов (x > 0), канонизация мастера (ВЫКЛ = все 17
     * настроек выключены; включённый мастер при 0 эффектов -> ВЫКЛ). */
    post_sync_all(io);
    if (io->vis_mode >= UI_GFX_VIS_COUNT)
        io->vis_mode = UI_GFX_VIS_OFF;
    io->vis_contrast = clamp_strength(io->vis_contrast, 1.5f);
    io->vis_presharp = clamp_strength(io->vis_presharp, 1.0f);
    io->osd = io->osd ? 1u : 0u;
    io->hud = io->hud ? 1u : 0u;
    io->crosshair_mode = (uint8_t)(io->crosshair_mode % UI_GFX_CROSSHAIR_COUNT);
    io->osd_readable = io->osd_readable ? 1u : 0u;
    if (io->hud_scale_pct == 0u || io->hud_scale_pct > 125u)
        io->hud_scale_pct = 100u;
    else if (io->hud_scale_pct < 88u)
        io->hud_scale_pct = 75u;
    else if (io->hud_scale_pct < 113u)
        io->hud_scale_pct = 100u;
    else
        io->hud_scale_pct = 125u;
    if (io->osd_alpha_pct > 100u)
        io->osd_alpha_pct = 100u;
    io->camera_profile = (uint8_t)(io->camera_profile % UI_GFX_CAM_COUNT);
    io->resolution_idx = (uint8_t)(io->resolution_idx % UI_GFX_RES_COUNT);
    io->window_mode = (uint8_t)(io->window_mode % UI_GFX_WINDOW_COUNT);
    io->vsync = io->vsync ? 1u : 0u;
    /* T-159: FOV/tilt — градусы, валидация/кламп (независимые поля). */
    if (io->camera_fov_deg < (uint8_t)UI_GFX_CAM_FOV_MIN)
        io->camera_fov_deg = (uint8_t)UI_GFX_CAM_FOV_MIN;
    if (io->camera_fov_deg > (uint8_t)UI_GFX_CAM_FOV_MAX)
        io->camera_fov_deg = (uint8_t)UI_GFX_CAM_FOV_MAX;
    if (io->camera_tilt_deg > (uint8_t)UI_GFX_CAM_TILT_MAX)
        io->camera_tilt_deg = (uint8_t)UI_GFX_CAM_TILT_MAX;
}

void ui_gfx_normalize(ui_gfx_settings *io) {
    uint8_t m;
    if (!io)
        return;
    ui_gfx_clamp(io);
    m = ui_gfx_match_preset(io);
    if (m < 7u) {
        io->preset = m;
        io->base_preset = m;
    } else {
        io->preset = (uint8_t)UI_GFX_PRESET_CUSTOM;
    }
}

/* ------------------------------------------------- T-171: постобработка */

const char *ui_gfx_post_item_key(uint8_t idx) {
    return idx < UI_GFX_POST_TOTAL ? k_post_item_keys[idx] : "";
}

const char *ui_gfx_post_item_tip_key(uint8_t idx) {
    return idx < UI_GFX_POST_TOTAL ? k_post_item_tip_keys[idx] : "";
}

int ui_gfx_post_item_numeric(uint8_t idx) {
    return idx < UI_GFX_POST_TOTAL && k_post_item_pct[idx] != 0xFFu;
}

uint16_t ui_gfx_post_item_pct(const ui_gfx_settings *s, uint8_t idx) {
    uint8_t pi;
    if (!s || idx >= UI_GFX_POST_TOTAL)
        return 0u;
    pi = k_post_item_pct[idx];
    if (pi == 0xFFu)
        return 0u;
    return s->fx_pct[pi];
}

void ui_gfx_post_item_pct_set(ui_gfx_settings *io, uint8_t idx, uint16_t pct) {
    uint8_t pi;
    if (!io || idx >= UI_GFX_POST_TOTAL)
        return;
    pi = k_post_item_pct[idx];
    if (pi == 0xFFu)
        return;
    if (pct > (uint16_t)UI_GFX_FX_PCT_MAX)
        pct = (uint16_t)UI_GFX_FX_PCT_MAX;
    io->fx_pct[pi] = pct;
    if (pct > 0u)
        io->post_enabled = 1u;
    /* T-242: после изменения эффекта пересчитываются legacy-биты и
     * производные биты проходов (x > 0); включение эффекта в выключенном
     * проходе автоматически включает проход. */
    post_sync_all(io);
}

uint8_t ui_gfx_post_get_pass_total(uint8_t pass_idx) {
    uint8_t bit, n = 0u, i;
    if (pass_idx >= 3u)
        return 0u;
    bit = k_post_pass_bits[pass_idx];
    for (i = 0u; i < (uint8_t)UI_GFX_POST_TOTAL; i++) {
        if ((k_post_item_groups[i] & bit) != 0u)
            n++;
    }
    return n;
}

uint8_t ui_gfx_post_pass_count(const ui_gfx_settings *s, uint8_t pass_idx) {
    uint8_t bit, n = 0u, i;
    if (!s || !s->post_enabled || pass_idx >= 3u)
        return 0u;
    bit = k_post_pass_bits[pass_idx];
    for (i = 0u; i < (uint8_t)UI_GFX_POST_TOTAL; i++) {
        if ((k_post_item_groups[i] & bit) != 0u && ui_gfx_post_item_get(s, i))
            n++;
    }
    return n;
}

void ui_gfx_post_set_pass_all(ui_gfx_settings *io, uint8_t pass_idx, int on) {
    uint8_t bit, i;
    if (!io || pass_idx >= 3u)
        return;
    bit = k_post_pass_bits[pass_idx];
    if (on) {
        io->post_enabled = 1u;
        io->post_passes |= bit;
        for (i = 0u; i < (uint8_t)UI_GFX_POST_TOTAL; i++) {
            if ((k_post_item_groups[i] & bit) == 0u)
                continue;
            if (k_post_item_pct[i] != 0xFFu)
                io->fx_pct[k_post_item_pct[i]] = (uint16_t)UI_GFX_FX_PCT_DEFAULT;
            else if (k_post_bool_bits[i] == UI_GFX_POST_FX_PROFILE)
                io->fx_profile_distortion = 1u;
            else if (k_post_bool_bits[i] != 0u)
                io->post_effects |= k_post_bool_bits[i];
        }
    } else {
        io->post_passes &= (uint8_t)~bit;
        for (i = 0u; i < (uint8_t)UI_GFX_POST_TOTAL; i++) {
            if ((k_post_item_groups[i] & bit) == 0u)
                continue;
            if (k_post_item_pct[i] != 0xFFu)
                io->fx_pct[k_post_item_pct[i]] = 0u;
            else if (k_post_bool_bits[i] == UI_GFX_POST_FX_PROFILE)
                io->fx_profile_distortion = 0u;
            else if (k_post_bool_bits[i] != 0u)
                io->post_effects &= (uint8_t)~k_post_bool_bits[i];
        }
    }
    post_sync_all(io);
}

int ui_gfx_post_item_get(const ui_gfx_settings *s, uint8_t idx) {
    if (!s || !s->post_enabled || idx >= UI_GFX_POST_TOTAL)
        return 0;
    if (k_post_item_pct[idx] != 0xFFu)
        return s->fx_pct[k_post_item_pct[idx]] > 0u ? 1 : 0;
    if (k_post_bool_bits[idx] == UI_GFX_POST_FX_PROFILE)
        return s->fx_profile_distortion ? 1 : 0;
    if (k_post_bool_bits[idx] != 0u)
        return (s->post_effects & k_post_bool_bits[idx]) ? 1 : 0;
    return 0;
}

uint8_t ui_gfx_post_count(const ui_gfx_settings *s) {
    uint8_t n = 0u;
    uint8_t i;
    if (!s || !s->post_enabled)
        return 0u;
    for (i = 0u; i < (uint8_t)UI_GFX_POST_TOTAL; i++)
        if (ui_gfx_post_item_get(s, i))
            n++;
    return n;
}

uint8_t ui_gfx_post_master_state(const ui_gfx_settings *s) {
    uint8_t n = ui_gfx_post_count(s);
    if (n == 0u)
        return UI_GFX_POST_MASTER_OFF;
    if (n >= (uint8_t)UI_GFX_POST_TOTAL)
        return UI_GFX_POST_MASTER_ON;
    return UI_GFX_POST_MASTER_PARTIAL;
}

void ui_gfx_post_set_all(ui_gfx_settings *io, int on) {
    uint8_t i;
    if (!io)
        return;
    if (on) {
        io->post_enabled = 1u;
        io->fx_profile_distortion = 1u;
        io->post_effects = (uint8_t)(UI_GFX_POST_FX_CRT | UI_GFX_POST_FX_DITHER);
        for (i = 0u; i < (uint8_t)UI_GFX_FX_PCT_COUNT; i++)
            io->fx_pct[i] = (uint16_t)UI_GFX_FX_PCT_DEFAULT;
        post_sync_all(io);
    } else {
        io->post_enabled = 0u;
        post_sync_all(io);
    }
}

void ui_gfx_post_item_toggle(ui_gfx_settings *io, uint8_t idx) {
    if (!io || idx >= UI_GFX_POST_TOTAL)
        return;
    /* Неканонический вход (master OFF с битами): считаем все выключенными. */
    if (!io->post_enabled)
        post_sync_all(io);
    if (k_post_item_pct[idx] != 0xFFu) {
        uint8_t pi = k_post_item_pct[idx];
        if (io->fx_pct[pi] == 0u)
            io->fx_pct[pi] = (uint16_t)UI_GFX_FX_PCT_DEFAULT;
        else
            io->fx_pct[pi] = 0u;
    } else if (k_post_bool_bits[idx] == UI_GFX_POST_FX_PROFILE) {
        io->fx_profile_distortion = io->fx_profile_distortion ? 0u : 1u;
    } else if (k_post_bool_bits[idx] != 0u) {
        io->post_effects ^= k_post_bool_bits[idx];
    } else {
        return;
    }
    io->post_enabled = 1u;
    post_sync_all(io);
}

int ui_gfx_post_row_kind(uint16_t row) {
    if (row == 0u)
        return 0;
    if (row == 1u || row == 7u || row == 19u)
        return 1;
    if (row >= 2u && row <= 6u)
        return 2;
    if (row >= 8u && row <= 18u)
        return 2;
    if (row >= 20u && row <= 21u)
        return 2;
    return -1;
}

uint8_t ui_gfx_post_row_index(uint16_t row) {
    if (row == 1u)
        return 0u;
    if (row == 7u)
        return 1u;
    if (row == 19u)
        return 2u;
    if (row >= 2u && row <= 6u)
        return (uint8_t)(row - 2u);
    if (row >= 8u && row <= 18u)
        return (uint8_t)(row - 3u);
    if (row >= 20u && row <= 21u)
        return (uint8_t)(row - 4u);
    return 0xFFu;
}

/* ------------------------------------------------------------- имена */

const char *ui_gfx_preset_name(uint8_t preset) {
    switch (preset) {
    case 0u:
        return "performance";
    case 1u:
        return "competitive";
    case 2u:
        return "balanced";
    case 3u:
        return "quality";
    case 4u:
        return "high";
    case 5u:
        return "ultra";
    case 6u:
        return "true";
    default:
        return "custom";
    }
}

int ui_gfx_preset_parse(const char *s, uint8_t *preset) {
    static const char *names[8] = {"performance", "competitive", "balanced", "quality",
                                   "high",        "ultra",       "true",     "custom"};
    int i;
    if (!s || !preset)
        return 0;
    for (i = 0; i < 8; i++) {
        if (strcmp(s, names[i]) == 0) {
            *preset = (uint8_t)i;
            return 1;
        }
    }
    return 0;
}

const char *ui_gfx_preset_title_key(uint8_t preset) {
    switch (preset) {
    case 0u:
        return "gfx.preset_performance";
    case 1u:
        return "gfx.preset_competitive";
    case 2u:
        return "gfx.preset_balanced";
    case 3u:
        return "gfx.preset_quality";
    case 4u:
        return "gfx.preset_high";
    case 5u:
        return "gfx.preset_ultra";
    case 6u:
        return "gfx.preset_true";
    default:
        return "gfx.preset_custom";
    }
}

const char *ui_gfx_preset_tip_key(uint8_t preset) {
    switch (preset) {
    case 0u:
        return "gfx.tip_preset_performance";
    case 1u:
        return "gfx.tip_preset_competitive";
    case 2u:
        return "gfx.tip_preset_balanced";
    case 3u:
        return "gfx.tip_preset_quality";
    case 4u:
        return "gfx.tip_preset_high";
    case 5u:
        return "gfx.tip_preset_ultra";
    case 6u:
        return "gfx.tip_preset_true";
    default:
        return "gfx.tip_preset_custom";
    }
}

const char *ui_gfx_vis_mode_name(uint8_t mode) {
    switch (mode % UI_GFX_VIS_COUNT) {
    case UI_GFX_VIS_CONTRAST:
        return "contrast";
    case UI_GFX_VIS_PRESHARP:
        return "presharp";
    case UI_GFX_VIS_CONTRAST_PRESHARP:
        return "contrast_presharp";
    default:
        return "off";
    }
}

int ui_gfx_vis_mode_parse(const char *s, uint8_t *mode) {
    if (!s || !mode)
        return 0;
    if (strcmp(s, "off") == 0)
        *mode = UI_GFX_VIS_OFF;
    else if (strcmp(s, "contrast") == 0)
        *mode = UI_GFX_VIS_CONTRAST;
    else if (strcmp(s, "presharp") == 0)
        *mode = UI_GFX_VIS_PRESHARP;
    else if (strcmp(s, "contrast_presharp") == 0)
        *mode = UI_GFX_VIS_CONTRAST_PRESHARP;
    else
        return 0;
    return 1;
}

int ui_gfx_resolution_get(uint8_t idx, int *w, int *h) {
    static const int ws[UI_GFX_RES_COUNT] = {1280, 1600, 1920, 2560, 1366};
    static const int hs[UI_GFX_RES_COUNT] = {720, 900, 1080, 1440, 768};
    idx %= (uint8_t)UI_GFX_RES_COUNT;
    if (w)
        *w = ws[idx];
    if (h)
        *h = hs[idx];
    return 1;
}

int ui_gfx_resolution_find(int w, int h, uint8_t *idx) {
    uint8_t i;
    for (i = 0u; i < (uint8_t)UI_GFX_RES_COUNT; i++) {
        int rw = 0, rh = 0;
        (void)ui_gfx_resolution_get(i, &rw, &rh);
        if (rw == w && rh == h) {
            if (idx)
                *idx = i;
            return 1;
        }
    }
    return 0;
}

int ui_gfx_quality_scale_pct(uint8_t quality) {
    switch (quality % UI_GFX_QUALITY_COUNT) {
    case 0u:
        return 75;
    case 2u:
        return 125;
    default:
        return 100;
    }
}

const char *ui_gfx_window_mode_name(uint8_t idx) {
    switch (idx % UI_GFX_WINDOW_COUNT) {
    case 1u:
        return "borderless";
    case 2u:
        return "fullscreen";
    default:
        return "window";
    }
}

int ui_gfx_window_mode_parse(const char *s, uint8_t *idx) {
    if (!s || !idx)
        return 0;
    if (strcmp(s, "window") == 0 || strcmp(s, "windowed") == 0) {
        *idx = 0u;
        return 1;
    }
    if (strcmp(s, "borderless") == 0) {
        *idx = 1u;
        return 1;
    }
    if (strcmp(s, "fullscreen") == 0 || strcmp(s, "full") == 0) {
        *idx = 2u;
        return 1;
    }
    return 0;
}

/* T-240: quality — legacy, to remove. В рабочем приложении всегда high;
 * функции имени/парсинга оставлены только для чтения старых файлов. */
const char *ui_gfx_quality_name(uint8_t quality) {
    if (quality == 2u)
        return "high";
    switch (quality % UI_GFX_QUALITY_COUNT) {
    case 0u:
        return "low";
    case 2u:
        return "high";
    default:
        return "medium";
    }
}

int ui_gfx_quality_parse(const char *s, uint8_t *idx) {
    if (!s || !idx)
        return 0;
    if (strcmp(s, "low") == 0) {
        *idx = 0u;
        return 1;
    }
    if (strcmp(s, "medium") == 0) {
        *idx = 1u;
        return 1;
    }
    if (strcmp(s, "high") == 0) {
        *idx = 2u;
        return 1;
    }
    return 0;
}

/* ---------------------------------------------------------- доступ в ctx */

void ui_gfx_get(const ui_ctx *ctx, ui_gfx_settings *out) {
    if (!out)
        return;
    if (!ctx) {
        ui_gfx_defaults(out);
        return;
    }
    *out = ctx->gfx;
    ui_gfx_clamp(out);
}

void ui_gfx_set(ui_ctx *ctx, const ui_gfx_settings *in) {
    if (!ctx || !in)
        return;
    ctx->gfx = *in;
    ui_gfx_normalize(&ctx->gfx);
    ctx->a11y_osd_readable = ctx->gfx.osd_readable;
    ctx->a11y_scanlines = (uint8_t)((ctx->gfx.post_effects & UI_GFX_POST_FX_CRT) ? 1u : 0u);
    ctx->a11y_crt = ctx->a11y_scanlines ? 1u : 0u;
}

void ui_gfx_set_gpu_info(ui_ctx *ctx, uint8_t gpu_tier, const char *renderer) {
    size_t n = 0u;
    if (!ctx)
        return;
    ctx->gfx_gpu_tier = gpu_tier <= UI_GPU_TIER_MODERN ? gpu_tier : UI_GPU_TIER_UNKNOWN;
    ctx->gfx_gpu_renderer[0] = '\0';
    if (renderer) {
        while (renderer[n] && n + 1u < sizeof(ctx->gfx_gpu_renderer)) {
            ctx->gfx_gpu_renderer[n] = renderer[n];
            n++;
        }
        ctx->gfx_gpu_renderer[n] = '\0';
    }
}

void ui_gfx_set_first_run(ui_ctx *ctx, int first_run) {
    if (!ctx)
        return;
    ctx->gfx_first_run = first_run ? 1u : 0u;
}

uint8_t ui_gfx_gpu_tier(const ui_ctx *ctx) {
    return ctx ? ctx->gfx_gpu_tier : UI_GPU_TIER_UNKNOWN;
}

const char *ui_gfx_gpu_renderer(const ui_ctx *ctx) {
    return (ctx && ctx->gfx_gpu_renderer[0]) ? ctx->gfx_gpu_renderer : "";
}

int ui_gfx_first_run(const ui_ctx *ctx) {
    return ctx && ctx->gfx_first_run;
}

static int note_push(const char **keys, int count, int max, const char *key) {
    int i;
    if (!keys || count >= max || !key)
        return count;
    for (i = 0; i < count; i++) {
        if (strcmp(keys[i], key) == 0)
            return count;
    }
    keys[count] = key;
    return count + 1;
}

int ui_gfx_note_keys(const ui_gfx_settings *s, uint8_t gpu_tier, int first_run, const char **keys,
                     int max) {
    int n = 0;
    uint8_t preset;
    if (!s)
        return 0;
    preset = s->preset;
    if (first_run)
        n = note_push(keys, n, max, "gfx.note_first_run");
    if (preset == UI_GFX_PRESET_CUSTOM)
        n = note_push(keys, n, max, "gfx.note_custom");
    if (preset == 4u || preset == 5u || preset == 6u) {
        if (gpu_tier == UI_GPU_TIER_GT_9600) {
            if (preset == 4u)
                n = note_push(keys, n, max, "gfx.warn_9600_high");
            else
                n = note_push(keys, n, max, "gfx.warn_9600_ultra");
        } else {
            n = note_push(keys, n, max, "gfx.warn_gpu_depends");
        }
    }
    if (s->internal_scale_pct > 100u && gpu_tier != UI_GPU_TIER_MODERN)
        n = note_push(keys, n, max, "gfx.warn_ssaa");
    if (s->internal_scale_pct < 100u && s->vis_mode == UI_GFX_VIS_OFF)
        n = note_push(keys, n, max, "gfx.warn_vis_off");
    if (!s->post_enabled || s->post_passes == 0u)
        n = note_push(keys, n, max, "gfx.warn_no_post");
    if (s->window_mode == 0u && (gpu_tier == UI_GPU_TIER_GT_9600 || gpu_tier == UI_GPU_TIER_WEAK) &&
        (preset == 0u || preset == 1u))
        n = note_push(keys, n, max, "gfx.hint_borderless");
    if (gpu_tier == UI_GPU_TIER_GT_9600 || gpu_tier == UI_GPU_TIER_WEAK)
        n = note_push(keys, n, max, "gfx.note_gpu_weak");
    return n;
}

/* ------------------------------------------------ доступность (T-114) */

void ui_a11y_get(const ui_ctx *ctx, uint8_t *flicker_reduce, uint8_t *flashes) {
    if (!ctx) {
        if (flicker_reduce)
            *flicker_reduce = 1u;
        if (flashes)
            *flashes = 1u;
        return;
    }
    if (flicker_reduce)
        *flicker_reduce = ctx->a11y_flicker_reduce ? 1u : 0u;
    if (flashes)
        *flashes = ctx->a11y_flashes ? 1u : 0u;
}

void ui_a11y_set(ui_ctx *ctx, uint8_t flicker_reduce, uint8_t flashes) {
    if (!ctx)
        return;
    ctx->a11y_flicker_reduce = flicker_reduce ? 1u : 0u;
    ctx->a11y_flashes = flashes ? 1u : 0u;
}

/* ------------------------------------------------------------- VTX/дрон */

static void ui_gfx_copy(char *dst, size_t cap, const char *src) {
    size_t n = 0u;
    if (!dst || cap == 0u)
        return;
    if (src) {
        while (src[n] && n + 1u < cap) {
            dst[n] = src[n];
            n++;
        }
    }
    dst[n] = '\0';
}

static int ui_vtx_snr_clamp(int v) {
    if (v < UI_VTX_SNR_MIN)
        return UI_VTX_SNR_MIN;
    if (v > UI_VTX_SNR_MAX)
        return UI_VTX_SNR_MAX;
    return v;
}

void ui_vtx_defaults(ui_vtx_settings *out) {
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    out->vtx_power_dbm = 27u;
    out->vtx_power_override = 0u;
    out->vtx_snr_db = (int8_t)UI_VTX_SNR_DEFAULT;
}

void ui_vtx_get(const ui_ctx *ctx, ui_vtx_settings *out) {
    uint8_t v = 27u;
    if (!out)
        return;
    ui_vtx_defaults(out);
    if (!ctx)
        return;
    out->vtx_power_override = ctx->vtx_power_override ? 1u : 0u;
    if (out->vtx_power_override)
        v = ctx->vtx_power_dbm;
    else if (ctx->vtx_preset_dbm == 23u || ctx->vtx_preset_dbm == 27u || ctx->vtx_preset_dbm == 30u)
        v = ctx->vtx_preset_dbm;
    if (v < 23u || v > 30u)
        v = 27u;
    out->vtx_power_dbm = v;
    out->vtx_snr_db = (int8_t)ui_vtx_snr_clamp((int)ctx->vtx_snr_db);
}

void ui_vtx_set(ui_ctx *ctx, const ui_vtx_settings *in) {
    if (!ctx || !in)
        return;
    if (in->vtx_power_override &&
        (in->vtx_power_dbm == 23u || in->vtx_power_dbm == 27u || in->vtx_power_dbm == 30u)) {
        ctx->vtx_power_override = 1u;
        ctx->vtx_power_dbm = in->vtx_power_dbm;
    } else {
        ctx->vtx_power_override = 0u;
        if (ctx->vtx_preset_dbm >= 23u && ctx->vtx_preset_dbm <= 30u)
            ctx->vtx_power_dbm = ctx->vtx_preset_dbm;
    }
    ctx->vtx_snr_db = (int8_t)ui_vtx_snr_clamp((int)in->vtx_snr_db);
}

uint8_t ui_vtx_power_effective(const ui_ctx *ctx, const ui_state *st) {
    uint32_t pid;
    int known = 0;
    uint8_t dbm;
    if (!ctx)
        return 27u;
    if (ctx->vtx_power_override &&
        (ctx->vtx_power_dbm == 23u || ctx->vtx_power_dbm == 27u || ctx->vtx_power_dbm == 30u))
        return ctx->vtx_power_dbm;
    if (ctx->vtx_preset_dbm == 23u || ctx->vtx_preset_dbm == 27u || ctx->vtx_preset_dbm == 30u)
        return ctx->vtx_preset_dbm;
    pid = st ? st->drone_preset_id : 1u;
    dbm = ui_preset_tx_dbm(ctx, pid, &known);
    if (known && dbm >= 23u && dbm <= 30u)
        return dbm;
    pid = st ? st->drone_preset_id % 3u : 1u;
    if (pid == 0u)
        return 23u;
    if (pid == 2u)
        return 30u;
    return 27u;
}

void ui_drone_info_set(ui_ctx *ctx, const ui_drone_info *in) {
    if (!ctx || !in)
        return;
    ui_gfx_copy(ctx->drone_antenna, sizeof(ctx->drone_antenna), in->antenna);
    ui_gfx_copy(ctx->drone_frequency, sizeof(ctx->drone_frequency), in->frequency);
    ui_gfx_copy(ctx->drone_mass_tw, sizeof(ctx->drone_mass_tw), in->mass_tw);
    ui_gfx_copy(ctx->drone_pid_rates, sizeof(ctx->drone_pid_rates), in->pid_rates);
    ctx->drone_info_valid = in->has_info ? 1u : 0u;
    ctx->drone_pid_valid = in->pid_valid ? 1u : 0u;
    if (in->vtx_preset_dbm == 23u || in->vtx_preset_dbm == 27u || in->vtx_preset_dbm == 30u)
        ctx->vtx_preset_dbm = in->vtx_preset_dbm;
    if (!ctx->vtx_power_override)
        ctx->vtx_power_dbm = ctx->vtx_preset_dbm;
}

/* T-219: ui_control_info_set/get определены в ui_control.c. */

void ui_drone_info_get(const ui_ctx *ctx, ui_drone_info *out) {
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    if (!ctx)
        return;
    ui_gfx_copy(out->antenna, sizeof(out->antenna), ctx->drone_antenna);
    ui_gfx_copy(out->frequency, sizeof(out->frequency), ctx->drone_frequency);
    ui_gfx_copy(out->mass_tw, sizeof(out->mass_tw), ctx->drone_mass_tw);
    ui_gfx_copy(out->pid_rates, sizeof(out->pid_rates), ctx->drone_pid_rates);
    out->vtx_preset_dbm = ctx->vtx_preset_dbm;
    out->has_info = ctx->drone_info_valid;
    out->pid_valid = ctx->drone_pid_valid;
}

/* --------------------------------------------- логи полёта (T-165) */

uint8_t ui_flight_log_get(const ui_ctx *ctx) {
    return (ctx && ctx->flight_log) ? 1u : 0u;
}

void ui_flight_log_set(ui_ctx *ctx, uint8_t enabled) {
    if (!ctx)
        return;
    ctx->flight_log = enabled ? 1u : 0u;
}
