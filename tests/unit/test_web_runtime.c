/* test_web_runtime.c — T-231: unit-тесты браузерного storage-адаптера.
 *
 * Проверяет без браузера: сериализацию/разбор ui_settings, ui_gfx_settings и
 * HID-профиля (input_profile v1), roundtrip, повреждённые данные (дефолты
 * сохраняются, ключ не перезаписывается), ошибки IO/квоты и границы.
 */
#include "app_web_storage.h"
#include "app_rc_map.h"
#include "mt_web.h"
#include "platform_hid_internal.h"
#include "ui_gfx.h"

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
    char drone[24576];
    int has_ui, has_gfx, has_cal, has_drone;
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
    else if (strcmp(key, APP_WEB_STORAGE_KEY_DRONE_CONTROL) == 0) m->has_drone = 1;
    m->sets++;
    return 0;
}

static void test_defaults(void) {
    app_web_storage_state st;
    app_web_storage_init(&st);
    check(st.have_ui == 0 && st.have_gfx == 0 && st.have_hid == 0,
          "init: дефолты без загруженных ключей");
    check(st.ui.struct_size == (uint32_t)sizeof(st.ui), "init: ui_settings валиден");
    check(st.gfx.quality <= 2u && st.gfx.internal_scale_pct >= 25u &&
          st.gfx.internal_scale_pct <= 200u, "init: graphics в допустимых диапазонах");
    check(st.hid.channel_count > 0u && st.hid.channel_count <= HID_MAX_CHANNELS,
          "init: HID-профиль по умолчанию");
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
    strcpy(a.hid.name, "web-test");
    a.hid.channel_count = 8u;

    check(app_web_storage_ui_to_json(&a.ui, buf, sizeof(buf), &len) == 0 && len > 20u,
          "ui to_json");
    check(app_web_storage_save(&a, &(app_web_storage_io){ &io, mem_get, mem_set },
                               err, sizeof(err)) == 0,
          "save: 0");
    check(io.sets == 3, "save: три ключа записаны");
    check(io.has_ui && io.has_gfx && io.has_cal, "save: все ключи присутствуют");

    app_web_storage_init(&b);
    n = app_web_storage_load(&b, &(app_web_storage_io){ &io, mem_get, mem_set },
                             err, sizeof(err));
    check(n == 3, "load: три ключа загружены");
    check(b.have_ui && b.have_gfx && b.have_hid, "load: флаги have_*");
    check(b.ui.lang == UI_LANG_EN && b.ui.units == 1u && b.ui.show_hints == 0u &&
          b.ui.show_fps == 1u && b.ui.stick_mode == 2u && b.ui.deadzone_permille == 120u &&
          b.ui.repeat_delay_ms == 300u && b.ui.repeat_rate_ms == 80u, "load: ui roundtrip");
    check(b.gfx.internal_scale_pct == 125u && b.gfx.quality == 2u && b.gfx.vsync == 0u &&
          b.gfx.camera_fov_deg == 120u && b.gfx.osd == 0u && b.gfx.hud_scale_pct == 125u,
          "load: graphics roundtrip");
    check(strcmp(b.hid.name, "web-test") == 0 && b.hid.channel_count == 8u,
          "load: калибровка/HID roundtrip");
    check(b.corrupt_ui == 0 && b.corrupt_gfx == 0 && b.corrupt_hid == 0, "load: без corrupt");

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
                                   sizeof(err)) == 3 &&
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
    app_web_storage_init(&b);
    n = app_web_storage_load(&b, &(app_web_storage_io){ &io, mem_get, mem_set },
                             err, sizeof(err));
    check(n == 0, "corrupt: ничего не загружено");
    check(b.corrupt_ui == 1 && b.corrupt_gfx == 1 && b.corrupt_hid == 1,
          "corrupt: флаги выставлены");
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
}

/* T-250: миграция старого fuckpv.calibration.v1 (switch_count=1, ARM на
 * button0) в runtime: настройки не теряются, additive auto-AUX добавляет оси
 * 4..7; приоритет web-источников WebHID > Gamepad. */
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
    for (i = 4; i < 8; i++) {
        int present = 0;
        for (j = 0; j < (int)mig.switch_count; j++) {
            if (mig.switches[j].source == 0u && mig.switches[j].index == (uint8_t)i) {
                present = 1;
                check(mig.switches[j].aux_channel == (uint8_t)(i - 4),
                      "migrate: axis maps to AUX1..4");
            }
        }
        if (present)
            found_axes++;
    }
    check(found_axes == 4, "migrate: все оси 4..7 добавлены");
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

int main(void) {
    test_defaults();
    test_roundtrip();
    test_corrupt();
    test_io_errors();
    test_drone_control_key();
    test_drone_control_switch();
    test_level_selection_sync();
    test_web_status_contract();
    test_t250_auto_aux_migration_and_priority();
    test_t250_flight_rc_map_modes();
    if (g_fails) {
        printf("test_web_runtime: FAILED checks=%d fails=%d\n", g_checks, g_fails);
        return 1;
    }
    printf("test_web_runtime: PASS checks=%d\n", g_checks);
    return 0;
}
