/* app_web_gfx.h — T-250: чистый маппинг/валидация ui_gfx_settings для
 * браузерного рантайма (паритет с desktop mt_app.c: app_gfx_apply_render,
 * app_apply_camera_controls/profile, app_apply_osd_palette,
 * app_apply_window_settings).
 *
 * Модуль без GL и без глобального состояния: принимает снимок настроек UI и
 * строит план применения (итоговые поля/клампы/палитра OSD/разрешение).
 * Runtime применяет план к render_retro/камере/OSD, JS — к canvas/окну/vsync.
 *
 * // thread: any   // owns: out  // deterministic: yes (без времени/рандома)
 */
#ifndef APP_WEB_GFX_H
#define APP_WEB_GFX_H

#include <stdint.h>

#include "ui_gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_WEB_GFX_CAM_PROFILES 5

/* Базовая палитра OSD (RGBA8888), как desktop app_apply_osd_palette. */
#define APP_WEB_GFX_OSD_COLOR0 0xFFFAF5F2u
#define APP_WEB_GFX_OSD_COLOR1 0xE6140E0Bu
#define APP_WEB_GFX_OSD_COLOR2 0xB3BDA79Au

typedef struct {
    /* Камера: индекс 0..4 и id профиля (mt_cam_profile_id), валидные FOV/tilt. */
    uint8_t camera_profile;
    int32_t camera_profile_id;
    uint8_t camera_fov_deg;
    uint8_t camera_tilt_deg;
    /* Рендер (quality — всегда HIGH, legacy quality UI фиксирован 2). */
    uint8_t internal_scale_pct;
    int32_t post_enabled;
    int32_t post_passes;  /* UI_GFX_POST_PASS_* == RR__POST_PASS_* */
    int32_t post_effects; /* UI_GFX_POST_FX_* == RR__POST_FX_* */
    uint16_t lens_vignette_pct;
    float lens_vignette_scale; /* fx_pct[LENS] * 0.01f */
    uint8_t vis_mode;
    uint8_t vis_enabled;
    float vis_contrast;  /* 0 при режиме без контраста */
    float vis_presharp;  /* 0 при режиме без прешарпа */
    /* OSD/HUD. */
    uint8_t osd;
    uint8_t osd_readable;
    uint8_t osd_alpha_pct;
    uint32_t osd_palette[3];
    uint8_t hud;
    uint8_t hud_scale_pct;
    uint8_t crosshair_mode; /* UI_GFX_CROSSHAIR_* (T-252) */
    uint32_t crosshair_color;
    /* Окно/дисплей. */
    uint8_t resolution_idx;
    int32_t res_w, res_h;
    uint8_t window_mode;
    uint8_t vsync;
} app_web_gfx_plan;

/* Строит нормализованный план; NULL in -> дефолты ui_gfx_defaults. */
void app_web_gfx_build_plan(const ui_gfx_settings *in, app_web_gfx_plan *out);

/* Масштаб альфы RGBA8888 на pct/80 (desktop app_scale_rgba_alpha), clamp 255. */
uint32_t app_web_gfx_scale_alpha(uint32_t rgba, uint32_t pct);

int app_web_gfx_vis_has_contrast(int mode);
int app_web_gfx_vis_has_presharp(int mode);

/* Имя режима окна для логов/диагностики (0=window, 1=borderless, 2=fullscreen). */
const char *app_web_gfx_window_mode_name(uint8_t mode);

#ifdef __cplusplus
}
#endif

#endif /* APP_WEB_GFX_H */
