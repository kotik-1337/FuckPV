/* test_web_runtime.c — T-231: unit-тесты браузерного storage-адаптера.
 *
 * Проверяет без браузера: сериализацию/разбор ui_settings, ui_gfx_settings и
 * HID-профиля (input_profile v1), roundtrip, повреждённые данные (дефолты
 * сохраняются, ключ не перезаписывается), ошибки IO/квоты и границы.
 */
#include "app_web_gfx.h"
#include "app_web_storage.h"
#include "app_rc_map.h"
#include "camera/camera_profiles.h"
#include "mt_web.h"
#include "platform_hid_internal.h"
#include "ui_gfx.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

static int g_checks;
static int g_fails;

static void check(int cond, const char *msg) {
    g_checks++;
    if (!cond) {
        g_fails++;
        fprintf(stderr, "FAIL: %s\n", msg);
    }
}

typedef struct {
    char ui[8192];
    char gfx[8192];
    char cal[8192];
    char audio[8192];
    char esc[24576];
    char drone[24576];
    int has_ui, has_gfx, has_cal, has_audio, has_esc, has_drone;
    int fail_get;
    int fail_set;
    int sets;
} mem_io;

static char *key_slot(mem_io *m, int *has, const char *key) {
    if (strcmp(key, APP_WEB_STORAGE_KEY_UI) == 0) {
        if (has) *has = m->has_ui;
        return m->ui;
    }
    if (strcmp(key, APP_WEB_STORAGE_KEY_GFX) == 0) {
        if (has) *has = m->has_gfx;
        return m->gfx;
    }
    if (strcmp(key, APP_WEB_STORAGE_KEY_CAL) == 0) {
        if (has) *has = m->has_cal;
        return m->cal;
    }
    if (strcmp(key, APP_WEB_STORAGE_KEY_AUDIO) == 0) {
        if (has) *has = m->has_audio;
        return m->audio;
    }
    if (strcmp(key, APP_WEB_STORAGE_KEY_ESC) == 0) {
        if (has) *has = m->has_esc;
        return m->esc;
    }
    if (strcmp(key, APP_WEB_STORAGE_KEY_DRONE_CONTROL) == 0) {
        if (has) *has = m->has_drone;
        return m->drone;
    }
    return NULL;
}

static int mem_get(void *user, const char *key, char *out, size_t cap) {
    mem_io *m = (mem_io *)user;
    int has = 0;
    char *slot;
    size_t len;
    if (m->fail_get)
        return -1;
    slot = key_slot(m, &has, key);
    if (!slot || !has)
        return 0;
    len = strlen(slot);
    if (len >= cap)
        len = cap - 1u;
    memcpy(out, slot, len);
    out[len] = '\0';
    return (int)len;
}

static int mem_set(void *user, const char *key, const char *data, size_t len) {
    mem_io *m = (mem_io *)user;
    int has = 0;
    char *slot;
    if (m->fail_set)
        return -1;
    slot = key_slot(m, &has, key);
    if (!slot)
        return -1;
    if (len >= 24576u)
        return -1;
    memcpy(slot, data, len);
    slot[len] = '\0';
    if (strcmp(key, APP_WEB_STORAGE_KEY_UI) == 0) m->has_ui = 1;
    else if (strcmp(key, APP_WEB_STORAGE_KEY_GFX) == 0) m->has_gfx = 1;
    else if (strcmp(key, APP_WEB_STORAGE_KEY_CAL) == 0) m->has_cal = 1;
    else if (strcmp(key, APP_WEB_STORAGE_KEY_AUDIO) == 0) m->has_audio = 1;
    else if (strcmp(key, APP_WEB_STORAGE_KEY_ESC) == 0) m->has_esc = 1;
    else if (strcmp(key, APP_WEB_STORAGE_KEY_DRONE_CONTROL) == 0) m->has_drone = 1;
    m->sets++;
    return 0;
}

static void test_defaults(void) {
    app_web_storage_state st;
    app_web_storage_init(&st);
    check(st.have_ui == 0 && st.have_gfx == 0 && st.have_hid == 0 && st.have_audio == 0 &&
              st.have_esc == 0,
          "init: дефолты без загруженных ключей");
    check(st.ui.struct_size == (uint32_t)sizeof(st.ui), "init: ui_settings валиден");
    check(st.gfx.quality <= 2u && st.gfx.internal_scale_pct >= 25u &&
          st.gfx.internal_scale_pct <= 200u, "init: graphics в допустимых диапазонах");
    check(st.audio.enabled == 1u && st.audio.master == 70u && st.audio.motors == 70u &&
          st.audio.props == 100u && st.audio.wind == 60u && st.audio.beeps == 80u &&
          st.audio.beep_profile == UI_AUDIO_BEEP_PROFILE_BLUEJAY &&
              st.audio.quality == UI_AUDIO_QUALITY_AUTO && st.audio.mute_unfocused == 1u &&
              st.audio.oversampling == UI_AUDIO_OVERSAMPLING_AUTO,
          "init: audio defaults (T-266: 10 fields, oversampling auto)");
    check(st.hid.channel_count > 0u && st.hid.channel_count <= HID_MAX_CHANNELS,
          "init: HID-профиль по умолчанию");
    check(st.esc.defaults.pwm_khz_variant == 48u && st.esc.defaults.direction == 1u &&
              st.esc.defaults.startup_power_min == 21u,
          "init: ESC defaults Bluejay v0.21");
}

