/* test_app_graphics.c — T-114: unit-тесты settings_graphics.json (сериализация,
 * валидация/клампы, битый/отсутствующий файл без перезаписи, миграция из
 * settings_ui.json), 7 пресетов, Custom-сравнения и auto-detect GPU. */
#include "app_graphics.h"
#include "ui_gfx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static int write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    size_t n = strlen(text);
    if (!f)
        return -1;
    if (fwrite(text, 1u, n, f) != n) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

static char *read_text(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    long sz;
    char *buf;
    size_t rd;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    sz = ftell(f);
    if (sz < 0 || sz > 1024 * 1024) {
        fclose(f);
        return NULL;
    }
    fseek(f, 0, SEEK_SET);
    buf = (char *)malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    rd = fread(buf, 1u, (size_t)sz, f);
    fclose(f);
    buf[rd] = '\0';
    if (out_len)
        *out_len = rd;
    return buf;
}

static int file_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    fclose(f);
    return 1;
}

static int floats_eq(float a, float b) {
    float d = a - b;
    return (d < 0.0005f && d > -0.0005f) ? 1 : 0;
}

static int preset_fields_eq(const ui_gfx_settings *a, const ui_gfx_settings *b) {
    return ui_gfx_preset_fields_equal(a, b);
}

static void test_defaults_and_presets(void) {
    ui_gfx_settings d;
    static const uint8_t scales[7] = {25, 30, 35, 40, 50, 100, 125};
    static const uint8_t quals[7] = {2, 2, 2, 2, 2, 2, 2}; /* T-240: legacy = high */
    static const uint8_t passes[7] = {1, 3, 7, 7, 7, 7, 7};
    static const uint8_t effects[7] = {64, 69, 93, 93, 125, 127, 127};
    static const uint8_t vis[7] = {3, 3, 3, 3, 3, 0, 0};
    int i;

    ui_gfx_defaults(&d);
    CHECK(d.preset == 0u && d.base_preset == 0u, "defaults preset=performance");
    CHECK(d.internal_scale_pct == 25u && d.quality == 2u, "defaults scale/quality 25/high");
    CHECK(d.post_enabled == 1u && d.post_passes == 1u && d.post_effects == UI_GFX_POST_FX_PROFILE,
          "T-242: defaults Performance post: derived optics only, no legacy bits");
    CHECK(UI_GFX_POST_TOTAL == 18u && UI_GFX_FX_PCT_COUNT == 15u &&
              ui_gfx_post_count(&d) == 3u && d.fx_profile_distortion == 1u,
          "T-243: Performance default post 3/18 (profile + motion blur + rolling shutter)");
    CHECK(d.fx_pct[UI_GFX_FX_NOISE_IDX] == 0u && d.fx_pct[UI_GFX_FX_MOTION_BLUR_IDX] == 100u &&
              d.fx_pct[UI_GFX_FX_ROLLING_SHUT_IDX] == 100u &&
              d.fx_pct[UI_GFX_FX_AGC_IDX] == 0u &&
              d.fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] == 0u &&
              d.fx_pct[UI_GFX_FX_VIGNETTE_IDX] == 0u,
          "T-242: Performance no VTX effects; motion/rolling 100%, both vignettes off");
    CHECK(d.vis_mode == UI_GFX_VIS_CONTRAST_PRESHARP && floats_eq(d.vis_contrast, 1.5f) &&
              floats_eq(d.vis_presharp, 1.0f),
          "defaults visibility contrast+presharp 1.5/1.0");
    CHECK(d.osd == 1u && d.hud == 1u && d.osd_readable == 1u && d.hud_scale_pct == 100u &&
              d.osd_alpha_pct == 80u && d.camera_profile == 0u,
          "defaults OSD/HUD/camera");
    CHECK(d.resolution_idx == 0u && d.window_mode == 0u && d.vsync == 1u,
          "defaults independent window/res/vsync");

    for (i = 0; i < 7; i++) {
        ui_gfx_settings p;
        memset(&p, 0, sizeof(p));
        CHECK(ui_gfx_preset_values((uint8_t)i, &p), "preset_values ok");
        CHECK(p.preset == (uint8_t)i && p.base_preset == (uint8_t)i, "preset index stored");
        CHECK(p.internal_scale_pct == scales[i], "preset scale");
        CHECK(p.quality == quals[i], "preset quality");
        CHECK(p.post_enabled == 1u && p.post_passes == passes[i], "preset post passes");
        CHECK(p.post_effects == effects[i], "preset post effects");
        CHECK(p.vis_mode == vis[i], "preset visibility mode");
        CHECK(ui_gfx_match_preset(&p) == (uint8_t)i, "preset matches itself");
        CHECK(strcmp(ui_gfx_preset_name((uint8_t)i), ui_gfx_preset_title_key((uint8_t)i) + 5) != 0,
              "preset name/title key both present");
    }
    /* Independent fields survive preset selection. */
    ui_gfx_defaults(&d);
    d.resolution_idx = 2u;
    d.window_mode = 1u;
    d.vsync = 0u;
    for (i = 0; i < 7; i++) {
        CHECK(ui_gfx_select_preset(&d, (uint8_t)i), "select preset");
        CHECK(d.resolution_idx == 2u && d.window_mode == 1u && d.vsync == 0u,
              "select preset preserves window/res/vsync");
        CHECK(d.internal_scale_pct == scales[i] && d.preset == (uint8_t)i, "select applies values");
    }
    /* True is SSAA 1.25x. */
    (void)ui_gfx_select_preset(&d, 6u);
    CHECK(d.internal_scale_pct == 125u && d.quality == 2u, "True = 125% SSAA + HIGH");
    (void)ui_gfx_select_preset(&d, 5u);
    CHECK(d.internal_scale_pct == 100u && d.post_effects == UI_GFX_POST_FX_ALL,
          "Ultra = 100% + full post");
}

static void test_custom_compare_and_reset(void) {
    ui_gfx_settings s, ref;
    ui_gfx_defaults(&s);
    (void)ui_gfx_select_preset(&s, 1u); /* competitive */
    s.internal_scale_pct = 35u;
    ui_gfx_normalize(&s);
    CHECK(s.preset == UI_GFX_PRESET_CUSTOM && s.base_preset == 1u,
          "edit scale -> custom, base competitive");
    /* Toggle a post effect too. */
    s.post_effects ^= (uint8_t)UI_GFX_POST_FX_DITHER;
    ui_gfx_normalize(&s);
    CHECK(s.preset == UI_GFX_PRESET_CUSTOM && s.base_preset == 1u, "edit effect stays custom");
    /* Revert manually to the preset values -> name returns to preset. */
    memset(&ref, 0, sizeof(ref));
    (void)ui_gfx_preset_values(1u, &ref);
    ref.resolution_idx = s.resolution_idx;
    ref.window_mode = s.window_mode;
    ref.vsync = s.vsync;
    s = ref;
    ui_gfx_normalize(&s);
    CHECK(s.preset == 1u && s.base_preset == 1u, "manual revert returns preset name");
    /* Independent fields never cause Custom. */
    s.resolution_idx = 3u;
    s.window_mode = 2u;
    s.vsync = 0u;
    ui_gfx_normalize(&s);
    CHECK(s.preset == 1u, "independent window/res/vsync do not change preset");
    /* Reset to base preserves independent fields. */
    s.internal_scale_pct = 70u;
    ui_gfx_normalize(&s);
    CHECK(s.preset == UI_GFX_PRESET_CUSTOM, "scale 70 -> custom");
    CHECK(ui_gfx_reset_to_base(&s), "reset_to_base");
    CHECK(s.preset == 1u && s.internal_scale_pct == 30u && s.resolution_idx == 3u &&
              s.window_mode == 2u && s.vsync == 0u,
          "reset_to_base restores preset fields, keeps independent");
    /* Visibility strength difference is Custom. */
    s.vis_contrast = 1.2f;
    ui_gfx_normalize(&s);
    CHECK(s.preset == UI_GFX_PRESET_CUSTOM && s.base_preset == 1u, "vis strength diff -> custom");
    s.vis_contrast = 1.5f;
    ui_gfx_normalize(&s);
    CHECK(s.preset == 1u, "vis strength revert -> preset");
    /* Default reset returns Performance. */
    ui_gfx_defaults(&s);
    CHECK(s.preset == 0u && s.internal_scale_pct == 25u && s.resolution_idx == 0u,
          "defaults reset = Performance + independent defaults");
}

