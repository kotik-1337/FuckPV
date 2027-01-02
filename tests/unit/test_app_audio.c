/* test_app_audio.c — T-255: unit-тесты app_audio (settings_audio.json). */
#include "app_audio.h"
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

static int write_file_raw(const char *path, const char *data) {
    FILE *f = fopen(path, "wb");
    size_t n = strlen(data);
    if (!f)
        return -1;
    if (fwrite(data, 1u, n, f) != n) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

static char *read_file_raw(const char *path) {
    FILE *f = fopen(path, "rb");
    long sz;
    char *buf;
    size_t rd;
    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = (char *)malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    rd = fread(buf, 1u, (size_t)sz, f);
    fclose(f);
    if (rd != (size_t)sz) {
        free(buf);
        return NULL;
    }
    buf[sz] = '\0';
    return buf;
}

static void test_defaults_and_clamp(void) {
    ui_audio_settings s;
    ui_audio_defaults(&s);
    CHECK(s.enabled == 1u && s.master == 70u && s.motors == 70u && s.props == 100u &&
              s.wind == 60u && s.beeps == 80u &&
              s.beep_profile == UI_AUDIO_BEEP_PROFILE_BLUEJAY &&
              s.quality == UI_AUDIO_QUALITY_AUTO && s.mute_unfocused == 1u &&
              s.oversampling == UI_AUDIO_OVERSAMPLING_AUTO,
          "audio defaults (ADR-049/ADR-050: 10 fields, oversampling auto)");
    s.enabled = 7u;
    s.master = 105u;
    s.motors = 250u;
    s.props = 3u;
    s.wind = 72u;
    s.beeps = 73u;
    s.beep_profile = 9u;
    s.quality = 9u;
    s.mute_unfocused = 3u;
    s.oversampling = 9u;
    ui_audio_clamp(&s);
    CHECK(s.enabled == 1u && s.master == 100u && s.motors == 100u && s.props == 5u &&
              s.wind == 70u && s.beeps == 75u &&
              s.beep_profile == UI_AUDIO_BEEP_PROFILE_DEFAULT &&
              s.quality == UI_AUDIO_QUALITY_DEFAULT && s.mute_unfocused == 1u &&
              s.oversampling == UI_AUDIO_OVERSAMPLING_AUTO,
          "audio clamp: bool/pct(step 5)/enum");
    s.master = 0u;
    s.motors = 3u;
    s.props = 255u;
    s.wind = 255u;
    ui_audio_clamp(&s);
    CHECK(s.master == 0u && s.motors == 5u && s.props == 100u && s.wind == 100u,
          "audio clamp: edge rounding");
    {
        ui_audio_settings a, b;
        ui_audio_defaults(&a);
        b = a;
        CHECK(ui_audio_step_value(&a, UI_AUDIO_FIELD_ENABLED, 1) == 1 && a.enabled == 0u,
              "step enabled toggle off");
        a = b;
        CHECK(ui_audio_step_value(&a, UI_AUDIO_FIELD_MASTER, 1) == 1 && a.master == 75u,
              "step master +5");
        CHECK(ui_audio_step_value(&a, UI_AUDIO_FIELD_MASTER, -1) == 1 && a.master == 70u,
              "step master -5");
        a.master = 100u;
        CHECK(ui_audio_step_value(&a, UI_AUDIO_FIELD_MASTER, 1) == 0 && a.master == 100u,
              "step master clamps at 100 (no change)");
        a = b;
        CHECK(ui_audio_step_value(&a, UI_AUDIO_FIELD_MASTER, -1) == 1 && a.master == 65u,
              "step master down");
        a = b;
        CHECK(ui_audio_step_value(&a, UI_AUDIO_FIELD_MOTORS, 1) == 1 && a.motors == 75u &&
                  a.props == 100u,
              "step motors +5 independent of props");
        CHECK(ui_audio_step_value(&a, UI_AUDIO_FIELD_PROPS, -1) == 1 && a.props == 95u &&
                  a.motors == 75u,
              "step props -5 independent of motors");
        a.beep_profile = UI_AUDIO_BEEP_PROFILE_OFF;
        CHECK(ui_audio_step_value(&a, UI_AUDIO_FIELD_BEEP_PROFILE, -1) == 1 &&
                  a.beep_profile == UI_AUDIO_BEEP_PROFILE_BLHELI_S,
              "step beep_profile wraps backwards");
        a.beep_profile = UI_AUDIO_BEEP_PROFILE_BLHELI_S;
        CHECK(ui_audio_step_value(&a, UI_AUDIO_FIELD_BEEP_PROFILE, 1) == 1 &&
                  a.beep_profile == UI_AUDIO_BEEP_PROFILE_OFF,
              "step beep_profile wraps forwards");
        a.quality = UI_AUDIO_QUALITY_HIGH;
        CHECK(ui_audio_step_value(&a, UI_AUDIO_FIELD_QUALITY, 1) == 1 &&
                  a.quality == UI_AUDIO_QUALITY_AUTO,
              "step quality wraps");
        a.mute_unfocused = 1u;
        CHECK(ui_audio_step_value(&a, UI_AUDIO_FIELD_MUTE_UNFOCUSED, -1) == 1 &&
                  a.mute_unfocused == 0u,
              "step mute toggle");
        a = b;
        CHECK(ui_audio_step_value(&a, UI_AUDIO_FIELD_OVERSAMPLING, 1) == 1 &&
                  a.oversampling == UI_AUDIO_OVERSAMPLING_X2,
              "step oversampling Auto -> x2");
        CHECK(ui_audio_step_value(&a, UI_AUDIO_FIELD_OVERSAMPLING, -1) == 1 &&
                  a.oversampling == UI_AUDIO_OVERSAMPLING_AUTO,
              "step oversampling x2 -> Auto");
        a.oversampling = UI_AUDIO_OVERSAMPLING_X8;
        CHECK(ui_audio_step_value(&a, UI_AUDIO_FIELD_OVERSAMPLING, 1) == 1 &&
                  a.oversampling == UI_AUDIO_OVERSAMPLING_AUTO,
              "step oversampling x8 wraps to Auto");
    }
}

static void test_json(void) {
    ui_audio_settings s, out;
    char buf[2048];
    char err[128];
    size_t len = 0u;
    ui_audio_defaults(&s);
    s.enabled = 0u;
    s.master = 45u;
    s.motors = 85u;
    s.props = 65u;
    s.wind = 20u;
    s.beeps = 95u;
    s.beep_profile = UI_AUDIO_BEEP_PROFILE_BLHELI_S;
    s.quality = UI_AUDIO_QUALITY_HIGH;
    s.mute_unfocused = 0u;
    s.oversampling = UI_AUDIO_OVERSAMPLING_X4;
    CHECK(app_audio_build_json(&s, buf, sizeof(buf), &len) == 0 && len > 50u, "build json");
    CHECK(strstr(buf, "\"format_version\": 1") != NULL &&
              strstr(buf, "\"$schema\": \"urn:fuckpv:schema:settings_audio:v1\"") != NULL &&
              strstr(buf, "\"enabled\": false") != NULL &&
              strstr(buf, "\"master\": 45") != NULL &&
              strstr(buf, "\"motors\": 85") != NULL &&
              strstr(buf, "\"props\": 65") != NULL &&
              strstr(buf, "\"rotors\"") == NULL &&
              strstr(buf, "\"beep_profile\": \"blheli_s\"") != NULL &&
              strstr(buf, "\"quality\": \"high\"") != NULL &&
              strstr(buf, "\"oversampling\": \"x4\"") != NULL &&
              strstr(buf, "\"format_version\": 1") != NULL &&
              strstr(buf, "\"mute_unfocused\": false") != NULL,
          "json contents (motors/props/oversampling, no rotors)");
    CHECK(app_audio_parse_json(buf, &out, err, sizeof(err)) == 0, "parse roundtrip");
    CHECK(memcmp(&s, &out, sizeof(s)) == 0, "json roundtrip equal");
    CHECK(app_audio_parse_json("{\"format_version\": 1, \"audio\": {\"master\": 33, "
                               "\"unknown_future\": [1, 2, 3], \"quality\": \"medium\"}}",
                               &out, err, sizeof(err)) == 0,
          "parse partial + unknown fields");
    CHECK(out.master == 35u && out.motors == 70u && out.props == 100u && out.wind == 60u &&
              out.beeps == 80u && out.enabled == 1u &&
              out.beep_profile == UI_AUDIO_BEEP_PROFILE_BLUEJAY &&
              out.quality == UI_AUDIO_QUALITY_MEDIUM && out.mute_unfocused == 1u &&
              out.oversampling == UI_AUDIO_OVERSAMPLING_AUTO,
          "partial defaults + clamp 33->35 + unknown ignored (oversampling auto legacy)");
    CHECK(app_audio_parse_json("{\"format_version\": 1, \"master\": -5, \"rotors\": 500, "
                               "\"beep_profile\": \"off\", \"quality\": 1, \"enabled\": 0}",
                               &out, err, sizeof(err)) == 0,
          "parse legacy flat object");
    CHECK(out.master == 0u && out.motors == 100u && out.props == 100u &&
              out.beep_profile == UI_AUDIO_BEEP_PROFILE_OFF &&
              out.quality == UI_AUDIO_QUALITY_LOW && out.enabled == 0u,
          "legacy flat values");
    /* T-262: миграция старого ключа rotors -> motors+props. */
    CHECK(app_audio_parse_json("{\"format_version\": 1, \"audio\": {\"rotors\": 85}}", &out, err,
                               sizeof(err)) == 0,
          "migrate rotors JSON");
    CHECK(out.motors == 85u && out.props == 85u, "rotors fallback to both motors and props");
    CHECK(app_audio_parse_json("{\"format_version\": 1, \"audio\": {\"motors\": 60, "
                               "\"rotors\": 85}}",
                               &out, err, sizeof(err)) == 0 &&
              out.motors == 60u && out.props == 85u,
          "only motors present -> props falls back to rotors");
    CHECK(app_audio_parse_json("{\"format_version\": 1, \"audio\": {\"props\": 40, "
                               "\"rotors\": 85}}",
                               &out, err, sizeof(err)) == 0 &&
              out.motors == 85u && out.props == 40u,
          "only props present -> motors falls back to rotors");
    CHECK(app_audio_parse_json("{\"format_version\": 1, \"audio\": {\"motors\": 60}}", &out, err,
                               sizeof(err)) == 0 &&
              out.motors == 60u && out.props == 100u,
          "only motors without rotors -> props default 100");
    CHECK(app_audio_parse_json("{\"format_version\": 1, \"audio\": {\"motors\": 60, "
                               "\"props\": 20, \"rotors\": 85}}",
                               &out, err, sizeof(err)) == 0 &&
              out.motors == 60u && out.props == 20u,
          "new motors/props win over legacy rotors");
    CHECK(app_audio_parse_json("{\"format_version\": 1, \"bogus\": true}", &out, err,
                               sizeof(err)) == 0,
          "old json without fields accepted");
    CHECK(app_audio_parse_json("{\"format_version\": 1, \"audio\": {\"oversampling\": \"x8\"}}",
                               &out, err, sizeof(err)) == 0 &&
              out.oversampling == UI_AUDIO_OVERSAMPLING_X8,
          "parse oversampling x8");
    CHECK(app_audio_parse_json("{\"format_version\": 1, \"audio\": {\"oversampling\": 2}}",
                               &out, err, sizeof(err)) == 0 &&
              out.oversampling == UI_AUDIO_OVERSAMPLING_X2 &&
              app_audio_parse_json("{\"format_version\": 1, \"audio\": {\"oversampling\": \"bogus\"}}",
                                   &out, err, sizeof(err)) == 0 &&
              out.oversampling == UI_AUDIO_OVERSAMPLING_AUTO,
          "parse oversampling numeric x2 / unknown -> auto");
    CHECK(app_audio_parse_json("{\"format_version\": 2, \"audio\": {}}", &out, err,
                               sizeof(err)) == -1,
          "unsupported format_version rejected");
    {
        ui_audio_settings keep;
        ui_audio_defaults(&keep);
        keep.master = 55u;
        out = keep;
        CHECK(app_audio_parse_json("{\"format_version\": 1, \"audio\": {", &out, err,
                                   sizeof(err)) == -1,
              "malformed JSON rejected");
        CHECK(memcmp(&out, &keep, sizeof(keep)) == 0, "parse error leaves out unchanged");
        CHECK(app_audio_parse_json("{\"format_version\": 1, \"audio\": \"nope\"}", &out, err,
                                   sizeof(err)) == -1,
              "invalid audio object rejected");
    }
}

static void test_files_and_state(void) {
    const char *path = "test_app_audio_tmp_settings_audio.json";
    const char *gfx_path = "test_app_audio_tmp_settings_graphics.json";
    char warn[256];
    char err[160];
    ui_audio_settings s, out;
    app_audio_state as;
    int rc;

    remove(path);
    remove(gfx_path);
    /* missing file -> defaults */
    ui_audio_defaults(&out);
    out.master = 5u;
    CHECK(app_audio_load_file(&out, path, warn, sizeof(warn)) == 0 && out.master == 70u,
          "missing audio file -> defaults");
    CHECK(write_file_raw(gfx_path, "{\"keep\": true}\n") == 0, "write gfx sentinel");

    /* save/load roundtrip, graphics file untouched */
    app_audio_init(&as, path, 0);
    ui_audio_defaults(&s);
    s.master = 55u;
    s.wind = 35u;
    s.beep_profile = UI_AUDIO_BEEP_PROFILE_OFF;
    s.quality = UI_AUDIO_QUALITY_MEDIUM;
    s.mute_unfocused = 0u;
    s.oversampling = UI_AUDIO_OVERSAMPLING_X8;
    CHECK(app_audio_set(&as, &s) == 1 && as.dirty == 1 && as.rev == 1u, "state set changed");
    CHECK(app_audio_set(&as, &s) == 0 && as.rev == 1u, "state set equal no rev");
    CHECK(app_audio_save(&as, err, sizeof(err)) == 0 && as.saves == 1u && as.loaded == 1 &&
              as.dirty == 0,
          "state save");
    {
        char *txt = read_file_raw(path);
        CHECK(txt != NULL && strstr(txt, "\"master\": 55") != NULL &&
                  strstr(txt, "\"beep_profile\": \"off\"") != NULL &&
                  strstr(txt, "\"oversampling\": \"x8\"") != NULL &&
                  strstr(txt, "\"format_version\": 1") != NULL,
              "saved audio file contents");
        free(txt);
    }
    {
        char *g = read_file_raw(gfx_path);
        CHECK(g != NULL && strcmp(g, "{\"keep\": true}\n") == 0,
              "audio save does not touch settings_graphics.json");
        free(g);
    }
    app_audio_init(&as, path, 0);
    CHECK(app_audio_load(&as, err, sizeof(err)) == 1 && as.loaded == 1 && as.corrupt == 0,
          "state load ok");
    CHECK(as.s.master == 55u && as.s.wind == 35u &&
              as.s.beep_profile == UI_AUDIO_BEEP_PROFILE_OFF &&
              as.s.quality == UI_AUDIO_QUALITY_MEDIUM && as.s.mute_unfocused == 0u,
          "state load roundtrip");

    /* corrupt file -> defaults in memory, file kept, not overwritten */
    CHECK(write_file_raw(path, "{broken json") == 0, "write corrupt audio");
    app_audio_init(&as, path, 0);
    rc = app_audio_load(&as, err, sizeof(err));
    CHECK(rc == -1 && as.corrupt == 1 && as.loaded == 0 && as.warn[0] != '\0',
          "corrupt audio detected");
    CHECK(as.s.master == 70u && as.s.enabled == 1u, "corrupt -> defaults in memory");
    CHECK(app_audio_save(&as, err, sizeof(err)) == 0 && as.saves == 0u,
          "corrupt save skipped without dirty");
    {
        char *txt = read_file_raw(path);
        CHECK(txt != NULL && strcmp(txt, "{broken json") == 0,
              "corrupt audio file kept untouched");
        free(txt);
    }
    ui_audio_defaults(&s);
    s.master = 90u;
    CHECK(app_audio_set(&as, &s) == 1 && as.dirty == 1, "explicit change over corrupt");
    CHECK(app_audio_save(&as, err, sizeof(err)) == 0 && as.saves == 1u && as.corrupt == 0,
          "explicit change overwrites corrupt with valid JSON");
    {
        char *txt = read_file_raw(path);
        CHECK(txt != NULL && strstr(txt, "\"master\": 90") != NULL, "new valid audio file");
        free(txt);
    }

    /* disabled / --no-save: no read, no write */
    remove(path);
    app_audio_init(&as, path, 1);
    CHECK(app_audio_load(&as, err, sizeof(err)) == 0 && as.s.master == 70u && as.loaded == 0,
          "disabled load -> defaults");
    CHECK(app_audio_set(&as, &s) == 1, "disabled set in memory");
    CHECK(app_audio_save(&as, err, sizeof(err)) == 0 && as.saves == 0u, "disabled save noop");
    {
        FILE *f = fopen(path, "rb");
        CHECK(f == NULL, "disabled save does not create file");
        if (f)
            fclose(f);
    }
    {
        char *txt = read_file_raw(gfx_path);
        CHECK(txt != NULL && strcmp(txt, "{\"keep\": true}\n") == 0,
              "audio tests leave graphics file intact");
        free(txt);
    }
    remove(path);
    remove(gfx_path);
}

static int g_cb_count = 0;
static ui_audio_settings g_cb_last;

static void audio_cb(void *user, const ui_audio_settings *s) {
    int *cnt = (int *)user;
    if (cnt)
        (*cnt)++;
    if (s)
        g_cb_last = *s;
}

static void test_callback_and_fields(void) {
    app_audio_state as;
    app_audio_init(&as, "test_app_audio_cb.json", 1);
    g_cb_count = 0;
    memset(&g_cb_last, 0, sizeof(g_cb_last));
    app_audio_set_callback(&as, audio_cb, &g_cb_count);
    CHECK(app_audio_step_field(&as, UI_AUDIO_FIELD_MOTORS, -1) == 1, "step_field motors");
    CHECK(g_cb_count == 1 && g_cb_last.motors == 65u && g_cb_last.props == 100u &&
              as.s.motors == 65u && as.s.props == 100u,
          "change callback fired with new settings (motors only)");
    CHECK(app_audio_step_field(&as, UI_AUDIO_FIELD_PROPS, -1) == 1 && g_cb_count == 2,
          "second change callback (props)");
    CHECK(g_cb_last.motors == 65u && g_cb_last.props == 95u, "motors/props independent");
    CHECK(app_audio_step_field(&as, 99u, 1) == 0 && g_cb_count == 2, "invalid field ignored");
    CHECK(app_audio_step_field(&as, UI_AUDIO_FIELD_PROPS, 0) == 0 && g_cb_count == 2,
          "zero dir ignored");
    CHECK(app_audio_get(&as) != NULL && app_audio_get(&as)->motors == as.s.motors &&
              app_audio_get(&as)->props == as.s.props,
          "getter returns current mirror");
}

int main(void) {
    test_defaults_and_clamp();
    test_json();
    test_files_and_state();
    test_callback_and_fields();
    if (fails != 0) {
        printf("test_app_audio: %d failure(s) of %d checks\n", fails, checks);
        return 1;
    }
    printf("test_app_audio: OK (%d checks)\n", checks);
    return 0;
}