static void test_roundtrip(void) {
    app_web_storage_state a, b;
    mem_io io;
    char err[160];
    int n;
    size_t len = 0u;
    char buf[16384];

    memset(&io, 0, sizeof(io));
    app_web_storage_init(&a);
    a.ui.lang = UI_LANG_EN;
    a.ui.units = 1u;
    a.ui.show_hints = 0u;
    a.ui.show_fps = 1u;
    a.ui.stick_mode = 2u;
    a.ui.deadzone_permille = 120u;
    a.ui.repeat_delay_ms = 300u;
    a.ui.repeat_rate_ms = 80u;
    a.gfx = a.gfx; /* keep */
    a.gfx.internal_scale_pct = 125u;
    a.gfx.quality = 2u;
    a.gfx.vsync = 0u;
    a.gfx.camera_fov_deg = 120u;
    a.gfx.osd = 0u;
    a.gfx.hud_scale_pct = 125u;
    a.audio.enabled = 0u;
    a.audio.master = 45u;
    a.audio.motors = 85u;
    a.audio.props = 65u;
    a.audio.wind = 35u;
    a.audio.beeps = 75u;
    a.audio.beep_profile = UI_AUDIO_BEEP_PROFILE_BLHELI_S;
    a.audio.quality = UI_AUDIO_QUALITY_HIGH;
    a.audio.mute_unfocused = 0u;
    a.audio.oversampling = UI_AUDIO_OVERSAMPLING_X8;
    a.esc.defaults.direction = 3u;
    a.esc.defaults.startup_power_min = 44u;
    strcpy(a.hid.name, "web-test");
    a.hid.channel_count = 8u;

    check(app_web_storage_ui_to_json(&a.ui, buf, sizeof(buf), &len) == 0 && len > 20u,
          "ui to_json");
    check(app_web_storage_save(&a, &(app_web_storage_io){ &io, mem_get, mem_set },
                               err, sizeof(err)) == 0,
          "save: 0");
    check(io.sets == 5, "save: пять ключей записаны");
    check(io.has_ui && io.has_gfx && io.has_cal && io.has_audio && io.has_esc,
          "save: все ключи присутствуют");
    check(strstr(io.audio, "\"format_version\": 1") != NULL &&
              strstr(io.audio, "\"master\": 45") != NULL &&
              strstr(io.audio, "\"motors\": 85") != NULL &&
              strstr(io.audio, "\"props\": 65") != NULL &&
              strstr(io.audio, "\"rotors\"") == NULL &&
              strstr(io.audio, "\"beep_profile\": \"blheli_s\"") != NULL &&
              strstr(io.audio, "\"oversampling\": \"x8\"") != NULL,
          "save: fuckpv.audio.v1 JSON/валидация (motors/props/oversampling, no rotors)");

    app_web_storage_init(&b);
    n = app_web_storage_load(&b, &(app_web_storage_io){ &io, mem_get, mem_set },
                             err, sizeof(err));
    check(n == 5, "load: пять ключей загружены");
    check(b.have_ui && b.have_gfx && b.have_hid && b.have_audio && b.have_esc,
          "load: флаги have_*");
    check(b.audio.enabled == 0u && b.audio.master == 45u && b.audio.motors == 85u &&
              b.audio.props == 65u && b.audio.wind == 35u && b.audio.beeps == 75u &&
              b.audio.beep_profile == UI_AUDIO_BEEP_PROFILE_BLHELI_S &&
              b.audio.quality == UI_AUDIO_QUALITY_HIGH && b.audio.mute_unfocused == 0u &&
              b.audio.oversampling == UI_AUDIO_OVERSAMPLING_X8,
          "load: audio roundtrip (motors/props/oversampling separate)");
    check(b.ui.lang == UI_LANG_EN && b.ui.units == 1u && b.ui.show_hints == 0u &&
          b.ui.show_fps == 1u && b.ui.stick_mode == 2u && b.ui.deadzone_permille == 120u &&
          b.ui.repeat_delay_ms == 300u && b.ui.repeat_rate_ms == 80u, "load: ui roundtrip");
    check(b.gfx.internal_scale_pct == 125u && b.gfx.quality == 2u && b.gfx.vsync == 0u &&
          b.gfx.camera_fov_deg == 120u && b.gfx.osd == 0u && b.gfx.hud_scale_pct == 125u,
          "load: graphics roundtrip");
    check(strcmp(b.hid.name, "web-test") == 0 && b.hid.channel_count == 8u,
          "load: калибровка/HID roundtrip");
    check(b.corrupt_ui == 0 && b.corrupt_gfx == 0 && b.corrupt_hid == 0 &&
              b.corrupt_audio == 0 && b.corrupt_esc == 0,
          "load: без corrupt");
    check(b.esc.defaults.direction == 3u && b.esc.defaults.startup_power_min == 44u,
          "load: esc roundtrip");

    /* T-250: layout_override и ARM-свитч сохраняются/читаются через localStorage-формат. */
    {
        app_web_storage_state c, d;
        mem_io io2;
        hid_report_layout lay;
        memset(&io2, 0, sizeof(io2));
        app_web_storage_init(&c);
        hid__default_layout(&lay);
        c.hid.layout = lay;
        c.hid.switch_count = 1;
        strcpy(c.hid.switches[0].name, "arm");
        c.hid.switches[0].source = 1u;
        c.hid.switches[0].index = 0u;
        c.hid.switches[0].positions = 2u;
        c.hid.switches[0].aux_channel = 0u;
        c.hid.switches[0].threshold_milli[0] = 0;
        c.hid.switches[0].threshold_milli[1] = 500;
        c.hid.failsafe_timeout_ms = 250u;
        check(app_web_storage_save(&c, &(app_web_storage_io){&io2, mem_get, mem_set}, err,
                                   sizeof(err)) == 0,
              "layout/switch save");
        check(strstr(io2.cal, "\"layout_override\"") != NULL &&
                  strstr(io2.cal, "\"switches\"") != NULL &&
                  strstr(io2.cal, "\"aux_channel\": 0") != NULL,
              "layout/switch JSON contains layout_override и ARM");
        app_web_storage_init(&d);
        check(app_web_storage_load(&d, &(app_web_storage_io){&io2, mem_get, mem_set}, err,
                                   sizeof(err)) == 5 &&
                  d.have_hid && d.corrupt_hid == 0 && d.hid.layout.axis_count == 8u &&
                  d.hid.switch_count == 1u && d.hid.switches[0].source == 1u &&
                  d.hid.switches[0].aux_channel == 0u,
              "layout/switch roundtrip (web-калибровка сохраняется)");
    }
}

static void test_corrupt(void) {
    app_web_storage_state a, b;
    mem_io io;
    char err[160];
    int n;

    memset(&io, 0, sizeof(io));
    app_web_storage_init(&a);
    a.ui.units = 1u;
    strcpy(io.ui, "{broken json");
    io.has_ui = 1;
    strcpy(io.gfx, "{\"format_version\": 999}");
    io.has_gfx = 1;
    strcpy(io.cal, "{\"format_version\": 1, \"profile\": 5}");
    io.has_cal = 1;
    strcpy(io.audio, "{\"format_version\": 1, \"audio\": {");
    io.has_audio = 1;
    strcpy(io.esc, "{\"format_version\": 1, \"defaults\": {");
    io.has_esc = 1;
    app_web_storage_init(&b);
    n = app_web_storage_load(&b, &(app_web_storage_io){ &io, mem_get, mem_set },
                             err, sizeof(err));
    check(n == 0, "corrupt: ничего не загружено");
    check(b.corrupt_ui == 1 && b.corrupt_gfx == 1 && b.corrupt_hid == 1 &&
              b.corrupt_audio == 1 && b.corrupt_esc == 1,
          "corrupt: флаги выставлены");
    check(b.have_esc == 0u && b.esc.defaults.direction == 1u &&
              b.esc.defaults.startup_power_min == 21u,
          "corrupt: esc остались дефолты");
    check(b.audio.enabled == 1u && b.audio.master == 70u && b.have_audio == 0u,
          "corrupt: audio остались дефолты");
    check(b.ui.units == 0u, "corrupt: ui остались дефолты");
    check(strcmp(io.ui, "{broken json") == 0 &&
          strcmp(io.gfx, "{\"format_version\": 999}") == 0,
          "corrupt: ключи не перезаписаны при загрузке");

    /* Повреждённый UI: out-of-range поля клампятся, а не ломают разбор. */
    {
        ui_settings s;
        char json[512];
        snprintf(json, sizeof(json),
                 "{\"format_version\":1,\"lang\":\"ru\",\"units\":5,"
                 "\"hud_scale_pct\":200,\"osd_alpha_pct\":250,\"stick_mode\":9,"
                 "\"repeat_delay_ms\":-5}");
        check(app_web_storage_ui_from_json(json, strlen(json), &s) == 0,
              "ui parse: валидный JSON");
        check(ui_settings_clamp(&s) == UI_OK, "ui parse: clamp");
        check(s.units == 0u || s.units == 1u, "ui parse: units клампится");
        check(s.stick_mode <= 3u, "ui parse: stick_mode клампится");
        check(s.hud_scale_pct == 75u || s.hud_scale_pct == 100u ||
              s.hud_scale_pct == 125u, "ui parse: hud_scale_pct клампится");
    }
}