static void test_clamps(void) {
    ui_gfx_settings s;
    ui_gfx_defaults(&s);
    s.internal_scale_pct = 5u;
    s.vis_contrast = -1.0f;
    s.vis_presharp = 9.0f;
    s.quality = 9u;
    s.post_passes = 0xFFu;
    s.post_effects = 0xFFu;
    s.vis_mode = 9u;
    s.hud_scale_pct = 10u;
    s.osd_alpha_pct = 250u;
    s.camera_profile = 9u;
    s.resolution_idx = 9u;
    s.window_mode = 7u;
    ui_gfx_clamp(&s);
    CHECK(s.internal_scale_pct == 25u, "clamp scale low 25");
    CHECK(floats_eq(s.vis_contrast, 0.0f) && floats_eq(s.vis_presharp, 2.0f),
          "clamp strength 0..2");
    CHECK(s.quality == 2u, "T-240: legacy quality invalid/old -> fixed high");
    CHECK(s.post_passes == UI_GFX_POST_PASS_ALL && s.post_effects == UI_GFX_POST_FX_ALL,
          "masks limited");
    CHECK(s.fx_pct[UI_GFX_FX_AGC_IDX] == 100u && s.fx_pct[UI_GFX_FX_VIGNETTE_IDX] == 100u &&
              s.fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] == 100u &&
              s.fx_pct[UI_GFX_FX_NOISE_IDX] == 0u,
          "T-242: legacy VIGNETTE bit -> both vignettes 100, AGC 100, noise stays 0");
    {
        uint8_t k;
        for (k = 0u; k < UI_GFX_FX_PCT_COUNT; k++)
            s.fx_pct[k] = 999u;
        ui_gfx_clamp(&s);
        CHECK(s.fx_pct[UI_GFX_FX_NOISE_IDX] == 300u, "T-241: fx_pct clamps to 300");
    }
    CHECK(s.vis_mode == UI_GFX_VIS_OFF, "invalid vis mode -> off");
    CHECK(s.hud_scale_pct == 75u, "hud scale snaps to 75");
    CHECK(s.osd_alpha_pct == 100u, "osd alpha <=100");
    CHECK(s.camera_profile == 4u && s.resolution_idx == 4u && s.window_mode == 1u,
          "enum modulo clamps (T-122: 9 % 5 = 1366x768 idx4)");
    s.internal_scale_pct = 250u;
    s.hud_scale_pct = 200u;
    s.osd_alpha_pct = 0u;
    s.vis_contrast = 1000000000.0f;
    ui_gfx_clamp(&s);
    CHECK(s.internal_scale_pct == 200u && s.hud_scale_pct == 100u && s.osd_alpha_pct == 0u,
          "clamp scale high / hud scale invalid / alpha 0");
    CHECK(floats_eq(s.vis_contrast, 2.0f), "large finite strength clamps to 2");
}

