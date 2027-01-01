/* app_web_gfx.c — T-250: маппинг настроек графики для web-рантайма. */
#include "app_web_gfx.h"

#include "camera/camera_profiles.h"

#include <string.h>

static const mt_cam_profile_id k_web_cam_ids[APP_WEB_GFX_CAM_PROFILES] = {
    MT_CAM_PROFILE_P1_RATEL2, MT_CAM_PROFILE_P2_PREDATOR5_M8,
    MT_CAM_PROFILE_P3_PHOENIX2_SP_V3_43, MT_CAM_PROFILE_P4_TOOTHLESS2_43,
    MT_CAM_PROFILE_P5_ANT};

int app_web_gfx_vis_has_contrast(int mode) {
    return mode == (int)UI_GFX_VIS_CONTRAST || mode == (int)UI_GFX_VIS_CONTRAST_PRESHARP;
}

int app_web_gfx_vis_has_presharp(int mode) {
    return mode == (int)UI_GFX_VIS_PRESHARP || mode == (int)UI_GFX_VIS_CONTRAST_PRESHARP;
}

uint32_t app_web_gfx_scale_alpha(uint32_t rgba, uint32_t pct) {
    uint32_t a = (rgba >> 24) & 0xffu;
    uint32_t na = (a * pct) / 80u;
    if (na > 255u)
        na = 255u;
    return (rgba & 0x00ffffffu) | (na << 24);
}

const char *app_web_gfx_window_mode_name(uint8_t mode) {
    switch (mode % UI_GFX_WINDOW_COUNT) {
    case 1u:
        return "borderless";
    case 2u:
        return "fullscreen";
    default:
        return "window";
    }
}

void app_web_gfx_build_plan(const ui_gfx_settings *in, app_web_gfx_plan *out) {
    ui_gfx_settings g;
    uint8_t mode;
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    if (in)
        g = *in;
    else
        ui_gfx_defaults(&g);
    ui_gfx_clamp(&g);

    out->camera_profile = (uint8_t)(g.camera_profile % APP_WEB_GFX_CAM_PROFILES);
    out->camera_profile_id = (int32_t)k_web_cam_ids[out->camera_profile];
    /* T-159: как app_camera_fov_eff/app_camera_tilt_eff — при выходе за
     * диапазон возвращается дефолт (clamp выше уже приводит к границе). */
    out->camera_fov_deg = g.camera_fov_deg;
    if (out->camera_fov_deg < (uint8_t)UI_GFX_CAM_FOV_MIN ||
        out->camera_fov_deg > (uint8_t)UI_GFX_CAM_FOV_MAX)
        out->camera_fov_deg = (uint8_t)UI_GFX_CAM_FOV_DEFAULT;
    out->camera_tilt_deg = g.camera_tilt_deg;
    /* UI_GFX_CAM_TILT_MIN == 0: нижняя граница для uint8_t недостижима. */
    if (out->camera_tilt_deg > (uint8_t)UI_GFX_CAM_TILT_MAX)
        out->camera_tilt_deg = (uint8_t)UI_GFX_CAM_TILT_DEFAULT;

    out->internal_scale_pct = g.internal_scale_pct;
    out->post_enabled = g.post_enabled ? 1 : 0;
    out->post_passes = (int32_t)(g.post_passes & UI_GFX_POST_PASS_ALL);
    out->post_effects = (int32_t)(g.post_effects & UI_GFX_POST_FX_ALL);
    out->lens_vignette_pct = g.fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX];
    out->lens_vignette_scale = (float)out->lens_vignette_pct * 0.01f;

    out->vis_mode = (uint8_t)(g.vis_mode % UI_GFX_VIS_COUNT);
    out->vis_enabled = (out->vis_mode != UI_GFX_VIS_OFF) ? 1u : 0u;
    out->vis_contrast = app_web_gfx_vis_has_contrast((int)out->vis_mode) ? g.vis_contrast : 0.0f;
    out->vis_presharp = app_web_gfx_vis_has_presharp((int)out->vis_mode) ? g.vis_presharp : 0.0f;

    out->osd = g.osd ? 1u : 0u;
    out->osd_readable = g.osd_readable ? 1u : 0u;
    out->osd_alpha_pct = g.osd_alpha_pct;
    mode = out->osd_alpha_pct > 100u ? 100u : out->osd_alpha_pct;
    out->osd_palette[0] = app_web_gfx_scale_alpha(APP_WEB_GFX_OSD_COLOR0, mode);
    out->osd_palette[1] = app_web_gfx_scale_alpha(APP_WEB_GFX_OSD_COLOR1, mode);
    out->osd_palette[2] = app_web_gfx_scale_alpha(APP_WEB_GFX_OSD_COLOR2, mode);
    out->hud = g.hud ? 1u : 0u;
    out->hud_scale_pct = g.hud_scale_pct;
    out->crosshair_mode = (uint8_t)(g.crosshair_mode % UI_GFX_CROSSHAIR_COUNT);
    out->crosshair_color = UI_GFX_CROSSHAIR_UI_RGBA;

    out->resolution_idx = (uint8_t)(g.resolution_idx % UI_GFX_RES_COUNT);
    out->res_w = 1280;
    out->res_h = 720;
    (void)ui_gfx_resolution_get(out->resolution_idx, &out->res_w, &out->res_h);
    out->window_mode = (uint8_t)(g.window_mode % UI_GFX_WINDOW_COUNT);
    out->vsync = g.vsync ? 1u : 0u;
}