static void test_io_errors(void) {
    app_web_storage_state a;
    mem_io io;
    char err[160];

    memset(&io, 0, sizeof(io));
    app_web_storage_init(&a);
    io.fail_get = 1;
    check(app_web_storage_load(&a, &(app_web_storage_io){ &io, mem_get, mem_set },
                               err, sizeof(err)) < 0 ||
          a.errors > 0u, "load: ошибка чтения учитывается");
    check(a.errors > 0u, "load: счётчик ошибок увеличен");

    memset(&io, 0, sizeof(io));
    io.fail_set = 1;
    check(app_web_storage_save(&a, &(app_web_storage_io){ &io, mem_get, mem_set },
                               err, sizeof(err)) < 0,
          "save: ошибка записи (квота) -> -1");
    check(a.saves == 0u && a.errors > 0u, "save: saves не растёт при ошибке");
    check(err[0] != '\0', "save: текст ошибки заполнен");
}

/* T-255: ключ fuckpv.audio.v1 — формат/валидация settings_audio.json,
 * независимость от fuckpv.ui/graphics/calibration.v1, битый ключ не
 * перезаписывается, отсутствие ключа -> дефолты. */
static void test_t255_audio_key(void) {
    app_web_storage_state a, b;
    mem_io io;
    char err[160];
    char ui_before[8192];
    char gfx_before[8192];
    char cal_before[8192];
    char bad_audio[256] = "{\"format_version\":1,\"audio\":{\"master\":999";
    int n;

    memset(&io, 0, sizeof(io));
    app_web_storage_init(&a);
    a.ui.lang = UI_LANG_EN;
    a.gfx.vsync = 0u;
    strcpy(a.hid.name, "audio-test");
    a.audio.master = 55u;
    a.audio.wind = 25u;
    a.audio.beep_profile = UI_AUDIO_BEEP_PROFILE_OFF;
    a.audio.quality = UI_AUDIO_QUALITY_MEDIUM;
    a.audio.mute_unfocused = 0u;
    check(app_web_storage_save(&a, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                               sizeof(err)) == 0,
          "audio key: save ok");
    check(strstr(io.audio, "\"format_version\": 1") != NULL &&
              strstr(io.audio, "\"master\": 55") != NULL &&
              strstr(io.audio, "\"beep_profile\": \"off\"") != NULL &&
              strstr(io.audio, "\"quality\": \"medium\"") != NULL,
          "audio key: JSON format");
    strcpy(ui_before, io.ui);
    strcpy(gfx_before, io.gfx);
    strcpy(cal_before, io.cal);

    app_web_storage_init(&b);
    n = app_web_storage_load(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                             sizeof(err));
    check(n == 5 && b.have_audio && b.corrupt_audio == 0 && b.have_esc,
          "audio key: loaded (5 keys)");
    check(b.audio.master == 55u && b.audio.wind == 25u &&
              b.audio.beep_profile == UI_AUDIO_BEEP_PROFILE_OFF &&
              b.audio.quality == UI_AUDIO_QUALITY_MEDIUM && b.audio.mute_unfocused == 0u &&
              b.audio.enabled == 1u && b.audio.motors == 70u && b.audio.props == 100u &&
              b.audio.beeps == 80u,
          "audio key: roundtrip values");
    /* T-262: миграция старого fuckpv.audio.v1 с ключом rotors -> motors+props. */
    {
        app_web_storage_state m;
        mem_io mi;
        char merr[160];
        memset(&mi, 0, sizeof(mi));
        strcpy(mi.audio,
               "{\"format_version\":1,\"audio\":{\"master\":60,\"rotors\":80,"
               "\"quality\":\"low\"}}");
        mi.has_audio = 1;
        app_web_storage_init(&m);
        check(app_web_storage_load(&m, &(app_web_storage_io){&mi, mem_get, mem_set}, merr,
                                   sizeof(merr)) == 1 &&
                  m.have_audio && m.corrupt_audio == 0 && m.audio.motors == 80u &&
                  m.audio.props == 80u && m.audio.master == 60u &&
                  m.audio.quality == UI_AUDIO_QUALITY_LOW,
              "audio key: legacy rotors migrated to motors+props");
    }
    check(strcmp(io.ui, ui_before) == 0 && strcmp(io.gfx, gfx_before) == 0 &&
              strcmp(io.cal, cal_before) == 0,
          "audio key: saving audio does not alter other keys");

    /* битый ключ audio: дефолты в памяти, ключ не перезаписывается */
    memset(&io.audio, 0, sizeof(io.audio));
    strcpy(io.audio, bad_audio);
    io.has_audio = 1;
    app_web_storage_init(&b);
    n = app_web_storage_load(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                             sizeof(err));
    check(n == 4 && b.corrupt_audio == 1 && b.have_audio == 0,
          "audio key: corrupt detected (others loaded)");
    check(b.audio.enabled == 1u && b.audio.master == 70u && b.audio.motors == 70u &&
              b.audio.props == 100u,
          "audio key: corrupt -> defaults");
    check(strcmp(io.audio, bad_audio) == 0, "audio key: corrupt kept after load");
    check(app_web_storage_save(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                               sizeof(err)) == 0,
          "audio key: save others with corrupt audio");
    check(strcmp(io.audio, bad_audio) == 0, "audio key: corrupt not overwritten by save");
    b.corrupt_audio = 0u;
    check(app_web_storage_save(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                               sizeof(err)) == 0 &&
              strstr(io.audio, "\"format_version\": 1") != NULL &&
              strstr(io.audio, "\"master\": 70") != NULL,
          "audio key: written after explicit repair");
    /* отсутствие ключа -> дефолты без предупреждения/corrupt */
    memset(&io, 0, sizeof(io));
    app_web_storage_init(&b);
    n = app_web_storage_load(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                             sizeof(err));
    check(n == 0 && b.corrupt_audio == 0 && b.audio.master == 70u,
          "audio key: absent -> defaults");
}

/* T-001-esc_simulation_bluejay: ключ fuckpv.esc.v1 — формат settings_esc.json v1,
 * независимость от остальных ключей, битый ключ не перезаписывается. */