static void test_json_roundtrip_and_parse(void) {
    ui_gfx_settings s, out, ref;
    char buf[8192];
    size_t len = 0u;
    char err[160];

    ui_gfx_defaults(&s);
    (void)ui_gfx_select_preset(&s, 4u); /* high */
    s.internal_scale_pct = 45u;
    s.fx_pct[UI_GFX_FX_NOISE_IDX] = 300u;
    s.fx_pct[UI_GFX_FX_SNOW_IDX] = 275u;
    s.fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] = 250u; /* T-242: отдельная виньетка оптики */
    s.post_effects &= (uint8_t)(UI_GFX_POST_FX_ALL & ~UI_GFX_POST_FX_DITHER);
    s.vis_mode = UI_GFX_VIS_CONTRAST;
    s.vis_contrast = 1.2f;
    s.vis_presharp = 0.7f;
    s.hud = 0u;
    s.osd_readable = 0u;
    s.hud_scale_pct = 125u;
    s.osd_alpha_pct = 65u;
    s.camera_profile = 3u;
    s.resolution_idx = 2u;
    s.window_mode = 2u;
    s.vsync = 0u;
    ui_gfx_normalize(&s);
    CHECK(s.preset == UI_GFX_PRESET_CUSTOM && s.base_preset == 4u, "custom base high");

    CHECK(app_graphics_build_json(&s, buf, sizeof(buf), &len) == 0, "build_json ok");
    CHECK(strstr(buf, "\"format_version\": 1") != NULL, "json format_version 1");
    CHECK(strstr(buf, "\"$schema\": \"urn:fuckpv:schema:settings_graphics:v1\"") != NULL,
          "json schema");
    CHECK(strstr(buf, "\"preset\": \"custom\"") != NULL &&
              strstr(buf, "\"base_preset\": \"high\"") != NULL,
          "json preset names");
    CHECK(strstr(buf, "\"internal_scale_pct\": 45") != NULL, "json scale");
    CHECK(strstr(buf, "\"visibility_contrast_strength\": 1.200") != NULL, "json vis contrast");
    CHECK(strstr(buf, "\"window_mode\": \"fullscreen\"") != NULL, "json window mode");
    CHECK(strstr(buf, "\"resolution\": \"1920x1080\"") != NULL, "json resolution");
    CHECK(strstr(buf, "\"camera_profile\": 3") != NULL, "json camera");
    CHECK(strstr(buf, "\"quality\": \"high\"") != NULL, "T-240: json quality always high");
    CHECK(strstr(buf, "\"fx_noise_pct\": 300") != NULL &&
              strstr(buf, "\"fx_snow_pct\": 275") != NULL &&
              strstr(buf, "\"fx_motion_blur_pct\": 100") != NULL &&
              strstr(buf, "\"fx_rolling_shut_pct\": 100") != NULL &&
              strstr(buf, "\"fx_lens_vignette_pct\": 250") != NULL &&
              strstr(buf, "\"fx_vignette_pct\": 100") != NULL,
          "T-242: json includes all 15 fx_pct fields incl. both vignettes");

    memset(&out, 0, sizeof(out));
    err[0] = '\0';
    CHECK(app_graphics_parse_json(buf, &out, err, sizeof(err)) == 0, "parse own json ok");
    CHECK(out.preset == s.preset && out.base_preset == s.base_preset, "roundtrip preset");
    CHECK(preset_fields_eq(&out, &s), "roundtrip preset fields");
    CHECK(out.resolution_idx == 2u && out.window_mode == 2u && out.vsync == 0u,
          "roundtrip independent");
    CHECK(out.fx_pct[UI_GFX_FX_NOISE_IDX] == 300u && out.fx_pct[UI_GFX_FX_SNOW_IDX] == 275u &&
              out.fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] == 250u &&
              out.fx_pct[UI_GFX_FX_VIGNETTE_IDX] == 100u,
          "T-242: roundtrip fx_pct 300/275 and split vignettes 100/250");

    /* Missing fields get preset values; independent defaults. */
    err[0] = '\0';
    CHECK(app_graphics_parse_json(
              "{\"format_version\":1,\"preset\":\"quality\",\"settings\":{\"window_mode\":"
              "\"borderless\"}}",
              &out, err, sizeof(err)) == 0,
          "parse partial ok");
    memset(&ref, 0, sizeof(ref));
    (void)ui_gfx_preset_values(3u, &ref);
    CHECK(out.preset == 3u && out.base_preset == 3u && out.internal_scale_pct == 40u &&
              out.quality == 2u && out.vis_mode == UI_GFX_VIS_CONTRAST_PRESHARP,
          "missing fields from preset quality (legacy quality -> high)");
    CHECK(out.window_mode == 1u && out.resolution_idx == 0u && out.vsync == 1u,
          "missing independent fields -> defaults");
    CHECK(preset_fields_eq(&out, &ref), "partial equals preset fields");

    /* Unknown fields ignored. */
    CHECK(app_graphics_parse_json(
              "{\"format_version\":1,\"preset\":\"balanced\",\"unknown\":123,"
              "\"settings\":{\"future_field\":{\"x\":[1,2,3]},\"internal_scale_pct\":35,"
              "\"hud\":true,\"osd\":true,\"osd_mode\":\"readable\",\"hud_scale_pct\":100,"
              "\"osd_alpha_pct\":80,\"camera_profile\":0,\"visibility_mode\":"
              "\"contrast_presharp\",\"visibility_contrast_strength\":1.5,"
              "\"visibility_presharp_strength\":1.0,\"quality\":\"medium\","
              "\"post_enabled\":true,\"post_optics\":true,\"post_vtx\":true,"
              "\"post_grade\":true,\"fx_agc\":true,\"fx_crt\":false,\"fx_vignette\":true,"
              "\"fx_dither\":true,\"fx_saturation\":true,\"fx_ca\":false}}",
              &out, err, sizeof(err)) == 0,
          "parse unknown fields ignored");
    CHECK(out.preset == 2u && out.base_preset == 2u, "unknown ignored -> balanced");

    /* Declared preset but values differ -> custom, base preserved. */
    err[0] = '\0';
    CHECK(app_graphics_parse_json("{\"format_version\":1,\"preset\":\"balanced\",\"settings\":{"
                                  "\"internal_scale_pct\":50}}",
                                  &out, err, sizeof(err)) == 0,
          "parse mismatch ok");
    CHECK(out.preset == UI_GFX_PRESET_CUSTOM && out.base_preset == 2u &&
              out.internal_scale_pct == 50u && out.post_effects == 93u,
          "preset != custom with mismatch -> custom base balanced");

    /* Clamps on parse. */
    CHECK(app_graphics_parse_json(
              "{\"format_version\":1,\"preset\":\"performance\",\"settings\":{"
              "\"internal_scale_pct\":500,\"visibility_contrast_strength\":5,"
              "\"visibility_presharp_strength\":-2,\"hud_scale_pct\":1,\"osd_alpha_pct\":200,"
              "\"window_mode\":\"bogus\",\"quality\":\"bogus\",\"resolution\":\"999x999\"}}",
              &out, err, sizeof(err)) == 0,
          "parse clamp values ok");
    CHECK(out.internal_scale_pct == 200u && floats_eq(out.vis_contrast, 2.0f) &&
              floats_eq(out.vis_presharp, 0.0f),
          "parse clamps scale/strengths");
    CHECK(out.hud_scale_pct == 75u && out.osd_alpha_pct == 100u, "parse clamps hud/alpha");
    CHECK(out.window_mode == 0u && out.quality == 2u && out.resolution_idx == 0u,
          "invalid enums keep preset/default (quality fixed high)");
    /* T-241: JSON fx_pct clamp 0..300 (300 сохраняется, >300 -> 300). */
    CHECK(app_graphics_parse_json(
              "{\"format_version\":1,\"preset\":\"performance\",\"settings\":{"
              "\"fx_noise_pct\":300,\"fx_snow_pct\":999,\"fx_dirt_pct\":-5}}",
              &out, err, sizeof(err)) == 0,
          "T-241: parse fx_pct 300/999/-5 ok");
    CHECK(out.fx_pct[UI_GFX_FX_NOISE_IDX] == 300u && out.fx_pct[UI_GFX_FX_SNOW_IDX] == 300u &&
              out.fx_pct[UI_GFX_FX_DIRT_IDX] == 0u,
          "T-241: parse clamps fx_pct to 300/0");

    /* T-122: 1366x768 — поддерживаемый индекс 4; парсинг/сериализация/кламп. */
    ui_gfx_defaults(&s);
    s.resolution_idx = 4u;
    CHECK(app_graphics_build_json(&s, buf, sizeof(buf), &len) == 0,
          "T-122: build json 1366x768");
    CHECK(strstr(buf, "\"resolution\": \"1366x768\"") != NULL, "T-122: json resolution 1366x768");
    CHECK(strstr(buf, "\"resolution_idx\": 4") != NULL, "T-122: json resolution_idx 4");
    CHECK(app_graphics_parse_json(buf, &out, err, sizeof(err)) == 0,
          "T-122: parse json 1366x768");
    CHECK(out.resolution_idx == 4u, "T-122: roundtrip 1366x768 idx 4");
    CHECK(app_graphics_parse_json("{\"format_version\":1,\"preset\":\"performance\",\"settings\":{"
                                  "\"resolution_idx\":5}}",
                                  &out, err, sizeof(err)) == 0 &&
              out.resolution_idx == 4u,
          "T-122: parse resolution_idx clamps to 4 (1366x768)");
    CHECK(app_graphics_parse_json("{\"format_version\":1,\"preset\":\"performance\",\"settings\":{"
                                  "\"resolution\":\"1366x768\"}}",
                                  &out, err, sizeof(err)) == 0 &&
              out.resolution_idx == 4u,
          "T-122: parse resolution string 1366x768 -> idx 4");

    /* Broken JSON / version / preset. */
    CHECK(app_graphics_parse_json("{not a settings json", &out, err, sizeof(err)) < 0,
          "broken JSON rejected");
    CHECK(app_graphics_parse_json("{\"format_version\":2,\"preset\":\"performance\"}", &out, err,
                                  sizeof(err)) < 0,
          "unsupported format_version rejected");
    CHECK(app_graphics_parse_json("{\"format_version\":1,\"preset\":\"bogus\"}", &out, err,
                                  sizeof(err)) < 0,
          "invalid preset enum rejected");
}

static void test_files_and_migration(void) {
    const char *gfx = "t114_test_settings_graphics.json";
    const char *ui = "t114_test_settings_ui.json";
    ui_gfx_settings s, out;
    char err[160];
    char warn[256];
    char *txt;
    int migrated = 0;
    int first_run = 0;
    int rc;

    remove(gfx);
    remove(ui);

    /* Missing file -> defaults in memory, warning, NOT written. */
    ui_gfx_defaults(&s);
    warn[0] = '\0';
    rc = app_graphics_load_file(&out, gfx, ui, &migrated, &first_run, warn, sizeof(warn));
    CHECK(rc == 0 && first_run == 1 && migrated == 0, "missing file -> defaults/first_run");
    CHECK(out.preset == 0u && out.internal_scale_pct == 25u, "missing file -> Performance");
    CHECK(!file_exists(gfx), "missing file is not auto-created");
    CHECK(strstr(warn, "missing") != NULL, "missing file warning");

    /* Save + load roundtrip. */
    ui_gfx_defaults(&s);
    (void)ui_gfx_select_preset(&s, 2u);
    s.resolution_idx = 1u;
    s.window_mode = 1u;
    s.vsync = 0u;
    s.hud = 0u; /* T-176: HUD в полёте хранится в settings_graphics.json */
    CHECK(app_graphics_save_file(&s, gfx, err, sizeof(err)) == 0, "save_file ok");
    CHECK(file_exists(gfx), "gfx file created");
    migrated = 0;
    first_run = 0;
    rc = app_graphics_load_file(&out, gfx, ui, &migrated, &first_run, warn, sizeof(warn));
    CHECK(rc == 1 && migrated == 0 && first_run == 0, "load_file existing ok");
    CHECK(out.preset == 2u && out.internal_scale_pct == 35u && out.resolution_idx == 1u &&
              out.window_mode == 1u && out.vsync == 0u && out.hud == 0u,
          "load_file roundtrip values (including T-176 HUD)");
    remove(gfx);

    /* Corrupt file -> error/defaults, file NOT overwritten. */
    CHECK(write_text(gfx, "{broken json") == 0, "write corrupt gfx");
    ui_gfx_defaults(&s);
    warn[0] = '\0';
    rc = app_graphics_load_file(&out, gfx, ui, &migrated, &first_run, warn, sizeof(warn));
    CHECK(rc < 0 && out.preset == 0u && out.internal_scale_pct == 25u,
          "corrupt file -> defaults in memory");
    CHECK(strstr(warn, "defaults in memory") != NULL, "corrupt warning");
    txt = read_text(gfx, NULL);
    CHECK(txt && strcmp(txt, "{broken json") == 0, "corrupt file not overwritten");
    free(txt);
    remove(gfx);

    /* Migration from legacy settings_ui.json ("graphics" object + HUD/OSD). */
    CHECK(write_text(ui, "{\n"
                         "  \"format_version\": 1,\n"
                         "  \"lang\": \"en\",\n"
                         "  \"hud_scale_pct\": 125,\n"
                         "  \"osd_alpha_pct\": 85,\n"
                         "  \"graphics\": {\n"
                         "    \"resolution\": \"1920x1080\",\n"
                         "    \"resolution_idx\": 2,\n"
                         "    \"window_mode\": \"borderless\",\n"
                         "    \"quality\": \"high\",\n"
                         "    \"internal_scale_pct\": 125,\n"
                         "    \"vsync\": 0,\n"
                         "    \"hud\": 0,\n"
                         "    \"osd\": 0,\n"
                         "    \"osd_mode\": \"realistic\",\n"
                         "    \"scanlines\": 1,\n"
                         "    \"crt\": 1,\n"
                         "    \"camera_profile\": 2\n"
                         "  },\n"
                         "  \"drone\": {\"vtx_power_dbm\": 27, \"vtx_power_override\": 0}\n"
                         "}\n") == 0,
          "write legacy settings_ui");
    migrated = 0;
    first_run = 0;
    warn[0] = '\0';
    rc = app_graphics_load_file(&out, gfx, ui, &migrated, &first_run, warn, sizeof(warn));
    CHECK(rc == 1 && migrated == 1 && first_run == 0, "migration rc=1 migrated=1");
    CHECK(file_exists(gfx), "migration writes settings_graphics.json");
    CHECK(out.resolution_idx == 2u && out.window_mode == 1u && out.vsync == 0u,
          "migrated independent fields");
    CHECK(out.internal_scale_pct == 125u && out.quality == 2u, "migrated scale/quality");
    CHECK((out.post_effects & UI_GFX_POST_FX_CRT) != 0u, "migrated scanlines/crt -> CRT bit");
    CHECK(out.hud == 0u && out.osd == 0u && out.osd_readable == 0u, "migrated HUD/OSD");
    CHECK(out.hud_scale_pct == 125u && out.osd_alpha_pct == 85u, "migrated HUD scale/OSD alpha");
    CHECK(out.camera_profile == 2u, "migrated camera profile");
    CHECK(out.vis_mode == UI_GFX_VIS_OFF, "legacy migration keeps visibility off");
    CHECK(out.preset == UI_GFX_PRESET_CUSTOM && out.base_preset == 0u, "migrated -> custom");
    /* Second load uses file (no repeated migration / no overwrite). */
    migrated = 0;
    rc = app_graphics_load_file(&out, gfx, ui, &migrated, &first_run, warn, sizeof(warn));
    CHECK(rc == 1 && migrated == 0, "second load from migrated file");
    remove(gfx);
    /* Legacy-free settings_ui -> no migration, no file created. */
    CHECK(write_text(ui, "{\"format_version\":1,\"lang\":\"ru\",\"a11y_flashes\":1}\n") == 0,
          "write new settings_ui");
    rc = app_graphics_load_file(&out, gfx, ui, &migrated, &first_run, warn, sizeof(warn));
    CHECK(rc == 0 && migrated == 0 && first_run == 1 && !file_exists(gfx),
          "no legacy fields -> defaults, no migration file");
    remove(ui);
}

static void test_gpu_detect(void) {
    CHECK(app_graphics_detect_gpu_tier("NVIDIA Corporation", "GeForce 9600 GT/PCIe/SSE2") ==
              UI_GPU_TIER_GT_9600,
          "detect GeForce 9600 GT");
    CHECK(app_graphics_detect_gpu_tier("NVIDIA Corporation", "GeForce 8600 GT/PCIe/SSE2") ==
              UI_GPU_TIER_WEAK,
          "detect GeForce 8600 GT weak");
    CHECK(app_graphics_detect_gpu_tier("Intel", "Intel(R) HD Graphics 4000") == UI_GPU_TIER_WEAK,
          "detect Intel HD 4000 weak");
    CHECK(app_graphics_detect_gpu_tier("NVIDIA Corporation", "NVIDIA GeForce RTX 3060/PCIe") ==
              UI_GPU_TIER_MODERN,
          "detect RTX 3060 modern");
    CHECK(app_graphics_detect_gpu_tier("AMD", "AMD Radeon RX 6600 XT") == UI_GPU_TIER_MODERN,
          "detect Radeon RX modern");
    CHECK(app_graphics_detect_gpu_tier("Mesa", "llvmpipe (LLVM 15.0.7, 256 bits)") ==
              UI_GPU_TIER_WEAK,
          "detect llvmpipe weak");
    CHECK(app_graphics_detect_gpu_tier("Foo", "Bar GPU") == UI_GPU_TIER_UNKNOWN,
          "unknown GPU tier");
    CHECK(strcmp(app_graphics_gpu_tier_name(UI_GPU_TIER_GT_9600), "geforce_9600_gt") == 0 &&
              strcmp(app_graphics_gpu_tier_name(UI_GPU_TIER_UNKNOWN), "unknown") == 0,
          "gpu tier names");
}