static void test_esc_key(void) {
    app_web_storage_state a, b;
    app_esc_settings_state es;
    mem_io io;
    char err[160];
    char bad_esc[256] = "{\"format_version\":1,\"defaults\":{";
    char ui_before[8192];
    int n;

    memset(&io, 0, sizeof(io));
    app_web_storage_init(&a);
    a.ui.lang = UI_LANG_EN;
    check(app_web_storage_save(&a, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                               sizeof(err)) == 0 &&
              io.has_esc && io.has_ui && io.has_audio && io.has_gfx && io.has_cal,
          "esc key: initial save ok");
    strcpy(ui_before, io.ui);
    app_esc_settings_init(&es, "unused", 1);
    (void)app_esc_settings_set_field(&es, APP_ESC_SCOPE_DEFAULTS, NULL, -1,
                                     APP_ESC_FIELD_PWM_KHZ, 96u);
    (void)app_esc_settings_set_field(&es, APP_ESC_SCOPE_DRONE, "drone_5_freestyle", -1,
                                     APP_ESC_FIELD_STARTUP_POWER_MIN, 40u);
    (void)app_esc_settings_set_field(&es, APP_ESC_SCOPE_MOTOR, NULL, 1,
                                     APP_ESC_FIELD_DIRECTION, 2u);
    a.esc = es.settings;
    check(app_web_storage_save(&a, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                               sizeof(err)) == 0,
          "esc key: save ok");
    check(strstr(io.esc, "\"format_version\": 1") != NULL &&
              strstr(io.esc, "\"firmware\": \"bluejay\"") != NULL &&
              strstr(io.esc, "\"layout_revision\": 208") != NULL &&
              strstr(io.esc, "\"pwm_khz_variant\": 96") != NULL &&
              strstr(io.esc, "\"drone_5_freestyle\"") != NULL &&
              strstr(io.esc, "\"by_motor\"") != NULL,
          "esc key: JSON format");
    check(strcmp(io.ui, ui_before) == 0, "esc key: saving esc does not alter ui key");

    app_web_storage_init(&b);
    memset(&io, 0, sizeof(io));
    strcpy(io.esc, "{\"format_version\":1,\"defaults\":{\"pwm_khz\":24,"
                   "\"startup_power_min\":33},\"by_motor\":[{},{\"direction\":3}]}");
    io.has_esc = 1;
    n = app_web_storage_load(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                             sizeof(err));
    check(n == 1 && b.have_esc && b.corrupt_esc == 0, "esc key: loaded");
    {
        cp_esc_cfg c;
        check(app_esc_settings_effective(&b.esc, "drone_5_freestyle", 1, &c) == 0 &&
                  c.pwm_khz == 24u && c.startup_power_min == 33u && c.direction == 3u,
              "esc key: roundtrip values");
        check(app_esc_settings_effective(&b.esc, "drone_5_freestyle", 2, &c) == 0 &&
                  c.pwm_khz == 24u && c.direction == 1u,
              "esc key: motor 1 independent");
    }

    /* Битый ключ: дефолты в памяти, ключ не перезаписывается. */
    memset(&io, 0, sizeof(io));
    strcpy(io.esc, bad_esc);
    io.has_esc = 1;
    app_web_storage_init(&b);
    n = app_web_storage_load(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                             sizeof(err));
    check(n == 0 && b.corrupt_esc == 1 && b.have_esc == 0, "esc key: corrupt detected");
    check(b.esc.defaults.direction == 1u && b.esc.defaults.startup_power_min == 21u,
          "esc key: corrupt -> defaults");
    check(strcmp(io.esc, bad_esc) == 0, "esc key: corrupt kept after load");
    check(app_web_storage_save(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                               sizeof(err)) == 0 &&
              strcmp(io.esc, bad_esc) == 0,
          "esc key: corrupt not overwritten by save");
    b.corrupt_esc = 0u;
    check(app_web_storage_save(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                               sizeof(err)) == 0 &&
              strstr(io.esc, "\"format_version\": 1") != NULL,
          "esc key: written after explicit repair");

    /* Отсутствие ключа -> дефолты; сохранение создаёт ключ. */
    memset(&io, 0, sizeof(io));
    app_web_storage_init(&b);
    n = app_web_storage_load(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                             sizeof(err));
    check(n == 0 && b.have_esc == 0 && b.corrupt_esc == 0 &&
              b.esc.defaults.direction == 1u,
          "esc key: absent -> defaults");
    check(app_web_storage_save(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                               sizeof(err)) == 0 &&
              io.has_esc == 1 && strstr(io.esc, "\"format_version\": 1") != NULL,
          "esc key: save creates key");
    {
        char out[32768];
        char jerr[128];
        size_t len = 0u;
        app_esc_settings parsed;
        check(app_web_storage_esc_to_json(&b.esc, out, sizeof(out), &len) == 0 &&
                  len > 50u,
              "esc to_json helper");
        check(app_web_storage_esc_from_json(out, len, &parsed, jerr, sizeof(jerr)) == 0 &&
                  parsed.defaults.pwm_khz_variant == 48u,
              "esc from_json helper");
    }
}

/* T-248 / D-4, D-7: контракт mt_web_status (struct_size == 60) и статуса
 * web-рантайма; регрессия на расхождение JS-оболочки и C ABI. */
static void test_web_status_contract(void) {
    mt_web_status s;
    memset(&s, 0, sizeof(s));
    check(sizeof(mt_web_status) == 60u, "mt_web_status sizeof == 60");
    s.struct_size = 64u;
    check(mt_web_get_status(&s) == MT_WEB_ERR_INVALID,
          "status: struct_size 64 отвергается");
    s.struct_size = (uint32_t)sizeof(s);
    check(mt_web_get_status(&s) == MT_WEB_OK,
          "status: struct_size == sizeof принимается");
    check(s.struct_size == (uint32_t)sizeof(s), "status: struct_size заполнен");
    check(mt_web_get_status(NULL) == MT_WEB_ERR_INVALID,
          "status: NULL отвергается");
    check(mt_web_runtime_start() == MT_WEB_ERR_STATE,
          "runtime_start без уровня -> state");
    check(mt_web_frame(1.0f / 60.0f) == MT_WEB_ERR_STATE,
          "frame без инициализации -> state");
}

/* T-250: direct ?level= должен синхронизировать выбранный уровень каталога
 * (uist.level_id/level_cursor), иначе HUD показывает первый уровень «Бандо»
 * для race_ring — регрессия приёмки PO (визуальный паритет уровней). */
static void test_level_selection_sync(void) {
    mt_web_ui_info ui;
    memset(&ui, 0, sizeof(ui));
    check(mt_web_catalog_reset() == MT_WEB_OK, "select: catalog reset");
    check(mt_web_level_add("bando", "Бандо", "Bando", "", "", "levels/bando/bando.mtlvl") ==
              MT_WEB_OK,
          "select: add bando");
    check(mt_web_level_add("race_ring", "Гоночное кольцо", "Race Ring", "", "",
                           "levels/race_ring/race_ring.mtlvl") == MT_WEB_OK,
          "select: add race_ring");
    ui.struct_size = (uint32_t)sizeof(ui);
    check(mt_web_get_ui_info(&ui) == MT_WEB_OK && ui.level_count == 2 && ui.level_id == 0u &&
              ui.level_cursor == 0u,
          "select: старт с индекса 0 (bando)");
    check(mt_web_select_level_path("levels/race_ring/race_ring.mtlvl") == MT_WEB_OK,
          "select: race_ring найден по пути");
    ui.struct_size = (uint32_t)sizeof(ui);
    check(mt_web_get_ui_info(&ui) == MT_WEB_OK && ui.level_id == 1u && ui.level_cursor == 1u,
          "select: race_ring -> level_id=1, cursor=1 (HUD не «Бандо»)");
    check(mt_web_select_level_path("/levels/bando/bando.mtlvl") == MT_WEB_OK,
          "select: ведущий слэш допускается");
    ui.struct_size = (uint32_t)sizeof(ui);
    check(mt_web_get_ui_info(&ui) == MT_WEB_OK && ui.level_id == 0u && ui.level_cursor == 0u,
          "select: bando -> level_id=0, cursor=0");
    check(mt_web_select_level_path("levels/missing/nope.mtlvl") != MT_WEB_OK,
          "select: неизвестный путь отклонён");
    ui.struct_size = (uint32_t)sizeof(ui);
    check(mt_web_get_ui_info(&ui) == MT_WEB_OK && ui.level_id == 0u,
          "select: неизвестный путь не меняет выбор");
    check(mt_web_select_level_path(NULL) != MT_WEB_OK &&
              mt_web_select_level_path("") != MT_WEB_OK,
          "select: NULL/пустой путь отклонены");
    check(mt_web_catalog_reset() == MT_WEB_OK, "select: cleanup catalog");
}