static void test_note_keys(void) {
    ui_gfx_settings s;
    const char *keys[8];
    int n;
    int i;
    int seen_first = 0, seen_custom = 0, seen_9600 = 0, seen_ssaa = 0;
    ui_gfx_defaults(&s);
    (void)ui_gfx_select_preset(&s, 6u); /* true (SSAA 1.25x) */
    n = ui_gfx_note_keys(&s, UI_GPU_TIER_GT_9600, 1, keys, 8);
    for (i = 0; i < n; i++) {
        if (strcmp(keys[i], "gfx.note_first_run") == 0)
            seen_first = 1;
        if (strcmp(keys[i], "gfx.warn_9600_ultra") == 0)
            seen_9600 = 1;
        if (strcmp(keys[i], "gfx.warn_ssaa") == 0)
            seen_ssaa = 1;
    }
    CHECK(seen_first && seen_9600 && seen_ssaa, "note keys first/9600-ultra/ssaa");
    s.internal_scale_pct = 130u;
    ui_gfx_normalize(&s);
    n = ui_gfx_note_keys(&s, UI_GPU_TIER_GT_9600, 0, keys, 8);
    for (i = 0; i < n; i++) {
        if (strcmp(keys[i], "gfx.note_custom") == 0)
            seen_custom = 1;
    }
    CHECK(seen_custom, "note keys custom");
    ui_gfx_defaults(&s);
    (void)ui_gfx_select_preset(&s, 6u);
    n = ui_gfx_note_keys(&s, UI_GPU_TIER_MODERN, 0, keys, 8);
    for (i = 0; i < n; i++) {
        CHECK(strcmp(keys[i], "gfx.warn_9600_ultra") != 0 && strcmp(keys[i], "gfx.warn_ssaa") != 0,
              "modern GPU: no 9600/ssaa warnings");
        CHECK(strcmp(keys[i], "gfx.warn_gpu_depends") == 0,
              "High/Ultra/True depends on GPU warning");
    }
    /* Performance on 9600 GT suggests borderless/fullscreen. */
    ui_gfx_defaults(&s);
    n = ui_gfx_note_keys(&s, UI_GPU_TIER_GT_9600, 0, keys, 8);
    {
        int seen_b = 0, seen_weak = 0;
        for (i = 0; i < n; i++) {
            if (strcmp(keys[i], "gfx.hint_borderless") == 0)
                seen_b = 1;
            if (strcmp(keys[i], "gfx.note_gpu_weak") == 0)
                seen_weak = 1;
        }
        CHECK(seen_b && seen_weak, "9600 Performance: borderless hint + weak GPU note");
    }
    /* Scale < 100 % with visibility off -> Custom + warning. */
    ui_gfx_defaults(&s);
    s.vis_mode = UI_GFX_VIS_OFF;
    ui_gfx_normalize(&s);
    n = ui_gfx_note_keys(&s, UI_GPU_TIER_GT_9600, 0, keys, 8);
    {
        int seen_b = 0, seen_vis = 0, seen_cust = 0;
        for (i = 0; i < n; i++) {
            if (strcmp(keys[i], "gfx.hint_borderless") == 0)
                seen_b = 1;
            if (strcmp(keys[i], "gfx.warn_vis_off") == 0)
                seen_vis = 1;
            if (strcmp(keys[i], "gfx.note_custom") == 0)
                seen_cust = 1;
        }
        CHECK(seen_vis && seen_cust && !seen_b, "custom vis off: warning + custom, no preset hint");
    }
}

/* T-159: FOV/tilt камеры — дефолты 110/30, сериализация, парсинг/кламп,
 * независимость от пресета, миграция существующих файлов. */
static void test_t159_camera_fov_tilt(void) {
    ui_gfx_settings d, s, out;
    char buf[8192];
    size_t len = 0u;
    char err[160];

    ui_gfx_defaults(&d);
    CHECK(d.camera_fov_deg == 110u && d.camera_tilt_deg == 30u, "T-159: defaults FOV 110/tilt 30");
    d.camera_fov_deg = 80u;
    d.camera_tilt_deg = 45u;
    CHECK(ui_gfx_select_preset(&d, 5u), "T-159: select preset");
    CHECK(d.camera_fov_deg == 80u && d.camera_tilt_deg == 45u,
          "T-159: preset keeps independent FOV/tilt");
    CHECK(ui_gfx_match_preset(&d) == 5u, "T-159: FOV/tilt do not change preset");
    d.camera_fov_deg = 10u;
    d.camera_tilt_deg = 90u;
    ui_gfx_clamp(&d);
    CHECK(d.camera_fov_deg == 60u && d.camera_tilt_deg == 60u, "T-159: clamp low FOV/high tilt");
    d.camera_fov_deg = 250u;
    d.camera_tilt_deg = 0u;
    ui_gfx_clamp(&d);
    CHECK(d.camera_fov_deg == 150u && d.camera_tilt_deg == 0u, "T-159: clamp high FOV/low tilt");

    ui_gfx_defaults(&s);
    s.camera_fov_deg = 123u;
    s.camera_tilt_deg = 41u;
    CHECK(app_graphics_build_json(&s, buf, sizeof(buf), &len) == 0, "T-159: build_json");
    CHECK(strstr(buf, "\"camera_fov_deg\": 123") != NULL, "T-159: json FOV");
    CHECK(strstr(buf, "\"camera_tilt_deg\": 41") != NULL, "T-159: json tilt");
    CHECK(app_graphics_parse_json(buf, &out, err, sizeof(err)) == 0, "T-159: parse json");
    CHECK(out.camera_fov_deg == 123u && out.camera_tilt_deg == 41u, "T-159: roundtrip FOV/tilt");
    /* Старый файл без полей -> дефолты 110/30. */
    CHECK(app_graphics_parse_json("{\"format_version\":1,\"preset\":\"performance\"}", &out, err,
                                  sizeof(err)) == 0,
          "T-159: parse legacy without FOV/tilt");
    CHECK(out.camera_fov_deg == 110u && out.camera_tilt_deg == 30u,
          "T-159: missing FOV/tilt -> defaults 110/30");
    /* Клампы при парсинге. */
    CHECK(app_graphics_parse_json("{\"format_version\":1,\"preset\":\"performance\",\"settings\":{"
                                  "\"camera_fov_deg\":999,\"camera_tilt_deg\":-5}}",
                                  &out, err, sizeof(err)) == 0,
          "T-159: parse out-of-range FOV/tilt");
    CHECK(out.camera_fov_deg == 150u && out.camera_tilt_deg == 0u,
          "T-159: parse clamps FOV 150 / tilt 0");
}

/* T-169: окно/разрешение — независимые от пресета параметры немедленного
 * применения; проверяем их отвязку от пресетов и маппинг в окно. */
static void test_t169_window_params_independent_of_presets(void) {
    ui_gfx_settings d, s;
    int w = 0, h = 0, mode = -1;
    int i;

    ui_gfx_defaults(&d);
    d.resolution_idx = 2u; /* 1920x1080 */
    d.window_mode = 1u;    /* borderless */
    for (i = 0; i < 7; i++) {
        s = d;
        CHECK(ui_gfx_select_preset(&s, (uint8_t)i), "T-169: select preset");
        CHECK(s.resolution_idx == 2u && s.window_mode == 1u,
              "T-169: preset keeps window/resolution");
        CHECK(app_graphics_window_params(&s, &w, &h, &mode) == 0 && w == 1920 && h == 1080 &&
                  mode == 1,
              "T-169: window params from independent fields");
    }
    /* Window/res changes do not change preset or Custom logic. */
    s = d;
    (void)ui_gfx_select_preset(&s, 1u);
    CHECK(s.preset == 1u && ui_gfx_match_preset(&s) == 1u, "T-169: competitive baseline");
    s.resolution_idx = 3u;
    s.window_mode = 2u;
    ui_gfx_normalize(&s);
    CHECK(s.preset == 1u && s.base_preset == 1u, "T-169: window/res do not make Custom");
    CHECK(app_graphics_window_params(&s, &w, &h, &mode) == 0 && w == 2560 && h == 1440 &&
              mode == 2,
          "T-169: fullscreen 2560x1440 params");
    s.internal_scale_pct = 55u;
    ui_gfx_normalize(&s);
    CHECK(s.preset == UI_GFX_PRESET_CUSTOM && s.base_preset == 1u,
          "T-169: preset field edit makes Custom");
    s.resolution_idx = 0u;
    s.window_mode = 0u;
    ui_gfx_normalize(&s);
    CHECK(s.preset == UI_GFX_PRESET_CUSTOM && s.base_preset == 1u &&
              app_graphics_window_params(&s, &w, &h, &mode) == 0 && w == 1280 && h == 720 &&
                  mode == 0,
          "T-169: window/res edit keeps Custom; params updated");
    /* T-122: 1366x768 — поддерживаемый индекс 4, окно/настройки его принимают. */
    s.resolution_idx = 4u;
    s.window_mode = 0u;
    ui_gfx_normalize(&s);
    CHECK(app_graphics_window_params(&s, &w, &h, &mode) == 0 && w == 1366 && h == 768 &&
              mode == 0,
          "T-122: window params 1366x768");
    CHECK(app_graphics_window_params(NULL, &w, &h, &mode) != 0,
          "T-169: null settings rejected");
}

/* T-240/T-242: постобработка — 17 настроек-эффектов (оптика 3 + VTX 11 +
 * грейд 2 + rolling shutter 1; проходы в счётчик мастера не входят);
 * канонизация master, производные биты проходов (x > 0), численные силы
 * 0..300 %, roundtrip settings_graphics.json, фиксированный legacy quality=high,
 * совместимость старых bool fx_* и раздельных виньеток (fx_vignette_pct ↔
 * fx_lens_vignette_pct). */