static void test_drone_control_key(void) {
    app_web_storage_state a, b;
    mem_io io;
    char err[160];
    char ui_before[8192];
    char gfx_before[8192];
    char cal_before[8192];

    memset(&io, 0, sizeof(io));
    strcpy(io.ui, "{\"format_version\":1}");
    strcpy(io.gfx, "{\"format_version\":1}");
    strcpy(io.cal, "{\"format_version\":1}");
    strcpy(ui_before, io.ui);
    strcpy(gfx_before, io.gfx);
    strcpy(cal_before, io.cal);
    app_web_storage_init(&a);
    app_drone_control_default_for_drone_id("drone_5_freestyle", &a.drones[0]);
    a.drones[0].p[0] = 77;
    a.drone_count = 1;
    snprintf(a.active_drone_id, sizeof(a.active_drone_id), "%s", "drone_5_freestyle");
    check(app_web_storage_save_drone_control(&a, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                                           sizeof(err)) == 0,
        "drone key: save ok");
    check(io.has_drone && strstr(io.drone, "drone_5_freestyle") != NULL &&
            strstr(io.drone, "\"profiles\"") != NULL &&
            strstr(io.drone, "\"active_drone_id\"") != NULL,
        "drone key: версионированный ключ с картой профилей");
    check(strcmp(io.ui, ui_before) == 0 && strcmp(io.gfx, gfx_before) == 0 &&
            strcmp(io.cal, cal_before) == 0,
        "drone key: существующие ключи не затронуты");

    app_web_storage_init(&b);
    check(app_web_storage_load_drone_control(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                                           sizeof(err)) == 1,
        "drone key: load ok");
    check(b.have_drone_control == 1u && b.corrupt_drone_control == 0u && b.drone_count == 1,
        "drone key: флаги/счётчик");
    check(strcmp(b.active_drone_id, "drone_5_freestyle") == 0 && b.drones[0].p[0] == 77,
        "drone key: активный id и профиль восстановлены");

    /* Повреждённый ключ -> дефолт + предупреждение, ключ не перезаписывается. */
    memset(&io, 0, sizeof(io));
    strcpy(io.drone, "{broken drone control");
    io.has_drone = 1;
    app_web_storage_init(&b);
    check(app_web_storage_load_drone_control(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                                           sizeof(err)) == 0,
        "drone key corrupt: load -> 0");
    check(b.corrupt_drone_control == 1u && b.have_drone_control == 0u && b.drone_count == 1,
        "drone key corrupt: дефолт + флаг corrupt");
    check(b.drone_warn[0] != '\0', "drone key corrupt: предупреждение");
    check(app_web_storage_save_drone_control(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                                           sizeof(err)) == 0,
        "drone key corrupt: save skip ok");
    check(strcmp(io.drone, "{broken drone control") == 0,
        "drone key corrupt: повреждённый ключ не перезаписан");

    /* Отсутствующий ключ -> дефолт без предупреждения; сохранение создаёт ключ. */
    memset(&io, 0, sizeof(io));
    app_web_storage_init(&b);
    check(app_web_storage_load_drone_control(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                                           sizeof(err)) == 0 &&
            b.corrupt_drone_control == 0u && b.drone_count == 1,
        "drone key missing: дефолт 5in");
    check(app_web_storage_save_drone_control(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                                           sizeof(err)) == 0 &&
            io.has_drone == 1,
        "drone key missing: save создаёт ключ");

    /* Квота/ошибка записи. */
    memset(&io, 0, sizeof(io));
    io.fail_set = 1;
    check(app_web_storage_save_drone_control(&a, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                                           sizeof(err)) < 0 &&
            err[0] != '\0',
        "drone key quota: ошибка записи -> -1");
}

/* T-219: смена активного дрона/профиля в карте web-хранилища (старт/перезагрузка)
 * + поставляемый профиль из встроенного источника без файловой системы. */
static void test_drone_control_switch(void) {
    app_web_storage_state a, b, c;
    mem_io io;
    char err[160];
    app_drone_control_profile emb;
    memset(&io, 0, sizeof(io));
    app_web_storage_init(&a);
    a.drone_count = 2;
    app_drone_control_default_for_drone_id("drone_5_freestyle", &a.drones[0]);
    app_drone_control_default_for_drone_id("drone_3_cinewhoop", &a.drones[1]);
    a.drones[1].p[0] = 55;
    snprintf(a.active_drone_id, sizeof(a.active_drone_id), "%s", "drone_3_cinewhoop");
    check(app_web_storage_save_drone_control(&a, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                                            sizeof(err)) == 0,
        "switch: save active 3in");
    app_web_storage_init(&b);
    check(app_web_storage_load_drone_control(&b, &(app_web_storage_io){&io, mem_get, mem_set},
                                            err, sizeof(err)) == 1,
        "switch: load key");
    check(strcmp(b.active_drone_id, "drone_3_cinewhoop") == 0 && b.drone_count == 2 &&
            b.drones[1].p[0] == 55,
        "switch: active 3in profile restored after reload");
    snprintf(b.active_drone_id, sizeof(b.active_drone_id), "%s", "drone_5_freestyle");
    check(app_web_storage_save_drone_control(&b, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                                            sizeof(err)) == 0,
        "switch: save active 5in");
    app_web_storage_init(&c);
    check(app_web_storage_load_drone_control(&c, &(app_web_storage_io){&io, mem_get, mem_set},
                                            err, sizeof(err)) == 1 &&
            strcmp(c.active_drone_id, "drone_5_freestyle") == 0 && c.drone_count == 2,
        "switch: active 5in restored after second reload");
    check(app_drone_control_load_for_drone(NULL, NULL, "drone_5_freestyle", &emb, err,
                                         sizeof(err), NULL, 0u) == 2 &&
            strcmp(emb.source, "preset") == 0 && app_drone_control_cfg_matches(
                &emb, &(bf_host_parity_cfg){0}) == 0,
        "switch: embedded shipped profile loads without FS");
    /* T-007-frames-fix: встроенный профиль tinywhoop 75 доступен без ФС. */
    check(app_drone_control_load_for_drone(NULL, NULL, "drone_tinywhoop_75", &emb, err,
                                           sizeof(err), NULL, 0u) == 2 &&
              strcmp(emb.source, "preset") == 0 && strcmp(emb.class_name, "tinywhoop_75") == 0 &&
              emb.p[0] == 42 && emb.i[2] == 12,
          "switch: embedded tinywhoop shipped profile loads without FS");
}