static void test_t171_post_helpers_and_json(void) {
    ui_gfx_settings s, out;
    char buf[8192];
    size_t len = 0u;
    char err[160];
    uint8_t i;

    ui_gfx_defaults(&s);
    CHECK(UI_GFX_POST_TOTAL == 18u, "T-243: post toggle total N=18");
    CHECK(ui_gfx_post_count(&s) == 3u && ui_gfx_post_master_state(&s) == UI_GFX_POST_MASTER_PARTIAL,
          "T-243: Performance defaults = [3/18]");
    ui_gfx_post_set_all(&s, 1);
    CHECK(ui_gfx_post_count(&s) == 18u && ui_gfx_post_master_state(&s) == UI_GFX_POST_MASTER_ON &&
              s.post_enabled == 1u && s.post_passes == UI_GFX_POST_PASS_ALL &&
              s.post_effects == UI_GFX_POST_FX_ALL,
          "T-243: set_all ON enables all 18 and derives all passes");
    for (i = 0u; i < UI_GFX_POST_TOTAL; i++) {
        CHECK(ui_gfx_post_item_get(&s, i) == 1, "T-243: all 18 items on");
        CHECK(ui_gfx_post_item_key(i)[0] != '\0', "T-242: item title key");
    }
    for (i = 0u; i < UI_GFX_FX_PCT_COUNT; i++)
        CHECK(s.fx_pct[i] == 100u, "T-242: set_all ON sets pct 100");
    CHECK(ui_gfx_post_item_numeric(8u) && ui_gfx_post_item_pct(&s, 8u) == 100u &&
              !ui_gfx_post_item_numeric(0u) && !ui_gfx_post_item_numeric(16u) && !ui_gfx_post_item_numeric(17u),
          "T-242: numeric/bool item classification (crt/dither bool)");
    ui_gfx_post_set_all(&s, 0);
    ui_gfx_clamp(&s);
    CHECK(ui_gfx_post_count(&s) == 0u && ui_gfx_post_master_state(&s) == UI_GFX_POST_MASTER_OFF &&
              s.post_enabled == 0u && s.post_passes == 0u && s.post_effects == 0u,
          "T-243: set_all OFF disables all 18 and clears masks");
    for (i = 0u; i < UI_GFX_FX_PCT_COUNT; i++)
        CHECK(s.fx_pct[i] == 0u, "T-242: set_all OFF clears pct");

    /* Канонизация: post_enabled=false обнуляет биты/силы; enabled=true с
     * нулевыми масками и силами эффективно ВЫКЛ/NO_POST. */
    s.post_enabled = 0u;
    s.post_passes = (uint8_t)UI_GFX_POST_PASS_ALL;
    s.post_effects = (uint8_t)UI_GFX_POST_FX_ALL;
    for (i = 0u; i < UI_GFX_FX_PCT_COUNT; i++)
        s.fx_pct[i] = 100u;
    ui_gfx_clamp(&s);
    CHECK(s.post_enabled == 0u && s.post_passes == 0u && s.post_effects == 0u &&
              ui_gfx_post_count(&s) == 0u && s.fx_pct[0] == 0u,
          "T-242: clamp canonicalizes master OFF -> masks/pct 0");
    s.post_enabled = 1u;
    s.post_passes = 0u;
    s.post_effects = 0u;
    for (i = 0u; i < UI_GFX_FX_PCT_COUNT; i++)
        s.fx_pct[i] = 0u;
    ui_gfx_clamp(&s);
    CHECK(s.post_enabled == 0u && ui_gfx_post_count(&s) == 0u,
          "T-242: clamp canonicalizes enabled with 0 effects -> OFF");

    /* Включение любого индивидуального (bool и числового) делает общий
     * активным и включает производный проход своей группы. */
    ui_gfx_post_set_all(&s, 0);
    ui_gfx_clamp(&s);
    ui_gfx_post_item_toggle(&s, 16u); /* crt (bool, грейд) */
    CHECK(s.post_enabled == 1u && ui_gfx_post_count(&s) == 1u &&
              ui_gfx_post_master_state(&s) == UI_GFX_POST_MASTER_PARTIAL && s.quality == 2u &&
              s.post_passes == UI_GFX_POST_PASS_GRADE,
          "T-242: individual CRT toggle activates master, [1/17], derived grade pass");
    ui_gfx_normalize(&s);
    CHECK(s.preset == UI_GFX_PRESET_CUSTOM, "T-242: post edit -> Custom");
    ui_gfx_post_item_toggle(&s, 16u);
    CHECK(s.post_enabled == 0u && s.post_passes == 0u && s.post_effects == 0u,
          "T-242: last individual off -> master OFF/NO_POST");
    /* Числовой эффект: toggle -> 100 %, повторный -> ВЫКЛ; pct_set(0) выкл. */
    ui_gfx_post_item_toggle(&s, 8u); /* noise (VTX) */
    CHECK(s.post_enabled == 1u && ui_gfx_post_item_pct(&s, 8u) == 100u &&
              s.fx_pct[UI_GFX_FX_NOISE_IDX] == 100u && ui_gfx_post_count(&s) == 1u &&
              s.post_passes == UI_GFX_POST_PASS_VTX,
          "T-242: numeric noise toggle -> 100% ON, derived VTX pass");
    ui_gfx_post_item_pct_set(&s, 8u, 175u);
    CHECK(ui_gfx_post_item_pct(&s, 8u) == 175u, "T-242: numeric pct set 175");
    ui_gfx_post_item_toggle(&s, 8u);
    CHECK(s.fx_pct[UI_GFX_FX_NOISE_IDX] == 0u && s.post_enabled == 0u &&
              s.post_passes == 0u,
          "T-242: numeric noise toggle -> OFF, pass cleared");
    /* T-242: бит VIGNETTE включает обе виньетки при нуле; выключение одной
     * оставляет другую и её группу. */
    ui_gfx_post_set_all(&s, 0);
    s.post_enabled = 1u;
    s.post_effects = (uint8_t)UI_GFX_POST_FX_VIGNETTE;
    ui_gfx_clamp(&s);
    CHECK(s.fx_pct[UI_GFX_FX_VIGNETTE_IDX] == 100u &&
              s.fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] == 100u &&
              s.post_passes == (UI_GFX_POST_PASS_OPTICS | UI_GFX_POST_PASS_VTX),
          "T-242: legacy VIGNETTE bit -> both vignettes 100, both passes derived");
    ui_gfx_post_item_pct_set(&s, 1u, 0u); /* lens vignette off */
    CHECK(s.fx_pct[UI_GFX_FX_VIGNETTE_IDX] == 100u &&
              s.post_passes == UI_GFX_POST_PASS_VTX &&
              (s.post_effects & UI_GFX_POST_FX_VIGNETTE) != 0u,
          "T-242: lens vignette off keeps analog VTX vignette bit/pass");

    /* JSON roundtrip: частичное [3/17] (линзовая виньетка + CA — оптика;
     * шум 50 % — VTX), проходы производные optics+vtx. */
    ui_gfx_defaults(&s);
    ui_gfx_post_set_all(&s, 0);
    ui_gfx_post_item_toggle(&s, 1u); /* lens vignette */
    ui_gfx_post_item_toggle(&s, 2u); /* ca */
    ui_gfx_post_item_pct_set(&s, 8u, 50u); /* noise */
    ui_gfx_normalize(&s);
    CHECK(ui_gfx_post_count(&s) == 3u && s.post_enabled == 1u && s.fx_profile_distortion == 0u &&
              s.fx_pct[UI_GFX_FX_CA_IDX] == 100u &&
              s.fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] == 100u &&
              s.fx_pct[UI_GFX_FX_NOISE_IDX] == 50u &&
              s.post_passes == (UI_GFX_POST_PASS_OPTICS | UI_GFX_POST_PASS_VTX) &&
              s.post_effects == (UI_GFX_POST_FX_VIGNETTE | UI_GFX_POST_FX_CA),
          "T-243: partial [3/18] setup with derived passes");
    CHECK(app_graphics_build_json(&s, buf, sizeof(buf), &len) == 0, "T-242: build json");
    CHECK(strstr(buf, "\"post_enabled\": true") != NULL, "T-242: json post_enabled true");
    CHECK(strstr(buf, "\"post_optics\": true") != NULL &&
              strstr(buf, "\"post_vtx\": true") != NULL &&
              strstr(buf, "\"post_grade\": false") != NULL &&
              strstr(buf, "\"fx_agc\": false") != NULL && strstr(buf, "\"fx_profile_distortion\": false") != NULL && strstr(buf, "\"fx_ca\": true") != NULL &&
              strstr(buf, "\"fx_vignette\": true") != NULL &&
              strstr(buf, "\"fx_ca_pct\": 100") != NULL &&
              strstr(buf, "\"fx_lens_vignette_pct\": 100") != NULL &&
              strstr(buf, "\"fx_vignette_pct\": 0") != NULL &&
              strstr(buf, "\"fx_noise_pct\": 50") != NULL &&
              strstr(buf, "\"quality\": \"high\"") != NULL,
          "T-243: json individual fields + profile + both vignettes pct + high quality");
    memset(&out, 0, sizeof(out));
    err[0] = '\0';
    CHECK(app_graphics_parse_json(buf, &out, err, sizeof(err)) == 0, "T-242: parse json");
    CHECK(out.post_enabled == 1u &&
              out.post_passes == (UI_GFX_POST_PASS_OPTICS | UI_GFX_POST_PASS_VTX) &&
              out.post_effects == (UI_GFX_POST_FX_VIGNETTE | UI_GFX_POST_FX_CA) &&
              out.fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] == 100u &&
              out.fx_pct[UI_GFX_FX_NOISE_IDX] == 50u && ui_gfx_post_count(&out) == 3u && out.fx_profile_distortion == 0u &&
              out.quality == 2u,
          "T-243: json roundtrip preserves partial [3/18] and fixed high");
    CHECK(preset_fields_eq(&out, &s), "T-242: roundtrip preset fields equal");

    /* JSON: post_enabled=false с включёнными элементами -> эффективно 0/17. */
    CHECK(app_graphics_parse_json(
              "{\"format_version\":1,\"preset\":\"custom\",\"base_preset\":\"performance\","
              "\"settings\":{\"post_enabled\":false,\"post_optics\":true,\"fx_crt\":true}}",
              &out, err, sizeof(err)) == 0,
          "T-242: parse master-off json");
    CHECK(out.post_enabled == 0u && out.post_passes == 0u && out.post_effects == 0u &&
              ui_gfx_post_count(&out) == 0u && out.fx_pct[UI_GFX_FX_NOISE_IDX] == 0u,
          "T-243: master-off json canonicalized to 0/18");

    /* Совместимость старых JSON: quality low/medium игнорируется (high);
     * старые bool fx_* без *_pct задают 0/100; новые *_pct имеют приоритет;
     * старый fx_vignette без fx_lens_vignette_pct зеркалит обе виньетки 100. */
    CHECK(app_graphics_parse_json(
              "{\"format_version\":1,\"preset\":\"competitive\",\"settings\":{"
              "\"quality\":\"low\",\"fx_agc\":false,\"fx_vignette\":true,"
              "\"fx_saturation\":false,\"fx_ca\":false,\"fx_noise_pct\":999,"
              "\"fx_snow_pct\":-5,\"fx_rolling_shut_pct\":150}}",
              &out, err, sizeof(err)) == 0,
          "T-242: parse legacy bool + new pct json");
    CHECK(out.quality == 2u, "T-242: old quality low -> fixed high");
    CHECK(out.fx_pct[UI_GFX_FX_AGC_IDX] == 0u && out.fx_pct[UI_GFX_FX_VIGNETTE_IDX] == 100u &&
              out.fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] == 100u &&
              out.fx_pct[UI_GFX_FX_SATURATION_IDX] == 0u && out.fx_pct[UI_GFX_FX_CA_IDX] == 0u,
          "T-242: legacy bool fx_* -> pct 0/100, bool fx_vignette -> both vignettes 100");
    CHECK(out.fx_pct[UI_GFX_FX_NOISE_IDX] == 300u && out.fx_pct[UI_GFX_FX_SNOW_IDX] == 0u &&
              out.fx_pct[UI_GFX_FX_ROLLING_SHUT_IDX] == 150u,
          "T-241: new pct fields parsed/clamped 0..300");
    CHECK((out.post_effects & UI_GFX_POST_FX_AGC) == 0u &&
              (out.post_effects & UI_GFX_POST_FX_VIGNETTE) != 0u,
          "T-242: legacy effect bits mirror pct");
    /* T-242: legacy fx_vignette_pct без fx_lens_vignette_pct -> новая
     * линзовая виньетка зеркалит старое значение. */
    CHECK(app_graphics_parse_json(
              "{\"format_version\":1,\"preset\":\"performance\",\"settings\":{"
              "\"fx_vignette_pct\":175}}",
              &out, err, sizeof(err)) == 0,
          "T-242: parse legacy fx_vignette_pct only");
    CHECK(out.fx_pct[UI_GFX_FX_VIGNETTE_IDX] == 175u &&
              out.fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] == 175u &&
              out.post_passes == (UI_GFX_POST_PASS_OPTICS | UI_GFX_POST_PASS_VTX),
          "T-242: legacy fx_vignette_pct mirrors to lens vignette, both passes on");
    /* Новый JSON: оба поля явно и независимо. */
    CHECK(app_graphics_parse_json(
              "{\"format_version\":1,\"preset\":\"performance\",\"settings\":{"
              "\"fx_vignette_pct\":120,\"fx_lens_vignette_pct\":250}}",
              &out, err, sizeof(err)) == 0,
          "T-242: parse both vignette pct fields");
    CHECK(out.fx_pct[UI_GFX_FX_VIGNETTE_IDX] == 120u &&
              out.fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] == 250u,
          "T-242: explicit split vignettes parsed independently");
    /* Только новая линзовая виньетка (без старой и bool) — не зеркалится. */
    CHECK(app_graphics_parse_json(
              "{\"format_version\":1,\"preset\":\"performance\",\"settings\":{"
              "\"fx_lens_vignette_pct\":300}}",
              &out, err, sizeof(err)) == 0,
          "T-242: parse lens vignette only");
    CHECK(out.fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] == 300u &&
              out.fx_pct[UI_GFX_FX_VIGNETTE_IDX] == 0u &&
              out.post_passes == UI_GFX_POST_PASS_OPTICS &&
              (out.post_effects & UI_GFX_POST_FX_VIGNETTE) != 0u,
          "T-242: lens vignette only -> optical pass, VIGNETTE bit set");
    CHECK(app_graphics_parse_json(
              "{\"format_version\":1,\"preset\":\"performance\",\"settings\":{"
              "\"fx_agc\":false,\"fx_agc_pct\":75}}",
              &out, err, sizeof(err)) == 0 &&
              out.fx_pct[UI_GFX_FX_AGC_IDX] == 75u &&
              (out.post_effects & UI_GFX_POST_FX_AGC) != 0u,
          "T-242: explicit *_pct takes priority over legacy bool");
}