/* T-250/T-006: миграция старого fuckpv.calibration.v1 (switch_count=1, ARM на
 * button0) в runtime: настройки не теряются, additive auto-AUX добавляет
 * свободные оси 5..7 (AUX1 занят явным ARM, ось 4 не перекрывает его);
 * приоритет web-источников WebHID > Gamepad. */
static void test_t250_auto_aux_migration_and_priority(void) {
    app_web_storage_state st;
    mem_io io;
    char err[160];
    hid_profile oldp;
    hid_profile mig;
    hid_profile before;
    hid_device_info devs[3];
    int i;
    int j;
    int found_axes = 0;

    memset(&io, 0, sizeof(io));
    hid__default_profile(&oldp);
    hid__default_layout(&oldp.layout);
    strcpy(oldp.name, "old-pocket");
    oldp.switch_count = 1u;
    memset(oldp.switches, 0, sizeof(oldp.switches));
    strcpy(oldp.switches[0].name, "arm");
    oldp.switches[0].source = 1u;
    oldp.switches[0].index = 0u;
    oldp.switches[0].positions = 2u;
    oldp.switches[0].threshold_milli[0] = 0;
    oldp.switches[0].threshold_milli[1] = 500;
    oldp.switches[0].aux_channel = 0u;
    oldp.min[0] = -0.75f;
    oldp.max[0] = 0.85f;
    oldp.center[0] = 0.02f;
    oldp.failsafe_timeout_ms = 120u;
    check(app_web_storage_cal_to_json(&oldp, io.cal, sizeof(io.cal), NULL) == 0,
          "migrate: old calibration JSON serialized");
    io.has_cal = 1;
    app_web_storage_init(&st);
    check(app_web_storage_load(&st, &(app_web_storage_io){&io, mem_get, mem_set}, err,
                               sizeof(err)) == 1 && st.have_hid && st.corrupt_hid == 0,
          "migrate: old calibration loaded");
    check(st.hid.switch_count == 1u && st.hid.switches[0].source == 1u &&
              st.hid.switches[0].index == 0u && strcmp(st.hid.name, "old-pocket") == 0,
          "migrate: old profile fields loaded");

    /* То же преобразование, что делает runtime при setup/settings_load. */
    before = st.hid;
    mig = st.hid;
    if (mig.layout.axis_count == 0u)
        hid__default_layout(&mig.layout);
    hid__fill_auto_switches(&mig, &mig.layout, &mig);
    check(mig.switch_count > 1u && mig.switch_count <= (uint8_t)HID_MAX_SWITCHES,
          "migrate: additive auto switches added");
    check(mig.switches[0].source == 1u && mig.switches[0].index == 0u &&
              mig.switches[0].aux_channel == 0u && strcmp(mig.switches[0].name, "arm") == 0,
          "migrate: explicit ARM binding preserved");
    check(mig.min[0] == before.min[0] && mig.max[0] == before.max[0] &&
              mig.center[0] == before.center[0] &&
              mig.min[0] < -0.7f && mig.max[0] > 0.8f &&
              strcmp(mig.name, "old-pocket") == 0 &&
              mig.failsafe_timeout_ms == before.failsafe_timeout_ms,
          "migrate: user calibration settings preserved");
    /* T-006: AUX1 занят явным ARM (button0); auto-ось 4 не перекрывает его,
     * свободные оси 5..7 добавлены -> AUX2..4; auto-кнопки не добавляются. */
    check(mig.switch_count == 4u, "migrate: only free auto axes added");
    for (i = 4; i < 8; i++) {
        int present = 0;
        for (j = 0; j < (int)mig.switch_count; j++) {
            if (mig.switches[j].source == 0u && mig.switches[j].index == (uint8_t)i) {
                present = 1;
                check(i != 4, "migrate: axis 4 does not override explicit ARM AUX1");
                check(mig.switches[j].aux_channel == (uint8_t)(i - 4),
                      "migrate: free axis maps to AUX2..4");
            }
        }
        if (present)
            found_axes++;
    }
    check(found_axes == 3, "migrate: оси 5..7 добавлены (AUX1 у явного ARM)");
    for (i = 0; i < (int)mig.switch_count; i++) {
        for (j = i + 1; j < (int)mig.switch_count; j++) {
            check(!(mig.switches[i].source == mig.switches[j].source &&
                    mig.switches[i].index == mig.switches[j].index),
                  "migrate: нет дублей source/index");
        }
    }

    /* Приоритет WebHID над Gamepad независимо от порядка перечисления. */
    memset(devs, 0, sizeof(devs));
    devs[0].backend = (uint8_t)HID_BACKEND_GAMEPAD;
    devs[0].usage_page = 1u;
    devs[0].usage = 5u;
    devs[0].is_gamepad = 1u;
    strcpy(devs[0].path, "gamepad://0:0");
    devs[1].backend = (uint8_t)HID_BACKEND_WEBHID;
    devs[1].usage_page = 1u;
    devs[1].usage = 5u;
    devs[1].is_gamepad = 1u;
    strcpy(devs[1].path, "webhid://1209:4f54:0");
    check(hid__web_pick_device(devs, 2) == 1, "priority: WebHID выигрывает у Gamepad");
    check(hid__web_pick_device(devs, 1) == 0, "priority: Gamepad — fallback");
    check(hid__web_pick_device(devs, 0) == -1, "priority: нет устройств -> -1");
}

/* T-250: полётный путь HID → RC → FC (общий для desktop/web): AETR-порядок
 * RC/FC, направления осей, все stick_mode (включая Mode 4 / ветку mode 3). */
static void test_t250_flight_rc_map_modes(void) {
    mt_input_tick_sample ts;
    fc_rc_input fc;
    memset(&ts, 0, sizeof(ts));
    ts.channel_count = 16u;
    ts.ch[0] = 0.5f;  /* Roll 1750 */
    ts.ch[1] = -0.25f; /* Pitch 1375 */
    ts.ch[2] = 0.25f; /* Throttle 1625 */
    ts.ch[3] = -0.5f; /* Yaw 1250 */
    ts.ch[4] = 1.0f;  /* AUX1 2000 */
    ts.ch[5] = -1.0f; /* AUX2 1000 */

    app_rc_hid_to_fc(&ts, 0u, &fc);
    check(fc.rc_us[0] == 1750u && fc.rc_us[1] == 1375u && fc.rc_us[2] == 1625u &&
              fc.rc_us[3] == 1250u && fc.rc_us[4] == 2000u && fc.rc_us[5] == 1000u &&
              fc.channel_count == 16u,
          "rc_map Mode2: AETR roll/pitch/throttle/yaw + AUX1/AUX2 -> FC");

    /* Mode 1: hid_to_rc [r,p,y,t] -> swap p<->t -> [r,t,y,p] -> FC [r,t,p,y] */
    app_rc_hid_to_fc(&ts, 1u, &fc);
    check(fc.rc_us[0] == 1750u && fc.rc_us[1] == 1625u && fc.rc_us[2] == 1375u &&
              fc.rc_us[3] == 1250u && fc.rc_us[4] == 2000u,
          "rc_map Mode1: перестановка pitch/throttle паритетна desktop");

    /* Mode 3 (mode=2): swap r<->y и p<->t -> [y,t,r,p] -> FC [y,t,p,r] */
    app_rc_hid_to_fc(&ts, 2u, &fc);
    check(fc.rc_us[0] == 1250u && fc.rc_us[1] == 1625u && fc.rc_us[2] == 1375u &&
              fc.rc_us[3] == 1750u,
          "rc_map Mode3: перестановка roll/yaw и pitch/throttle");

    /* Mode 4 (mode=3): swap r<->y -> [y,p,r,t] -> FC [y,p,t,r] (web-паритет) */
    app_rc_hid_to_fc(&ts, 3u, &fc);
    check(fc.rc_us[0] == 1250u && fc.rc_us[1] == 1375u && fc.rc_us[2] == 1625u &&
              fc.rc_us[3] == 1750u,
          "rc_map Mode4 (mode 3): roll/yaw swap, ветка присутствует в web");

    /* clamp/защита от NaN и неизвестный режим не ломают кадр */
    ts.ch[0] = 9.0f;
    ts.ch[1] = -9.0f;
    app_rc_hid_to_fc(&ts, 4u, &fc);
    check(fc.rc_us[0] == 2000u && fc.rc_us[1] == 1000u && fc.channel_count == 16u,
          "rc_map: clamp и mode&3");
}

/* T-250: маппинг настроек графики web-рантайма (паритет desktop): пресеты,
 * visibility, пост, камера/профили, OSD-палитра, разрешение/окно/vsync. */
static void test_t250_web_gfx_plan(void) {
    ui_gfx_settings s;
    app_web_gfx_plan p;
    uint32_t c0, c1, c2;
    int i;

    ui_gfx_defaults(&s);
    app_web_gfx_build_plan(&s, &p);
    check(p.internal_scale_pct == 25u, "gfx plan: Performance scale 25%");
    check(p.post_enabled == 1 && (p.post_passes & UI_GFX_POST_PASS_OPTICS) != 0 &&
              (p.post_passes & (UI_GFX_POST_PASS_VTX | UI_GFX_POST_PASS_GRADE)) == 0,
          "gfx plan: Performance — только проход optics");
    check(p.vis_enabled == 1 && p.vis_contrast == 1.5f && p.vis_presharp == 1.0f,
          "gfx plan: Performance visibility contrast 1.5 + presharp 1.0");
    check(p.camera_profile == 0u &&
              p.camera_profile_id == (int32_t)MT_CAM_PROFILE_P1_RATEL2,
          "gfx plan: camera profile P1 -> MT_CAM_PROFILE_P1_RATEL2");
    check(p.camera_fov_deg == UI_GFX_CAM_FOV_DEFAULT &&
              p.camera_tilt_deg == UI_GFX_CAM_TILT_DEFAULT,
          "gfx plan: FOV 110 / tilt 30 по умолчанию");
    check(p.resolution_idx == 0u && p.res_w == 1280 && p.res_h == 720 &&
              p.window_mode == 0u && p.vsync == 1u,
          "gfx plan: окно 1280x720 + vsync");
    check(p.osd == 1u && p.osd_readable == 1u && p.hud == 1u &&
              p.hud_scale_pct == UI_GFX_HUD_SCALE_DEFAULT && p.osd_alpha_pct == 80u,
          "gfx plan: OSD/HUD дефолты");
    check(p.osd_palette[0] == APP_WEB_GFX_OSD_COLOR0 &&
              p.osd_palette[1] == APP_WEB_GFX_OSD_COLOR1 &&
              p.osd_palette[2] == APP_WEB_GFX_OSD_COLOR2,
          "gfx plan: палитра OSD при alpha=80 совпадает с базовой");

    /* Пресет High: 50%, полный пост, все эффекты, visibility contrast+presharp. */
    (void)ui_gfx_select_preset(&s, 4u);
    app_web_gfx_build_plan(&s, &p);
    check(p.internal_scale_pct == 50u && p.post_enabled == 1 &&
              p.post_passes == (int32_t)UI_GFX_POST_PASS_ALL &&
              p.post_effects ==
                  (int32_t)(UI_GFX_POST_FX_ALL & ~(uint8_t)UI_GFX_POST_FX_CRT),
          "gfx plan: High 50% + полный пост/эффекты (без CRT)");
    check(p.vis_enabled == 1 && p.vis_contrast == 1.5f && p.vis_presharp == 1.0f,
          "gfx plan: High visibility contrast+presharp");
    check(p.lens_vignette_pct == 100u && p.lens_vignette_scale == 1.0f,
          "gfx plan: High lens vignette 100% -> scale 1.0");

    /* Ultra: 100%, visibility off; True: scale 125%. */
    (void)ui_gfx_select_preset(&s, 5u);
    app_web_gfx_build_plan(&s, &p);
    check(p.internal_scale_pct == 100u && p.vis_enabled == 0u &&
              p.vis_contrast == 0.0f && p.vis_presharp == 0.0f,
          "gfx plan: Ultra 100% + visibility off (силы обнуляются)");
    (void)ui_gfx_select_preset(&s, 6u);
    app_web_gfx_build_plan(&s, &p);
    check(p.internal_scale_pct == 125u && p.post_enabled == 1,
          "gfx plan: True SSAA 125%");

    /* Все 5 профилей камеры -> те же id, что desktop; FOV/tilt клампятся. */
    for (i = 0; i < (int)APP_WEB_GFX_CAM_PROFILES; i++) {
        ui_gfx_defaults(&s);
        s.camera_profile = (uint8_t)i;
        app_web_gfx_build_plan(&s, &p);
        check(p.camera_profile == (uint8_t)i, "gfx plan: camera profile index сохранён");
    }
    {
        static const int32_t ids[5] = {
            (int32_t)MT_CAM_PROFILE_P1_RATEL2, (int32_t)MT_CAM_PROFILE_P2_PREDATOR5_M8,
            (int32_t)MT_CAM_PROFILE_P3_PHOENIX2_SP_V3_43,
            (int32_t)MT_CAM_PROFILE_P4_TOOTHLESS2_43, (int32_t)MT_CAM_PROFILE_P5_ANT};
        for (i = 0; i < 5; i++) {
            ui_gfx_defaults(&s);
            s.camera_profile = (uint8_t)i;
            app_web_gfx_build_plan(&s, &p);
            check(p.camera_profile_id == ids[i], "gfx plan: camera profile id == desktop ids[i]");
        }
        ui_gfx_defaults(&s);
        s.camera_profile = 7u; /* вне диапазона -> modulo 5 */
        app_web_gfx_build_plan(&s, &p);
        check(p.camera_profile == 2u, "gfx plan: camera_profile modulo 5");
        ui_gfx_defaults(&s);
        s.camera_fov_deg = 10u; /* ниже MIN -> clamp к 60 */
        s.camera_tilt_deg = 250u; /* выше MAX -> clamp к 60 */
        app_web_gfx_build_plan(&s, &p);
        check(p.camera_fov_deg == UI_GFX_CAM_FOV_MIN && p.camera_tilt_deg == UI_GFX_CAM_TILT_MAX,
              "gfx plan: FOV/tilt клампятся к границам");
        s.camera_fov_deg = 200u; /* > MAX -> clamp к 150 */
        s.camera_tilt_deg = 0u;
        app_web_gfx_build_plan(&s, &p);
        check(p.camera_fov_deg == UI_GFX_CAM_FOV_MAX && p.camera_tilt_deg == 0u,
              "gfx plan: FOV выше MAX -> 150");
    }

    /* Visibility: каждый режим включает только свои силы. */
    ui_gfx_defaults(&s);
    s.vis_mode = UI_GFX_VIS_CONTRAST;
    s.vis_contrast = 0.7f;
    s.vis_presharp = 1.3f;
    app_web_gfx_build_plan(&s, &p);
    check(p.vis_enabled == 1 && p.vis_contrast == 0.7f && p.vis_presharp == 0.0f,
          "gfx plan: vis contrast — только контраст");
    s.vis_mode = UI_GFX_VIS_PRESHARP;
    app_web_gfx_build_plan(&s, &p);
    check(p.vis_enabled == 1 && p.vis_contrast == 0.0f && p.vis_presharp == 1.3f,
          "gfx plan: vis presharp — только прешарп");
    check(app_web_gfx_vis_has_contrast(UI_GFX_VIS_CONTRAST_PRESHARP) &&
              app_web_gfx_vis_has_presharp(UI_GFX_VIS_CONTRAST_PRESHARP) &&
              !app_web_gfx_vis_has_contrast(UI_GFX_VIS_OFF) &&
              !app_web_gfx_vis_has_presharp(UI_GFX_VIS_CONTRAST),
          "gfx plan: app_vis_has_contrast/presharp паритет");

    /* OSD alpha: масштаб альфы pct/80 с клампом 255. */
    check(app_web_gfx_scale_alpha(0xFFFAF5F2u, 80u) == 0xFFFAF5F2u,
          "gfx plan: alpha 80 — базовая альфа");
    check(app_web_gfx_scale_alpha(0xFFFAF5F2u, 40u) == 0x7FFAF5F2u,
          "gfx plan: alpha 40 — половина альфы (127)");
    check(app_web_gfx_scale_alpha(0xFFFAF5F2u, 0u) == 0x00FAF5F2u,
          "gfx plan: alpha 0 — прозрачная палитра");
    check(app_web_gfx_scale_alpha(0xFFFAF5F2u, 100u) == 0xFFFAF5F2u,
          "gfx plan: alpha 100 — clamp 255");
    ui_gfx_defaults(&s);
    s.osd_alpha_pct = 40u;
    app_web_gfx_build_plan(&s, &p);
    c0 = p.osd_palette[0];
    c1 = p.osd_palette[1];
    c2 = p.osd_palette[2];
    check(c0 == 0x7FFAF5F2u && c1 == 0x73140E0Bu && c2 == 0x59BDA79Au,
          "gfx plan: палитра OSD масштабирована от osd_alpha_pct=40");

    /* Пост: master off -> passes/effects 0; lens vignette scale 50% -> 0.5. */
    ui_gfx_defaults(&s);
    s.post_enabled = 0u;
    app_web_gfx_build_plan(&s, &p);
    check(p.post_enabled == 0 && p.post_passes == 0 && p.post_effects == 0,
          "gfx plan: post master off -> passes/effects 0");
    ui_gfx_defaults(&s);
    s.fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] = 50u;
    s.post_enabled = 1u;
    app_web_gfx_build_plan(&s, &p);
    check(p.lens_vignette_pct == 50u && p.lens_vignette_scale == 0.5f,
          "gfx plan: lens vignette 50% -> scale 0.5");

    /* Разрешения 0..4 и режимы окна (включая wrap по модулю). */
    {
        static const int32_t rw[5] = {1280, 1600, 1920, 2560, 1366};
        static const int32_t rh[5] = {720, 900, 1080, 1440, 768};
        for (i = 0; i < 5; i++) {
            ui_gfx_defaults(&s);
            s.resolution_idx = (uint8_t)i;
            app_web_gfx_build_plan(&s, &p);
            check(p.res_w == rw[i] && p.res_h == rh[i], "gfx plan: resolution_idx -> размер");
        }
        ui_gfx_defaults(&s);
        s.resolution_idx = 4u;
        s.window_mode = 2u;
        s.vsync = 0u;
        app_web_gfx_build_plan(&s, &p);
        check(p.res_w == 1366 && p.res_h == 768 && p.window_mode == 2u && p.vsync == 0u,
              "gfx plan: 1366x768 + fullscreen + vsync off");
        check(strcmp(app_web_gfx_window_mode_name(0), "window") == 0 &&
                  strcmp(app_web_gfx_window_mode_name(1), "borderless") == 0 &&
                  strcmp(app_web_gfx_window_mode_name(2), "fullscreen") == 0,
              "gfx plan: имена режимов окна");
    }
    /* NULL -> дефолты (устойчивость к отсутствию снимка UI). */
    app_web_gfx_build_plan(NULL, &p);
    check(p.internal_scale_pct == 25u && p.window_mode == 0u && p.vsync == 1u,
          "gfx plan: NULL -> дефолтный Performance");
}