/* T-252: прицел-крестик — независимое поле settings_graphics.json. */
static void test_t252_crosshair_json(void) {
    ui_gfx_settings s, out, norm;
    char json[8192];
    char err[160];
    size_t jl = 0u;

    ui_gfx_defaults(&s);
    CHECK(s.crosshair_mode == UI_GFX_CROSSHAIR_OFF, "T-252: crosshair default OFF");
    s.crosshair_mode = UI_GFX_CROSSHAIR_INVERT;
    CHECK(app_graphics_build_json(&s, json, sizeof(json), &jl) == 0 &&
              strstr(json, "\"crosshair\": \"invert\"") != NULL,
          "T-252: JSON writes crosshair invert");
    memset(&out, 0, sizeof(out));
    CHECK(app_graphics_parse_json(json, &out, err, sizeof(err)) == 0 &&
              out.crosshair_mode == UI_GFX_CROSSHAIR_INVERT,
          "T-252: JSON roundtrip invert");
    CHECK(app_graphics_parse_json(
              "{\"format_version\":1,\"preset\":\"performance\",\"settings\":{\"crosshair\":\"ui\"}}",
              &out, err, sizeof(err)) == 0 &&
              out.crosshair_mode == UI_GFX_CROSSHAIR_UI,
          "T-252: parse crosshair ui string");
    CHECK(app_graphics_parse_json(
              "{\"format_version\":1,\"preset\":\"performance\",\"settings\":{\"crosshair_mode\":2}}",
              &out, err, sizeof(err)) == 0 &&
              out.crosshair_mode == UI_GFX_CROSSHAIR_INVERT,
          "T-252: parse crosshair_mode int");
    CHECK(app_graphics_parse_json(
              "{\"format_version\":1,\"preset\":\"performance\",\"settings\":{\"crosshair\":\"invert\"}}",
              &out, err, sizeof(err)) == 0 &&
              out.crosshair_mode == UI_GFX_CROSSHAIR_INVERT,
          "T-252: parse settings.crosshair");
    /* Отсутствие поля в старом JSON -> OFF; значение не входит в пресет. */
    CHECK(app_graphics_parse_json("{\"format_version\":1,\"preset\":\"high\"}",
                                  &out, err, sizeof(err)) == 0 &&
              out.crosshair_mode == UI_GFX_CROSSHAIR_OFF && out.preset == 4u,
          "T-252: old JSON without crosshair -> OFF");
    s.crosshair_mode = UI_GFX_CROSSHAIR_UI;
    CHECK(ui_gfx_select_preset(&s, 2u) && s.crosshair_mode == UI_GFX_CROSSHAIR_UI &&
              s.preset == 2u,
          "T-252: preset selection preserves crosshair");
    norm = s;
    ui_gfx_normalize(&norm);
    CHECK(norm.preset == 2u && norm.base_preset == 2u,
          "T-252: crosshair does not make preset Custom");
    s.crosshair_mode = 7u;
    ui_gfx_clamp(&s);
    CHECK(s.crosshair_mode == (uint8_t)(7u % UI_GFX_CROSSHAIR_COUNT),
          "T-252: crosshair clamp modulo count");
}

int main(void) {
    test_t171_post_helpers_and_json();
    test_defaults_and_presets();
    test_t169_window_params_independent_of_presets();
    test_t159_camera_fov_tilt();
    test_custom_compare_and_reset();
    test_clamps();
    test_json_roundtrip_and_parse();
    test_files_and_migration();
    test_gpu_detect();
    test_note_keys();
    test_t252_crosshair_json();
    if (fails == 0) {
        printf("test_app_graphics: PASS (%d checks)\n", checks);
        return 0;
    }
    printf("test_app_graphics: FAIL (%d fails / %d checks)\n", fails, checks);
    return 1;
}