static void test_t250_web_gfx_info_contract(void) {
    mt_web_gfx_info gi;
    memset(&gi, 0, sizeof(gi));
    check(sizeof(mt_web_gfx_info) == 372u, "gfx info: sizeof == 372");
    check(offsetof(mt_web_gfx_info, fx_pct) == 104 &&
              offsetof(mt_web_gfx_info, vis_contrast) == 164 &&
              offsetof(mt_web_gfx_info, crosshair_mode) == 176 &&
              offsetof(mt_web_gfx_info, last_error) == 180,
          "gfx info: смещения fx_pct/vis/crosshair/last_error (контракт JS)");
    check(gi.struct_size == 0u && mt_web_get_gfx_info(NULL) == MT_WEB_ERR_INVALID,
          "gfx info: NULL отвергается");
    gi.struct_size = 300u;
    check(mt_web_get_gfx_info(&gi) == MT_WEB_ERR_INVALID,
          "gfx info: неверный struct_size отвергается");
    gi.struct_size = (uint32_t)sizeof(gi);
    check(mt_web_get_gfx_info(&gi) == MT_WEB_ERR_STATE,
          "gfx info: до runtime_init -> state");
    check(mt_web_display_sync(0) == MT_WEB_ERR_STATE,
          "display_sync: до runtime_init -> state");
    check(mt_web_set_loop_mode(1) == MT_WEB_OK &&
              mt_web_set_loop_mode(3) == MT_WEB_ERR_INVALID,
          "loop_mode: 0..2 принимаются, прочее отвергается");
    check(mt_web_set_loop_mode(0) == MT_WEB_OK, "loop_mode: сброс в rAF");
}

int main(void) {
    test_defaults();
    test_roundtrip();
    test_corrupt();
    test_io_errors();
    test_t255_audio_key();
    test_esc_key();
    test_drone_control_key();
    test_drone_control_switch();
    test_level_selection_sync();
    test_web_status_contract();
    test_t250_auto_aux_migration_and_priority();
    test_t250_flight_rc_map_modes();
    test_t250_web_gfx_plan();
    test_t250_web_gfx_info_contract();
    if (g_fails) {
        printf("test_web_runtime: FAILED checks=%d fails=%d\n", g_checks, g_fails);
        return 1;
    }
    printf("test_web_runtime: PASS checks=%d\n", g_checks);
    return 0;
}
