/* test_platform_hid.c — unit-тесты platform_hid (T-073).
 *
 * Работает с виртуальным/инъекционным бэкендом (без SDL) на всех платформах:
 * JSON-профиль, калибровка, кривые/свитчи/RC, SPSC-очередь и переполнение,
 * политика тика (ZOH/coalesce/failsafe), реплей, клавиатурный fallback,
 * статус/события, детерминизм. Публичный контракт — include/mt_api/platform_hid.h.
 */
#include "mt_api/platform_hid.h"
#include "platform_hid_internal.h"

#include <stdio.h>
#include <string.h>

static int g_checks = 0;
static int g_fails = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        g_checks++;                                                                                \
        if (!(cond)) {                                                                             \
            g_fails++;                                                                             \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                 \
        }                                                                                          \
    } while (0)

static float make_nan(void) {
    union {
        uint32_t u;
        float f;
    } v;
    v.u = 0x7FC00000u;
    return v.f;
}

static int feq(float a, float b, float eps) {
    float d = a - b;
    if (d < 0) {
        d = -d;
    }
    return d <= eps;
}

static const char *k_profile_json =
    "{\n"
    "  \"$schema\": \"urn:fuckpv:schema:input_profile:v1\",\n"
    "  \"format_version\": 1,\n"
    "  \"profile\": {\n"
    "    \"name\": \"elrs-edgetx-classic\",\n"
    "    \"backend\": \"auto\",\n"
    "    \"match\": {\"vendor_id\": 0, \"product_id\": 0, \"usage_page\": 1, "
    "\"usage\": 5, \"report_id\": 0, \"report_size\": 19},\n"
    "    \"report\": {\"report_id\": 0, \"report_size\": 19, \"prefer_descriptor\": true,\n"
    "      \"layout_override\": {\"button_offset\": 0, \"button_count\": 24,\n"
    "        \"axes\": [\n"
    "          {\"usage\": 48, \"bit_offset\": 24, \"bit_size\": 16, \"logical_min\": 0, "
    "\"logical_max\": 2047, \"flags\": 0},\n"
    "          {\"usage\": 49, \"bit_offset\": 40, \"bit_size\": 16, \"logical_min\": 0, "
    "\"logical_max\": 2047, \"flags\": 0},\n"
    "          {\"usage\": 50, \"bit_offset\": 56, \"bit_size\": 16, \"logical_min\": 0, "
    "\"logical_max\": 2047, \"flags\": 0},\n"
    "          {\"usage\": 51, \"bit_offset\": 72, \"bit_size\": 16, \"logical_min\": 0, "
    "\"logical_max\": 2047, \"flags\": 0},\n"
    "          {\"usage\": 52, \"bit_offset\": 88, \"bit_size\": 16, \"logical_min\": 0, "
    "\"logical_max\": 2047, \"flags\": 0},\n"
    "          {\"usage\": 53, \"bit_offset\": 104, \"bit_size\": 16, \"logical_min\": 0, "
    "\"logical_max\": 2047, \"flags\": 0},\n"
    "          {\"usage\": 54, \"bit_offset\": 120, \"bit_size\": 16, \"logical_min\": 0, "
    "\"logical_max\": 2047, \"flags\": 0},\n"
    "          {\"usage\": 55, \"bit_offset\": 136, \"bit_size\": 16, \"logical_min\": 0, "
    "\"logical_max\": 2047, \"flags\": 0}\n"
    "        ]}},\n"
    "    \"poll_hz\": 1000,\n"
    "    \"channel_map\": \"AETR\",\n"
    "    \"channel_count\": 8,\n"
    "    \"switch_count\": 3,\n"
    "    \"failsafe_timeout_ms\": 50,\n"
    "    \"failsafe_hold_aux\": true,\n"
    "    \"failsafe_throttle\": 0,\n"
    "    \"channels\": [\n"
    "      {\"channel\": 0, \"role\": \"roll\", \"src_axis\": 0, \"min\": 0, \"center\": "
    "1024, \"max\": 2047, \"invert\": false, \"deadband\": 0.01, \"expo\": 0.0, "
    "\"rate\": 1.0, \"trim\": 0.0},\n"
    "      {\"channel\": 1, \"role\": \"pitch\", \"src_axis\": 1, \"min\": 0, \"center\": "
    "1024, \"max\": 2047, \"invert\": false, \"deadband\": 0.01, \"expo\": 0.0, "
    "\"rate\": 1.0, \"trim\": 0.0},\n"
    "      {\"channel\": 2, \"role\": \"throttle\", \"src_axis\": 2, \"min\": 0, "
    "\"center\": 1024, \"max\": 2047, \"invert\": false, \"deadband\": 0.0, "
    "\"expo\": 0.0, \"rate\": 1.0, \"trim\": 0.0},\n"
    "      {\"channel\": 3, \"role\": \"yaw\", \"src_axis\": 3, \"min\": 0, \"center\": "
    "1024, \"max\": 2047, \"invert\": false, \"deadband\": 0.01, \"expo\": 0.0, "
    "\"rate\": 1.0, \"trim\": 0.0}\n"
    "    ],\n"
    "    \"switches\": [\n"
    "      {\"name\": \"arm\", \"source\": \"axis\", \"index\": 4, \"positions\": 2, "
    "\"threshold_milli\": [-350, 350], \"aux_channel\": 0, \"flags\": 0},\n"
    "      {\"name\": \"mode\", \"source\": \"axis\", \"index\": 5, \"positions\": 3, "
    "\"threshold_milli\": [-350, 350], \"aux_channel\": 1, \"flags\": 0},\n"
    "      {\"name\": \"beeper\", \"source\": \"axis\", \"index\": 6, \"positions\": 2, "
    "\"threshold_milli\": [-350, 350], \"aux_channel\": 2, \"flags\": 0}\n"
    "    ]\n"
    "  }\n"
    "}\n";

static void test_profile_json(void) {
    hid_profile p;
    hid_profile def;
    char err[256];
    int rc;
    const char *bad1 = "{\"format_version\": 2, \"profile\": {}}";
    const char *bad2 = "{\"profile\": {}}";
    const char *bad3 = "{\"format_version\": 1, \"profile\": {\"backend\": \"bad\"}}";
    const char *bad4 = "{\"format_version\": 1, \"profile\": {\"channels\": [{\"channel\": 0, "
                       "\"deadband\": 0.75}]}}";
    const char *bad5 = "{\"format_version\": 1, \"profile\": {\"channels\": [{\"channel\": 0, "
                       "\"rate\": 0.05}]}}";
    const char *bad6 = "{\"format_version\": 1, \"profile\": {\"channels\": [{\"channel\": 0, "
                       "\"trim\": 0.9}]}}";
    const char *bad7 = "{\"format_version\": 1, \"profile\": {\"switches\": [{\"name\": \"a\", "
                       "\"source\": \"axis\", \"index\": 1, \"positions\": 4}]}}";
    const char *bad8 = "{\"format_version\": 1, \"profile\": {\"switches\": [{\"name\": \"a\", "
                       "\"source\": \"axis\", \"index\": 1, \"positions\": 2, "
                       "\"threshold_milli\": [2000, 0]}]}}";
    const char *bad9 =
        "{\"format_version\": 1, \"profile\": {\"report\": {\"layout_override\": "
        "{\"axes\": [{\"usage\": 48, \"bit_offset\": 0, \"bit_size\": 16, \"logical_min\": 0, "
        "\"logical_max\": 2047}]}}, \"channels\": [{\"channel\": 0, \"src_axis\": 0, "
        "\"min\": 5000}]}}";
    const char *bad10 = "{\"format_version\": 1,";

    memset(&p, 0, sizeof(p));
    rc = hid_profile_from_json(k_profile_json, strlen(k_profile_json), &p, err, sizeof(err));
    CHECK(rc == 0);
    CHECK(err[0] == '\0');
    CHECK(p.struct_size == sizeof(hid_profile));
    CHECK(p.format_version == 1u);
    CHECK(strcmp(p.name, "elrs-edgetx-classic") == 0);
    CHECK(p.backend == HID_BACKEND_AUTO);
    CHECK(p.usage_page == 1u && p.usage == 5u);
    CHECK(p.report_size == 19u && p.report_id == 0u);
    CHECK(p.layout.axis_count == 8u);
    CHECK(p.layout.button_offset == 0u && p.layout.button_count == 24u);
    CHECK(p.layout.axis[0].usage == 48u && p.layout.axis[7].usage == 55u);
    CHECK(p.layout.axis[3].bit_offset == 72u && p.layout.axis[3].bit_size == 16u);
    CHECK(p.layout.axis[0].logical_min == 0 && p.layout.axis[0].logical_max == 2047);
    CHECK(p.channel_count == 8u && p.switch_count == 3u);
    CHECK(p.channel_map == HID_CHMAP_AETR);
    CHECK(p.poll_hz == 1000u && p.failsafe_timeout_ms == 50u);
    CHECK(p.failsafe_hold_aux == 1u && p.failsafe_throttle == 0u);
    CHECK(p.src_axis[0] == 0u && p.src_axis[3] == 3u && p.src_axis[4] == 0xFFu);
    CHECK(feq(p.min[0], -1.0f, 1e-6f));
    CHECK(feq(p.max[0], 1.0f, 1e-6f));
    CHECK(feq(p.center[0], (1024.0f / 2047.0f) * 2.0f - 1.0f, 1e-5f));
    CHECK(feq(p.deadband[0], 0.01f, 1e-6f));
    CHECK(feq(p.rate[0], 1.0f, 1e-6f));
    CHECK(p.invert[0] == 0u);
    CHECK(strcmp(p.switches[0].name, "arm") == 0);
    CHECK(p.switches[0].source == 0u && p.switches[0].index == 4u);
    CHECK(p.switches[0].positions == 2u && p.switches[0].aux_channel == 0u);
    CHECK(p.switches[0].threshold_milli[0] == -350 && p.switches[0].threshold_milli[1] == 350);
    CHECK(p.switches[1].positions == 3u && p.switches[1].aux_channel == 1u);

    err[0] = 'x';
    CHECK(hid_profile_from_json(NULL, 0, &p, err, sizeof(err)) < 0);
    CHECK(err[0] != '\0');
    CHECK(hid_profile_from_json(k_profile_json, strlen(k_profile_json), NULL, err, sizeof(err)) <
          0);
    CHECK(hid_profile_from_json(bad1, strlen(bad1), &p, err, sizeof(err)) < 0);
    CHECK(hid_profile_from_json(bad2, strlen(bad2), &p, err, sizeof(err)) < 0);
    CHECK(hid_profile_from_json(bad3, strlen(bad3), &p, err, sizeof(err)) < 0);
    CHECK(hid_profile_from_json(bad4, strlen(bad4), &p, err, sizeof(err)) < 0);
    CHECK(hid_profile_from_json(bad5, strlen(bad5), &p, err, sizeof(err)) < 0);
    CHECK(hid_profile_from_json(bad6, strlen(bad6), &p, err, sizeof(err)) < 0);
    CHECK(hid_profile_from_json(bad7, strlen(bad7), &p, err, sizeof(err)) < 0);
    CHECK(hid_profile_from_json(bad8, strlen(bad8), &p, err, sizeof(err)) < 0);
    CHECK(hid_profile_from_json(bad9, strlen(bad9), &p, err, sizeof(err)) < 0);
    CHECK(hid_profile_from_json(bad10, strlen(bad10), &p, err, sizeof(err)) < 0);
    CHECK(err[0] != '\0');

    hid__default_profile(&def);
    CHECK(def.struct_size == sizeof(hid_profile));
    CHECK(def.channel_count >= 1u && def.channel_count <= 16u);
    CHECK(hid__validate_profile(&def) == 0);
}

static void test_pure_math(void) {
    hid_profile p;
    mt_input_sample raw;
    float out[16];
    float out2[16];
    float axes[8];
    uint32_t sw;
    mt_input_tick_sample ts;
    mt_rc_frame rc;
    int i;

    hid__default_profile(&p);
    p.channel_count = 8u;
    for (i = 0; i < 16; i++) {
        p.min[i] = 0.0f;
        p.max[i] = 0.0f;
        p.center[i] = 0.0f;
        p.deadband[i] = 0.0f;
        p.expo[i] = 0.0f;
        p.rate[i] = 0.0f;
        p.trim[i] = 0.0f;
        p.invert[i] = 0u;
    }

    memset(&raw, 0, sizeof(raw));
    raw.ch[0] = 0.0f;
    raw.ch[1] = 1.0f;
    raw.ch[2] = -1.0f;
    raw.ch[3] = 0.5f;
    hid_apply_profile(&p, &raw, out);
    CHECK(feq(out[0], 0.0f, 1e-7f));
    CHECK(feq(out[1], 1.0f, 1e-7f));
    CHECK(feq(out[2], -1.0f, 1e-7f));
    CHECK(feq(out[3], 0.5f, 1e-7f));
    CHECK(feq(out[4], 0.0f, 1e-7f));

    /* deadband */
    p.deadband[0] = 0.1f;
    raw.ch[0] = 0.05f;
    hid_apply_profile(&p, &raw, out);
    CHECK(feq(out[0], 0.0f, 1e-7f));
    raw.ch[0] = 0.5f;
    hid_apply_profile(&p, &raw, out);
    CHECK(feq(out[0], (0.5f - 0.1f) / 0.9f, 1e-6f));
    p.deadband[0] = 0.0f;

    /* expo: x*(1-e)+x^3*e, e=1 -> x^3 */
    p.expo[0] = 1.0f;
    raw.ch[0] = 0.5f;
    hid_apply_profile(&p, &raw, out);
    CHECK(feq(out[0], 0.125f, 1e-6f));
    p.expo[0] = 0.0f;

    /* rate & trim & clamp */
    p.rate[0] = 2.0f;
    raw.ch[0] = 0.75f;
    hid_apply_profile(&p, &raw, out);
    CHECK(feq(out[0], 1.0f, 1e-7f));
    p.trim[0] = -0.25f;
    raw.ch[0] = 0.5f;
    hid_apply_profile(&p, &raw, out);
    CHECK(feq(out[0], 0.75f, 1e-6f));
    p.trim[0] = 0.5f;
    raw.ch[0] = 0.75f;
    hid_apply_profile(&p, &raw, out);
    CHECK(feq(out[0], 1.0f, 1e-7f));
    p.rate[0] = 0.0f;
    p.trim[0] = 0.0f;

    /* invert */
    p.invert[0] = 1u;
    raw.ch[0] = 0.25f;
    hid_apply_profile(&p, &raw, out);
    CHECK(feq(out[0], -0.25f, 1e-7f));
    p.invert[0] = 0u;

    /* split-scale min/center/max */
    p.min[0] = -0.8f;
    p.center[0] = 0.2f;
    p.max[0] = 0.9f;
    raw.ch[0] = 0.2f;
    hid_apply_profile(&p, &raw, out);
    CHECK(feq(out[0], 0.0f, 1e-6f));
    raw.ch[0] = -0.8f;
    hid_apply_profile(&p, &raw, out);
    CHECK(feq(out[0], -1.0f, 1e-6f));
    raw.ch[0] = 0.9f;
    hid_apply_profile(&p, &raw, out);
    CHECK(feq(out[0], 1.0f, 1e-6f));
    p.min[0] = 0.0f;
    p.center[0] = 0.0f;
    p.max[0] = 0.0f;

    /* NaN -> 0, детерминизм */
    raw.ch[0] = make_nan();
    hid_apply_profile(&p, &raw, out);
    CHECK(feq(out[0], 0.0f, 1e-7f));
    raw.ch[0] = 0.3f;
    hid_apply_profile(&p, &raw, out);
    hid_apply_profile(&p, &raw, out2);
    CHECK(memcmp(out, out2, sizeof(out)) == 0);

    /* свитчи: 3-поз axis, 2-поз axis, button, invert */
    hid__default_profile(&p);
    p.switch_count = 3u;
    memset(p.switches, 0, sizeof(p.switches));
    p.switches[0].source = 0u;
    p.switches[0].index = 4u;
    p.switches[0].positions = 3u;
    p.switches[0].threshold_milli[0] = -300;
    p.switches[0].threshold_milli[1] = 300;
    p.switches[0].aux_channel = 0u;
    strcpy(p.switches[0].name, "mode");
    p.switches[1].source = 0u;
    p.switches[1].index = 5u;
    p.switches[1].positions = 2u;
    p.switches[1].threshold_milli[0] = 0;
    p.switches[1].threshold_milli[1] = 0;
    p.switches[1].aux_channel = 1u;
    p.switches[1].flags = 1u;
    strcpy(p.switches[1].name, "arm");
    p.switches[2].source = 1u;
    p.switches[2].index = 3u;
    p.switches[2].positions = 2u;
    p.switches[2].threshold_milli[0] = 0;
    p.switches[2].threshold_milli[1] = 0;
    p.switches[2].aux_channel = 2u;
    strcpy(p.switches[2].name, "beeper");
    memset(axes, 0, sizeof(axes));
    axes[4] = -1.0f;
    axes[5] = 1.0f;
    sw = hid_eval_switches(&p, axes, 0u);
    CHECK((sw & 3u) == 0u);
    CHECK(((sw >> 2) & 3u) == 0u);
    CHECK(((sw >> 4) & 3u) == 0u);
    axes[4] = 0.0f;
    sw = hid_eval_switches(&p, axes, 0u);
    CHECK(((sw >> 0) & 3u) == 1u);
    axes[4] = 1.0f;
    axes[5] = -1.0f;
    sw = hid_eval_switches(&p, axes, 0u);
    CHECK(((sw >> 0) & 3u) == 2u);
    CHECK(((sw >> 2) & 3u) == 1u);
    sw = hid_eval_switches(&p, axes, 1u << 3);
    CHECK(((sw >> 4) & 3u) == 1u);
    sw = hid_eval_switches(&p, axes, 0u);
    CHECK(((sw >> 4) & 3u) == 0u);

    /* aux channels из свитчей: -1/0/+1, 2-поз. 0->-1, 1->+1 */
    memset(&raw, 0, sizeof(raw));
    raw.switches = sw;
    hid_apply_profile(&p, &raw, out);
    CHECK(feq(out[4], 1.0f, 1e-7f));  /* mode: pos 2 -> +1 */
    CHECK(feq(out[5], 1.0f, 1e-7f));  /* arm invert: pos 0 -> 2-поз 1 -> +1 */
    CHECK(feq(out[6], -1.0f, 1e-7f)); /* beeper: pos 0 -> -1 */

    /* hid_to_rc: AETR -> [Roll,Pitch,Yaw,Throttle], half-away, clamp */
    memset(&ts, 0, sizeof(ts));
    ts.ch[0] = 0.5f;  /* Roll 1750 */
    ts.ch[1] = -0.5f; /* Pitch 1250 */
    ts.ch[2] = 1.0f;  /* Throttle 2000 */
    ts.ch[3] = 0.0f;  /* Yaw 1500 */
    ts.ch[4] = -1.0f;
    ts.ch[5] = 0.0f;
    ts.ch[6] = 1.0f;
    ts.ch[7] = 0.25f;
    ts.channel_count = 8u;
    hid_to_rc(&ts, &rc);
    CHECK(rc.channel_count == 16u);
    CHECK(rc.rc_us[0] == 1750u);
    CHECK(rc.rc_us[1] == 1250u);
    CHECK(rc.rc_us[2] == 1500u);
    CHECK(rc.rc_us[3] == 2000u);
    CHECK(rc.rc_us[4] == 1000u);
    CHECK(rc.rc_us[5] == 1500u);
    CHECK(rc.rc_us[6] == 2000u);
    CHECK(rc.switch_state[0] == 0u);
    CHECK(rc.switch_state[1] == 1u);
    CHECK(rc.switch_state[2] == 2u);
    CHECK(rc.switch_state[3] == 0xFFu);
    CHECK(rc.switch_state[4] == 0xFFu);
    CHECK(rc.switch_state[15] == 0xFFu);
    ts.ch[0] = 5.0f;
    ts.ch[1] = -5.0f;
    hid_to_rc(&ts, &rc);
    CHECK(rc.rc_us[0] == 2000u);
    CHECK(rc.rc_us[1] == 1000u);
    /* half-away: ch = 0.001 -> 0.5 -> 1 */
    ts.ch[0] = 0.001f;
    hid_to_rc(&ts, &rc);
    CHECK(rc.rc_us[0] == 1501u);
    ts.ch[3] = make_nan();
    hid_to_rc(&ts, &rc);
    CHECK(rc.rc_us[2] == 1500u);
}

static void test_descriptor_parse(void) {
    /* EdgeTX Classic: 24 buttons (3 B) + 8 осей 16 бит 0..2047 (16 B) = 19 B. */
    static const uint8_t desc[] = {
        0x05, 0x01, /* Usage Page (Generic Desktop) */
        0x09, 0x05, /* Usage (Game Pad) */
        0xA1, 0x01, /* Collection (Application) */
        0x05, 0x09, /* Usage Page (Button) */
        0x19, 0x01, /* Usage Minimum (1) */
        0x29, 0x18, /* Usage Maximum (24) */
        0x15, 0x00, /* Logical Minimum (0) */
        0x25, 0x01, /* Logical Maximum (1) */
        0x95, 0x18, /* Report Count (24) */
        0x75, 0x01, /* Report Size (1) */
        0x81, 0x02, /* Input (Data, Variable, Absolute) */
        0x05, 0x01, /* Usage Page (Generic Desktop) */
        0x09, 0x30, /* Usage (X) */
        0x09, 0x31, 0x09, 0x32, 0x09, 0x33, 0x09, 0x34,
        0x09, 0x35, 0x09, 0x36, 0x09, 0x37, 0x15, 0x00, /* Logical Minimum (0) */
        0x26, 0xFF, 0x07,                               /* Logical Maximum (2047) */
        0x95, 0x08,                                     /* Report Count (8) */
        0x75, 0x10,                                     /* Report Size (16) */
        0x81, 0x02,                                     /* Input (Data, Variable, Absolute) */
        0xC0                                            /* End Collection */
    };
    hid_report_layout layout;
    uint8_t payload[19];
    hid_raw_sample r;
    int rc;

    rc = hid__parse_report_descriptor(desc, sizeof(desc), &layout);
    CHECK(rc == 0);
    CHECK(layout.report_id == 0u);
    CHECK(layout.button_offset == 0u);
    CHECK(layout.button_count == 24u);
    CHECK(layout.axis_count == 8u);
    CHECK(layout.axis[0].usage == 0x30u);
    CHECK(layout.axis[7].usage == 0x37u);
    CHECK(layout.axis[0].bit_offset == 24u);
    CHECK(layout.axis[7].bit_offset == 136u);
    CHECK(layout.axis[0].bit_size == 16u);
    CHECK(layout.axis[0].logical_min == 0);
    CHECK(layout.axis[0].logical_max == 2047);

    memset(payload, 0, sizeof(payload));
    payload[0] = 0x05u; /* кнопки 1 и 3 */
    payload[3] = 0x00u;
    payload[4] = 0x04u; /* ось 0 = 0x0400 = 1024 (bytes 3,4) */
    payload[17] = 0xFFu;
    payload[18] = 0x07u; /* ось 7 = 0x07FF = 2047 */
    hid__extract_report_sample(&layout, payload, sizeof(payload), &r);
    CHECK(r.axis_count == 8u);
    CHECK(r.button_count == 24u);
    CHECK(r.report_len == 19u);
    CHECK(r.axis_raw[0] == 1024);
    CHECK(r.axis_raw[7] == 2047);
    CHECK(r.axis_raw[1] == 0);
    CHECK(r.buttons == 0x05u);

    CHECK(hid__parse_report_descriptor(desc, 4, &layout) < 0);
    CHECK(hid__parse_report_descriptor(NULL, 0, &layout) < 0);
}

static int open_replay(void) {
    hid_device_config cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = sizeof(cfg);
    cfg.backend = HID_BACKEND_REPLAY;
    cfg.poll_hz = 1000;
    cfg.channels = 16;
    return hid_open(HID_DEVICE_ANY, &cfg);
}

static hid_raw_sample make_raw(int32_t a0, int32_t a1, int32_t a2, int32_t a3) {
    hid_raw_sample r;
    int i;
    memset(&r, 0, sizeof(r));
    r.axis_count = 8u;
    r.button_count = 24u;
    r.report_len = 19u;
    for (i = 0; i < 8; i++) {
        r.axis_raw[i] = 1024;
    }
    r.axis_raw[0] = a0;
    r.axis_raw[1] = a1;
    r.axis_raw[2] = a2;
    r.axis_raw[3] = a3;
    return r;
}

/* T-250: переключение источника web (keyboard fallback -> WebHID) не должно
 * отдавать ложный failsafe-сэмпл с AUX1=0 при переоткрытии, иначе Betaflight
 * снимает ARM/ставит arm_latch. Hold сохраняется только по явному запросу. */
static void test_t250_reopen_preserves_hold(void) {
    hid_profile p;
    hid_report_layout layout;
    hid_raw_sample r;
    mt_input_tick_sample s;
    int i;

    hid__default_profile(&p);
    hid__default_layout(&layout);
    p.layout = layout;
    p.failsafe_timeout_ms = 50u;
    p.failsafe_hold_aux = 0u;

    CHECK(hid_init() == 0);
    CHECK(hid_set_profile(&p) == 0);
    CHECK(open_replay() == 0);
    r = make_raw(1024, 1024, 1024, 1024);
    r.axis_raw[4] = 2047; /* AUX1/ARM high */
    r.tick_hint = 50000u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(50000u, &s) == 0);
    CHECK(s.ch[4] > 0.9f);
    /* Без preserve обычное переоткрытие даёт failsafe с AUX=0 (как раньше). */
    CHECK(open_replay() == 0);
    CHECK(hid_tick_begin(50001u, &s) == 0);
    CHECK((s.flags & HID_TICK_FAILSAFE) != 0u);
    CHECK(feq(s.ch[4], 0.0f, 1e-6f));

    /* С preserve_hold следующий успешный open удерживает последний сэмпл. */
    CHECK(hid_close() == 0);
    CHECK(hid_init() == 0);
    CHECK(hid_set_profile(&p) == 0);
    CHECK(open_replay() == 0);
    r = make_raw(1024, 1024, 1024, 1024);
    r.axis_raw[4] = 2047;
    r.tick_hint = 60000u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(60000u, &s) == 0);
    CHECK(s.ch[4] > 0.9f);
    CHECK(hid_close() == 0);
    hid__preserve_hold_next_open(1);
    CHECK(open_replay() == 0);
    CHECK(hid_tick_begin(60001u, &s) == 0);
    CHECK(s.flags == (uint8_t)(HID_TICK_VALID | HID_TICK_HOLD));
    CHECK(s.ch[4] > 0.9f);
    /* По истечении 400 тиков hold снова штатный failsafe. */
    for (i = 2; i <= 402; i++) {
        CHECK(hid_tick_begin((mt_tick_t)(60000u + i), &s) == 0);
        if ((s.flags & HID_TICK_FAILSAFE) != 0u)
            break;
    }
    CHECK((s.flags & HID_TICK_FAILSAFE) != 0u);
    CHECK(hid_close() == 0);
    hid_shutdown();
}

/* T-250: универсальный auto-маппинг AUX/ARM для разных mock-раскладок. */
static void test_auto_aux_layouts(void) {
    hid_profile p;
    hid_raw_sample r;
    mt_input_tick_sample s;
    mt_rc_frame rc;
    int i;

    CHECK(hid_init() == 0);
    /* Раскладка A: 8 осей + 24 кнопки (EdgeTX-класс): оси 4..7 -> AUX1..4,
     * кнопки 0..3 -> AUX5..8. */
    hid__default_profile(&p);
    p.layout.axis_count = 8u;
    p.layout.button_count = 24u;
    p.layout.button_offset = 0u;
    for (i = 0; i < 8; i++) {
        p.layout.axis[i].bit_size = 16u;
        p.layout.axis[i].logical_min = 0;
        p.layout.axis[i].logical_max = 2047;
    }
    CHECK(hid_set_profile(&p) == 0);
    r = make_raw(1024, 1024, 1024, 1024);
    r.axis_raw[4] = 2047; /* ARM high на 5-м канале */
    r.axis_raw[5] = 0;
    r.axis_raw[6] = 1024;
    r.axis_raw[7] = 1024;
    r.buttons = 1u << 0;
    r.tick_hint = 3000u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(3000, &s) == 0);
    CHECK(s.channel_count == 16u);
    CHECK(s.ch[4] > 0.9f);  /* AUX1 = ось 4 (ARM) */
    CHECK(s.ch[5] < -0.9f); /* AUX2 = ось 5 low */
    CHECK(s.ch[6] < -0.9f); /* AUX3 = ось 6 центр -> low */
    CHECK(s.ch[7] < -0.9f); /* AUX4 = ось 7 центр -> low */
    hid_to_rc(&s, &rc);
    CHECK(rc.channel_count == 16u);
    CHECK(rc.rc_us[4] > 1900u); /* ARM canal range */
    CHECK(rc.switch_state[0] == 2u);

    /* Та же раскладка A, но ARM приходит кнопкой 0 (геймпад/mock WebHID). */
    r = make_raw(1024, 1024, 1024, 1024);
    for (i = 4; i < 8; i++)
        r.axis_raw[i] = 1024;
    r.buttons = 1u << 0;
    r.tick_hint = 3500u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(3500, &s) == 0);
    CHECK(s.ch[4] > 0.9f);  /* AUX1 = button0 OR ось 4 */
    CHECK(s.ch[5] < -0.9f); /* AUX2 = button1 + ось 5 low */
    hid_to_rc(&s, &rc);
    CHECK(rc.rc_us[4] > 1900u);

    /* Раскладка B: 4 оси + 8 кнопок (gamepad/компактный пульт):
     * кнопки 0..7 -> AUX1..8, ARM на кнопке 0 работает. */
    hid__default_profile(&p);
    p.layout.axis_count = 4u;
    p.layout.button_count = 8u;
    p.layout.button_offset = 0u;
    for (i = 0; i < 4; i++) {
        p.layout.axis[i].bit_size = 16u;
        p.layout.axis[i].logical_min = 0;
        p.layout.axis[i].logical_max = 2047;
    }
    CHECK(hid_set_profile(&p) == 0);
    r = make_raw(1024, 1024, 1024, 1024);
    r.axis_count = 4u;
    r.button_count = 8u;
    r.buttons = 1u << 0;
    r.tick_hint = 4000u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(4000, &s) == 0);
    CHECK(s.ch[4] > 0.9f);
    CHECK(s.ch[5] < -0.9f);
    hid_to_rc(&s, &rc);
    CHECK(rc.rc_us[4] > 1900u);

    /* Раскладка C: 6 осей + 3 кнопки: оси 4..5 -> AUX1..2, кнопки -> AUX3..5. */
    hid__default_profile(&p);
    p.layout.axis_count = 6u;
    p.layout.button_count = 3u;
    p.layout.button_offset = 0u;
    for (i = 0; i < 6; i++) {
        p.layout.axis[i].bit_size = 16u;
        p.layout.axis[i].logical_min = 0;
        p.layout.axis[i].logical_max = 2047;
    }
    CHECK(hid_set_profile(&p) == 0);
    r = make_raw(1024, 1024, 1024, 1024);
    r.axis_count = 6u;
    r.button_count = 3u;
    r.axis_raw[4] = 0;
    r.axis_raw[5] = 2047;
    r.buttons = 1u << 0;
    r.tick_hint = 5000u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(5000, &s) == 0);
    CHECK(s.ch[4] > 0.9f);  /* AUX1 = ось 4 low OR button0 pressed */
    CHECK(s.ch[5] > 0.9f);  /* AUX2 = ось 5 high */
    CHECK(s.ch[6] < -0.9f); /* AUX3 = button2 released */
    hid_shutdown();
}

/* T-250: аддитивный auto-AUX для сохранённых профилей с явными свитчами
 * (старый ARM на button0 не блокирует оси 4..7), без дублей source/index и
 * с fallback при нехватке слотов; приоритет WebHID над Gamepad. */
static void test_auto_aux_additive(void) {
    hid_profile p;
    hid_profile out;
    hid_profile prev;
    hid_report_layout layout;
    hid_raw_sample r;
    mt_input_tick_sample s;
    hid_device_info devs[3];
    int i;
    int j;

    hid__default_profile(&p);
    hid__default_layout(&layout);
    p.layout = layout;
    p.switch_count = 1u;
    memset(p.switches, 0, sizeof(p.switches));
    strcpy(p.switches[0].name, "arm");
    p.switches[0].source = 1u;
    p.switches[0].index = 0u;
    p.switches[0].positions = 2u;
    p.switches[0].threshold_milli[0] = 0;
    p.switches[0].threshold_milli[1] = 500;
    p.switches[0].aux_channel = 0u;
    prev = p;

    memset(&out, 0, sizeof(out));
    hid__fill_auto_switches(&p, &layout, &out);
    CHECK(out.switch_count <= (uint8_t)HID_MAX_SWITCHES);
    CHECK(out.switch_count == 4u);
    /* явная привязка сохранена */
    CHECK(out.switches[0].source == 1u && out.switches[0].index == 0u);
    CHECK(out.switches[0].aux_channel == 0u);
    CHECK(strcmp(out.switches[0].name, "arm") == 0);
    CHECK(out.switches[0].threshold_milli[1] == 500);
    /* AUX1 занят явным ARM (button0): ось 4 не добавляется; свободные оси
     * 5..7 добавлены -> AUX2..4; автокнопки не перекрывают занятые каналы. */
    for (i = 5; i < 8; i++) {
        int found = 0;
        for (j = 0; j < (int)out.switch_count; j++) {
            if (out.switches[j].source == 0u && out.switches[j].index == (uint8_t)i) {
                CHECK(out.switches[j].aux_channel == (uint8_t)(i - 4));
                found = 1;
                break;
            }
        }
        CHECK(found);
    }
    for (j = 0; j < (int)out.switch_count; j++) {
        CHECK(!(out.switches[j].source == 0u && out.switches[j].index == 4u));
        if (out.switches[j].source == 1u)
            CHECK(out.switches[j].index == 0u); /* только явный ARM */
    }
    /* нет дублей source/index */
    for (i = 0; i < (int)out.switch_count; i++) {
        for (j = i + 1; j < (int)out.switch_count; j++) {
            CHECK(!(out.switches[i].source == out.switches[j].source &&
                    out.switches[i].index == out.switches[j].index));
        }
    }
    /* входной профиль не изменён (out != base) */
    CHECK(p.switch_count == 1u && memcmp(&p, &prev, sizeof(p)) == 0);

    /* Runtime: старый профиль ARM button0 + 8 осей; AUX1 принадлежит явному
     * ARM (ось 4 его не поднимает), оси 5..7 -> AUX2..4. */
    CHECK(hid_init() == 0);
    CHECK(hid_set_profile(&p) == 0);
    CHECK(open_replay() == 0);
    r = make_raw(1024, 1024, 1024, 1024);
    r.axis_raw[4] = 2047;
    r.axis_raw[5] = 2047;
    r.axis_raw[6] = 0;
    r.axis_raw[7] = 2047;
    r.buttons = 0u;
    r.tick_hint = 6000u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(6000, &s) == 0);
    CHECK(s.ch[4] < -0.9f); /* AUX1: явный ARM low, ось 4 не перекрывает */
    CHECK(s.ch[5] > 0.9f);  /* AUX2: ось 5 high */
    CHECK(s.ch[6] < -0.9f); /* AUX3: ось 6 low */
    CHECK(s.ch[7] > 0.9f);  /* AUX4: ось 7 high */
    /* явный ARM на button0 по-прежнему работает */
    r = make_raw(1024, 1024, 1024, 1024);
    r.axis_raw[4] = 0;
    r.axis_raw[5] = 0;
    r.axis_raw[6] = 0;
    r.axis_raw[7] = 0;
    r.buttons = 1u << 0;
    r.tick_hint = 6001u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(6001, &s) == 0);
    CHECK(s.ch[4] > 0.9f);
    CHECK(s.ch[5] < -0.9f);
    /* ARM снимается явным low */
    r.buttons = 0u;
    r.tick_hint = 6002u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(6002, &s) == 0);
    CHECK(s.ch[4] < -0.9f);
    CHECK(hid_close() == 0);

    /* Слоты заняты 8 явными свитчами: явные привязки приоритетны, fallback
     * auto-осей/кнопок не перекрывает занятые AUX1..8. */
    hid__default_profile(&p);
    p.layout = layout;
    p.switch_count = (uint8_t)HID_MAX_SWITCHES;
    memset(p.switches, 0, sizeof(p.switches));
    for (i = 0; i < 8; i++) {
        snprintf(p.switches[i].name, sizeof(p.switches[i].name), "b%d", i + 8);
        p.switches[i].source = 1u;
        p.switches[i].index = (uint8_t)(i + 8);
        p.switches[i].positions = 2u;
        p.switches[i].threshold_milli[0] = 300;
        p.switches[i].threshold_milli[1] = 500;
        p.switches[i].aux_channel = (uint8_t)i;
    }
    hid__fill_auto_switches(&p, &layout, &out);
    CHECK(out.switch_count == (uint8_t)HID_MAX_SWITCHES);
    CHECK(out.switches[0].source == 1u && out.switches[0].index == 8u);
    CHECK(hid_init() == 0);
    CHECK(hid_set_profile(&p) == 0);
    CHECK(open_replay() == 0);
    r = make_raw(1024, 1024, 1024, 1024);
    r.axis_raw[4] = 2047;
    r.axis_raw[5] = 2047;
    r.axis_raw[6] = 2047;
    r.axis_raw[7] = 2047;
    r.buttons = 0u;
    r.tick_hint = 6100u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(6100, &s) == 0);
    CHECK(s.ch[4] < -0.9f);
    CHECK(s.ch[5] < -0.9f);
    CHECK(s.ch[6] < -0.9f);
    CHECK(s.ch[7] < -0.9f);
    /* кнопка 0 (не явная) не перекрывает явный low на AUX1 */
    r.buttons = 1u << 0;
    r.tick_hint = 6101u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(6101, &s) == 0);
    CHECK(s.ch[4] < -0.9f);
    /* явный свитч b8 (button8 -> AUX1) работает */
    r.buttons = 1u << 8;
    r.tick_hint = 6102u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(6102, &s) == 0);
    CHECK(s.ch[4] > 0.9f);
    CHECK(hid_close() == 0);

    /* Явная привязка оси 4 к другому AUX не дублируется auto-маппингом. */
    hid__default_profile(&p);
    p.layout = layout;
    p.switch_count = (uint8_t)HID_MAX_SWITCHES;
    memset(p.switches, 0, sizeof(p.switches));
    strcpy(p.switches[0].name, "user_ax4");
    p.switches[0].source = 0u;
    p.switches[0].index = 4u;
    p.switches[0].positions = 2u;
    p.switches[0].threshold_milli[0] = 300;
    p.switches[0].threshold_milli[1] = 500;
    p.switches[0].aux_channel = 5u; /* AUX6 */
    for (i = 1; i < 8; i++) {
        p.switches[i].source = 1u;
        p.switches[i].index = (uint8_t)(i + 8);
        p.switches[i].positions = 2u;
        p.switches[i].aux_channel = 0xFFu;
    }
    hid__fill_auto_switches(&p, &layout, &out);
    CHECK(out.switches[0].source == 0u && out.switches[0].index == 4u &&
          out.switches[0].aux_channel == 5u);
    CHECK(hid_init() == 0);
    CHECK(hid_set_profile(&p) == 0);
    CHECK(open_replay() == 0);
    r = make_raw(1024, 1024, 1024, 1024);
    r.axis_raw[4] = 2047;
    r.axis_raw[5] = 2047;
    r.tick_hint = 6200u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(6200, &s) == 0);
    CHECK(s.ch[9] > 0.9f);  /* явный AUX6 (4+5) от оси 4 */
    CHECK(s.ch[4] < -0.9f); /* AUX1 не дублирует ось 4 */
    CHECK(s.ch[5] > 0.9f);  /* AUX2 = ось 5 по fallback */
    CHECK(hid_close() == 0);
    hid_shutdown();

    /* Приоритет web-источников: WebHID > Gamepad, порядок не важен. */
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
    CHECK(hid__web_pick_device(devs, 2) == 1);
    devs[2] = devs[0];
    CHECK(hid__web_pick_device(devs, 1) == 0);
    CHECK(hid__web_pick_device(devs, 0) == -1);
    CHECK(hid__web_pick_device(NULL, 1) == -1);
    {
        hid_device_info only_gp;
        memset(&only_gp, 0, sizeof(only_gp));
        only_gp.backend = (uint8_t)HID_BACKEND_GAMEPAD;
        only_gp.usage_page = 1u;
        only_gp.usage = 5u;
        only_gp.is_gamepad = 1u;
        CHECK(hid__web_pick_device(&only_gp, 1) == 0);
    }
}

/* T-006 (AUDIT A-002): явный профиль ELRS (ARM=axis4->AUX1, MODE=axis5->AUX2,
 * BEEPER=axis6->AUX3) имеет приоритет над автокнопками: нажатие кнопок 0..3
 * (и всех остальных) не поднимает ARM/режимы помимо явного свитча. */
static void test_t250_explicit_priority_over_auto_buttons(void) {
    hid_profile p;
    hid_profile out;
    hid_raw_sample r;
    mt_input_tick_sample s;
    mt_rc_frame rc;
    char err[128];
    int i;

    CHECK(hid_profile_from_json(k_profile_json, strlen(k_profile_json), &p, err, sizeof(err)) == 0);
    CHECK(p.switch_count == 3u);
    CHECK(p.switches[0].source == 0u && p.switches[0].index == 4u &&
          p.switches[0].aux_channel == 0u);
    CHECK(p.switches[1].source == 0u && p.switches[1].index == 5u &&
          p.switches[1].aux_channel == 1u);
    CHECK(p.switches[2].source == 0u && p.switches[2].index == 6u &&
          p.switches[2].aux_channel == 2u);

    memset(&out, 0, sizeof(out));
    hid__fill_auto_switches(&p, &p.layout, &out);
    CHECK(out.switch_count <= (uint8_t)HID_MAX_SWITCHES);
    CHECK(out.switch_count == 4u); /* 3 явных + auto-ось 7 -> AUX4 */
    CHECK(out.switches[0].source == 0u && out.switches[0].index == 4u &&
          out.switches[0].aux_channel == 0u && strcmp(out.switches[0].name, "arm") == 0);
    CHECK(out.switches[1].source == 0u && out.switches[1].index == 5u &&
          out.switches[1].aux_channel == 1u && strcmp(out.switches[1].name, "mode") == 0);
    CHECK(out.switches[2].source == 0u && out.switches[2].index == 6u &&
          out.switches[2].aux_channel == 2u && strcmp(out.switches[2].name, "beeper") == 0);
    /* ни одна auto-кнопка не добавлена: AUX1..4 заняты явными/auto-осями */
    for (i = 0; i < (int)out.switch_count; i++) {
        CHECK(out.switches[i].source != 1u);
        CHECK(out.switches[i].aux_channel <= 3u);
    }
    CHECK(out.switches[3].source == 0u && out.switches[3].index == 7u &&
          out.switches[3].aux_channel == 3u);

    CHECK(hid_init() == 0);
    CHECK(hid_set_profile(&p) == 0);
    CHECK(open_replay() == 0);

    /* ARM/MODE/BEEPER low, нажаты ВСЕ 24 кнопки -> AUX1..3 низкие. */
    r = make_raw(1024, 1024, 1024, 1024);
    r.axis_raw[4] = 0;
    r.axis_raw[5] = 0;
    r.axis_raw[6] = 0;
    r.axis_raw[7] = 1024;
    r.buttons = 0x00FFFFFFu;
    r.tick_hint = 7000u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(7000, &s) == 0);
    CHECK(s.ch[4] < -0.9f); /* AUX1=ARM low */
    CHECK(s.ch[5] < -0.9f); /* AUX2=MODE pos0 */
    CHECK(s.ch[6] < -0.9f); /* AUX3=BEEPER low */
    hid_to_rc(&s, &rc);
    CHECK(rc.rc_us[4] <= 1100u);
    CHECK(rc.switch_state[0] == 0u);

    /* Явные свитчи high: ARM/MODE/BEEPER поднимаются независимо от кнопок. */
    r.axis_raw[4] = 2047;
    r.axis_raw[5] = 2047;
    r.axis_raw[6] = 2047;
    r.buttons = 0u;
    r.tick_hint = 7001u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(7001, &s) == 0);
    CHECK(s.ch[4] > 0.9f);
    CHECK(s.ch[5] > 0.9f);
    CHECK(s.ch[6] > 0.9f);

    /* ARM low + кнопка 0: AUX1 остаётся низким (регресс A-002). */
    r.axis_raw[4] = 0;
    r.axis_raw[5] = 1024; /* MODE середина */
    r.axis_raw[6] = 0;
    r.buttons = 1u << 0;
    r.tick_hint = 7002u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(7002, &s) == 0);
    CHECK(s.ch[4] < -0.9f);
    CHECK(feq(s.ch[5], 0.0f, 1e-3f)); /* MODE mid не перекрыт кнопкой 1 */
    CHECK(s.ch[6] < -0.9f);

    /* Кнопки 1/2 при low-свитчах не поднимают AUX2/AUX3. */
    r.axis_raw[5] = 0;
    r.buttons = (1u << 1) | (1u << 2) | (1u << 3);
    r.tick_hint = 7003u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(7003, &s) == 0);
    CHECK(s.ch[4] < -0.9f);
    CHECK(s.ch[5] < -0.9f);
    CHECK(s.ch[6] < -0.9f);
    CHECK(hid_close() == 0);
    hid_shutdown();
}

static void test_tick_policy(void) {
    hid_profile p;
    char err[128];
    hid_raw_sample r;
    mt_input_tick_sample s;
    hid_status st;
    int i;
    int rc;

    CHECK(hid_init() == 0);
    rc = hid_profile_from_json(k_profile_json, strlen(k_profile_json), &p, err, sizeof(err));
    CHECK(rc == 0);
    CHECK(hid_set_profile(&p) == 0);
    CHECK(hid_get_profile() != NULL);
    CHECK(hid_get_profile()->channel_count == 8u);
    CHECK(open_replay() == 0);
    hid_get_status(&st);
    CHECK(st.struct_size == sizeof(hid_status));
    CHECK(st.backend == (uint8_t)HID_BACKEND_REPLAY);
    CHECK((st.event_flags & HID_EVT_ATTACHED) != 0u);
    hid_get_status(&st);
    CHECK(st.event_flags == 0u);
    hid_reset_stats();

    /* NEW: raw 0 -> -1, 2047 -> +1, center 1024 -> ~0 */
    r = make_raw(0, 2047, 1024, 1024);
    r.tick_hint = 1000u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(1000, &s) == 0);
    CHECK(s.tick == 1000u);
    CHECK(s.flags == (HID_TICK_VALID | HID_TICK_NEW));
    CHECK(s.channel_count == 8u);
    CHECK(s.queue_depth == 1u);
    CHECK(feq(s.ch[0], -1.0f, 0.01f));
    CHECK(feq(s.ch[1], 1.0f, 0.01f));
    CHECK(feq(s.ch[2], 0.0f, 0.01f));
    CHECK(feq(s.ch[3], 0.0f, 0.01f));
    CHECK(s.seq != 0u);
    {
        mt_input_tick_sample last;
        CHECK(hid_get_last_sample(&last) == 0);
        CHECK(memcmp(&last, &s, sizeof(last)) == 0);
    }

    /* HOLD (ZOH) */
    CHECK(hid_tick_begin(1001, &s) == 0);
    CHECK(s.flags == (HID_TICK_VALID | HID_TICK_HOLD));
    CHECK(feq(s.ch[0], -1.0f, 0.01f));
    hid_get_status(&st);
    CHECK(st.samples_held == 1u);
    CHECK(st.samples_consumed == 1u);
    CHECK(st.connected == 1u);

    /* coalesce: 3 сэмпла -> самый свежий */
    hid_reset_stats();
    r = make_raw(2047, 0, 1024, 1024);
    r.tick_hint = 2000u;
    r.seq = 110u;
    CHECK(hid_inject_sample(&r) == 0);
    r = make_raw(0, 0, 2047, 0);
    r.tick_hint = 2000u;
    r.seq = 111u;
    CHECK(hid_inject_sample(&r) == 0);
    r = make_raw(1500, 1500, 1500, 1500);
    r.tick_hint = 2000u;
    r.seq = 112u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(2000, &s) == 0);
    CHECK(s.flags == (uint8_t)(HID_TICK_VALID | HID_TICK_NEW | HID_TICK_COALESCED));
    CHECK(s.seq == 112u);
    CHECK(s.queue_depth == 3u);
    CHECK(s.ch[0] > 0.3f && s.ch[0] < 0.6f);
    hid_get_status(&st);
    CHECK(st.samples_coalesced == 2u);
    CHECK(st.samples_consumed == 1u);
    CHECK(st.queue_depth_max >= 3u);
    CHECK(st.latency_ticks_max == 0u);

    /* таймаут 400 тиков -> failsafe, aux удерживаются */
    hid_reset_stats();
    r = make_raw(1024, 1024, 1024, 1024);
    r.tick_hint = 10000u;
    r.seq = 200u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(10000, &s) == 0);
    CHECK(s.flags == (HID_TICK_VALID | HID_TICK_NEW));
    for (i = 1; i <= 400; i++) {
        rc = hid_tick_begin((mt_tick_t)(10000 + i), &s);
        CHECK(rc == 0);
        if (s.flags != (HID_TICK_VALID | HID_TICK_HOLD)) {
            CHECK(s.flags == (HID_TICK_VALID | HID_TICK_HOLD));
            break;
        }
    }
    CHECK(hid_tick_begin(10401, &s) == 0);
    CHECK(s.flags == (uint8_t)(HID_TICK_VALID | HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED));
    CHECK(feq(s.ch[0], 0.0f, 1e-7f));
    CHECK(feq(s.ch[1], 0.0f, 1e-7f));
    CHECK(feq(s.ch[2], -1.0f, 1e-7f));
    CHECK(feq(s.ch[3], 0.0f, 1e-7f));
    CHECK(feq(s.ch[4], 1.0f, 1e-7f));
    hid_get_status(&st);
    CHECK(st.timeouts == 1u);
    CHECK(st.connected == 0u);
    CHECK(hid_tick_begin(10402, &s) == 0);
    CHECK(s.flags == (uint8_t)(HID_TICK_VALID | HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED));
    hid_get_status(&st);
    CHECK(st.timeouts == 1u);

    /* восстановление после failsafe */
    r = make_raw(2047, 1024, 1500, 1024);
    r.tick_hint = 10403u;
    r.seq = 201u;
    r.flags = 0u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(10403, &s) == 0);
    CHECK(s.flags == (HID_TICK_VALID | HID_TICK_NEW));
    CHECK(s.seq == 201u);
    CHECK(feq(s.ch[0], 1.0f, 0.01f));

    /* маркер разрыва */
    memset(&r, 0, sizeof(r));
    r.flags = HID_RAW_FLAG_DISCONNECT;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(10404, &s) == 0);
    CHECK(s.flags == (uint8_t)(HID_TICK_VALID | HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED));
    hid_get_status(&st);
    CHECK(st.connected == 0u);

    /* переполнение очереди 32 слота */
    hid_reset_stats();
    for (i = 0; i < (int)HID_QUEUE_CAP; i++) {
        r = make_raw(1024, 1024, 1024, 1024);
        r.seq = (uint64_t)(300 + i);
        r.tick_hint = 20000u;
        CHECK(hid_inject_sample(&r) == 0);
    }
    r = make_raw(1024, 1024, 1024, 1024);
    r.seq = 999u;
    r.tick_hint = 20000u;
    CHECK(hid_inject_sample(&r) < 0);
    hid_get_status(&st);
    CHECK(st.samples_produced == 33u);
    CHECK(st.samples_dropped == 1u);
    CHECK(st.queue_depth == HID_QUEUE_CAP);
    CHECK(st.queue_depth_max == HID_QUEUE_CAP);
    CHECK(hid_tick_begin(20000, &s) == 0);
    CHECK(s.flags == (uint8_t)(HID_TICK_VALID | HID_TICK_NEW | HID_TICK_COALESCED));
    CHECK(s.seq == 331u);
    CHECK(s.queue_depth == 31u);
    hid_get_status(&st);
    CHECK(st.queue_depth == 0u);
    CHECK(st.samples_coalesced == 31u);

    /* drain-функции poll_raw / poll */
    hid_reset_stats();
    r = make_raw(0, 1024, 2047, 1024);
    CHECK(hid_inject_sample(&r) == 0);
    r = make_raw(2047, 1024, 0, 1024);
    CHECK(hid_inject_sample(&r) == 0);
    {
        hid_raw_sample raws[4];
        int got = hid_poll_raw(raws, 4);
        CHECK(got == 2);
        CHECK(raws[0].axis_raw[0] == 0);
        CHECK(raws[1].axis_raw[0] == 2047);
        CHECK(hid_poll_raw(raws, 4) == 0);
    }
    r = make_raw(0, 0, 0, 0);
    CHECK(hid_inject_sample(&r) == 0);
    {
        mt_input_sample out[4];
        int got = hid_poll(out, 4);
        CHECK(got == 1);
        CHECK(feq(out[0].ch[0], -1.0f, 0.01f));
        CHECK(out[0].connected == 1u);
        CHECK(out[0].seq != 0u);
        CHECK(hid_poll(out, 0) == 0);
        CHECK(hid_poll(NULL, 1) < 0);
        CHECK(hid_poll_raw(NULL, 1) < 0);
    }

    CHECK(hid_close() == 0);
    CHECK(hid_close() < 0);
}

static void test_calibration(void) {
    hid_profile p;
    hid_report_layout layout;
    hid_calibration c;
    hid_raw_sample r;
    mt_input_tick_sample s;
    hid_device_config cfg;
    int i;

    hid__default_profile(&p);
    hid__default_layout(&layout);
    hid_calibration_begin(&c);
    CHECK(c.samples == 0u && c.has_center == 0u);
    for (i = 0; i < 20; i++) {
        memset(&r, 0, sizeof(r));
        r.axis_count = 8u;
        r.axis_raw[0] = (i % 2 == 0) ? 100 : 1900;
        r.axis_raw[1] = (i % 2 == 0) ? 1900 : 100;
        r.axis_raw[2] = (i % 2 == 0) ? 100 : 1900;
        r.axis_raw[3] = (i % 2 == 0) ? 1900 : 100;
        hid_calibration_update(&c, &r);
    }
    CHECK(c.samples == 20u);
    CHECK(c.min[0] == 100 && c.max[0] == 1900);
    memset(&r, 0, sizeof(r));
    r.axis_count = 8u;
    r.axis_raw[0] = 1000;
    r.axis_raw[1] = 500;
    r.axis_raw[2] = 1200;
    r.axis_raw[3] = 1024;
    hid_calibration_capture_center(&c, &r);
    CHECK(c.has_center == 1u && c.center[0] == 1000);

    /* неполная калибровка */
    {
        hid_calibration empty;
        hid_profile p2 = p;
        hid_calibration_begin(&empty);
        CHECK(hid_calibration_finish(&empty, &layout, &p2) < 0);
    }
    CHECK(hid_calibration_finish(&c, &layout, &p) == 0);
    CHECK(p.min[0] < -0.9f && p.max[0] > 0.85f);
    CHECK(feq(p.center[0], (1000.0f / 2047.0f) * 2.0f - 1.0f, 1e-4f));

    /* после калибровки центр -> 0 */
    CHECK(hid_init() == 0);
    CHECK(hid_set_profile(&p) == 0);
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = sizeof(cfg);
    cfg.backend = HID_BACKEND_REPLAY;
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
    memset(&r, 0, sizeof(r));
    r.axis_count = 8u;
    r.axis_raw[0] = 1000;
    r.axis_raw[1] = 500;
    r.axis_raw[2] = 1200;
    r.axis_raw[3] = 1024;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(500, &s) == 0);
    CHECK(s.flags == (HID_TICK_VALID | HID_TICK_NEW));
    /* центр калибровки -> 0 по всем каналам осей */
    CHECK(feq(s.ch[0], 0.0f, 0.02f));
    CHECK(feq(s.ch[1], 0.0f, 0.02f));
    CHECK(feq(s.ch[2], 0.0f, 0.02f));
    CHECK(feq(s.ch[3], 0.0f, 0.02f));
    CHECK(hid_close() == 0);
}

static void test_calibration_all_axes(void) {
    hid_profile p;
    hid_report_layout layout;
    hid_calibration c;
    hid_raw_sample r;
    mt_input_sample raw;
    float out[16];
    int i;

    hid__default_profile(&p);
    hid__default_layout(&layout);
    hid_calibration_begin(&c);
    /* центр всех осей */
    memset(&r, 0, sizeof(r));
    r.axis_count = 8u;
    for (i = 0; i < 8; i++)
        r.axis_raw[i] = 1024;
    hid_calibration_update(&c, &r);
    hid_calibration_capture_center(&c, &r);
    /* минимумы и максимумы всех 4 осей */
    memset(&r, 0, sizeof(r));
    r.axis_count = 8u;
    hid_calibration_update(&c, &r);
    memset(&r, 0, sizeof(r));
    r.axis_count = 8u;
    for (i = 0; i < 8; i++)
        r.axis_raw[i] = 2047;
    hid_calibration_update(&c, &r);
    /* направления по одной оси (roll right, pitch up, thr up, yaw right) */
    for (i = 0; i < 4; i++) {
        memset(&r, 0, sizeof(r));
        r.axis_count = 8u;
        r.axis_raw[i] = 2047;
        hid_calibration_update(&c, &r);
    }
    CHECK(c.samples == 7u);
    CHECK(c.has_center == 1u);
    CHECK(hid_calibration_finish(&c, &layout, &p) == 0);
    for (i = 0; i < 4; i++) {
        CHECK(p.min[i] <= -0.999f && p.max[i] >= 0.999f);
        CHECK(feq(p.center[i], (1024.0f / 2047.0f) * 2.0f - 1.0f, 1e-4f));
    }
    /* apply_profile: центр -> 0, край/направление -> ±1 по всем осям */
    memset(&raw, 0, sizeof(raw));
    for (i = 0; i < 4; i++)
        raw.ch[i] = (1024.0f / 2047.0f) * 2.0f - 1.0f;
    hid_apply_profile(&p, &raw, out);
    for (i = 0; i < 4; i++)
        CHECK(feq(out[i], 0.0f, 0.02f));
    for (i = 0; i < 4; i++) {
        int j;
        for (j = 0; j < 4; j++)
            raw.ch[j] = (j == i) ? 1.0f : 0.0f;
        hid_apply_profile(&p, &raw, out);
        CHECK(out[i] > 0.98f && out[(i + 1) & 3] < 0.02f);
    }
}

static void test_t099_calibration_edges_and_mapping(void) {
    hid_profile p;
    hid_profile p2;
    hid_report_layout layout;
    hid_calibration c;
    hid_raw_sample r;
    mt_input_sample raw;
    float out[16];
    int i;

    hid__default_profile(&p);
    hid__default_layout(&layout);
    p.layout = layout;
    /* static aux/source channel is skipped; primary axis re-mapped with invert */
    p.src_axis[0] = 2u;
    p.invert[0] = 1u;
    p.src_axis[4] = 4u; /* aux channel pointing to static switch axis */
    hid_calibration_begin(&c);
    memset(&r, 0, sizeof(r));
    r.axis_count = 8u;
    for (i = 0; i < 8; i++)
        r.axis_raw[i] = 1024;
    hid_calibration_update(&c, &r);
    hid_calibration_capture_center(&c, &r);
    for (i = 0; i < 4; i++) {
        int sel;
        for (sel = 0; sel < 2; sel++) {
            int k;
            memset(&r, 0, sizeof(r));
            r.axis_count = 8u;
            for (k = 0; k < 8; k++)
                r.axis_raw[k] = 1024;
            for (k = 0; k < 4; k++)
                r.axis_raw[k] = sel ? 2047 : 0;
            hid_calibration_update(&c, &r);
        }
    }
    CHECK(hid_calibration_finish(&c, &layout, &p) == 0);
    CHECK(p.min[4] == 0.0f && p.max[4] == 0.0f && p.center[4] == 0.0f);
    CHECK(p.min[0] <= -0.999f && p.max[0] >= 0.999f);
    CHECK(feq(p.center[0], (1024.0f / 2047.0f) * 2.0f - 1.0f, 1e-4f));
    /* apply_profile: raw ch0 +1 with invert=1 -> -1 */
    memset(&raw, 0, sizeof(raw));
    raw.ch[0] = 1.0f;
    hid_apply_profile(&p, &raw, out);
    CHECK(out[0] < -0.98f);

    /* primary channel with static axis still fails finish */
    p2 = p;
    p2.src_axis[1] = 5u;
    CHECK(hid_calibration_finish(&c, &layout, &p2) < 0);

    /* throttle centered at its minimum edge: center == min is valid */
    hid__default_profile(&p2);
    p2.layout = layout;
    hid_calibration_begin(&c);
    memset(&r, 0, sizeof(r));
    r.axis_count = 8u;
    for (i = 0; i < 8; i++)
        r.axis_raw[i] = 1024;
    hid_calibration_update(&c, &r);
    hid_calibration_capture_center(&c, &r);
    for (i = 0; i < 4; i++) {
        c.min[i] = 0;
        c.max[i] = 2047;
        c.center[i] = 1024;
    }
    c.center[2] = 0;
    c.min[2] = 0;
    c.max[2] = 2047;
    CHECK(hid_calibration_finish(&c, &layout, &p2) == 0);
    CHECK(feq(p2.center[2], -1.0f, 1e-4f));
    memset(&raw, 0, sizeof(raw));
    raw.ch[2] = -1.0f;
    hid_apply_profile(&p2, &raw, out);
    CHECK(feq(out[2], 0.0f, 1e-4f));
    raw.ch[2] = 1.0f;
    hid_apply_profile(&p2, &raw, out);
    CHECK(out[2] > 0.98f);
}

/* T-250: откалиброванный профиль (min/center/max, invert, deadband, trim) →
 * полётный тик → hid_to_rc: правильные оси/направления и AUX1..4 с осей 4..7. */
static void test_t250_calibration_to_flight_rc(void) {
    hid_profile p;
    hid_raw_sample r;
    mt_input_tick_sample s;
    mt_rc_frame rc;

    CHECK(hid_init() == 0);
    hid__default_profile(&p);
    hid__default_layout(&p.layout);
    p.min[0] = -0.8f;
    p.center[0] = 0.0f;
    p.max[0] = 0.9f;
    p.invert[1] = 1u;
    p.min[2] = -1.0f;
    p.center[2] = 0.0f;
    p.max[2] = 1.0f;
    p.deadband[2] = 0.1f;
    p.trim[3] = 0.05f;
    CHECK(hid_set_profile(&p) == 0);
    CHECK(open_replay() == 0);

    r = make_raw(2047, 2047, 2047, 0);
    r.axis_raw[4] = 2047;
    r.axis_raw[5] = 0;
    r.axis_raw[6] = 2047;
    r.axis_raw[7] = 0;
    r.tick_hint = 8100u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(8100, &s) == 0);
    CHECK(s.ch[0] > 0.99f);       /* roll max */
    CHECK(s.ch[1] < -0.99f);      /* pitch invert */
    CHECK(s.ch[2] > 0.99f);       /* throttle после deadband */
    CHECK(s.ch[3] < -0.9f && s.ch[3] > -0.99f); /* yaw -1 + trim +0.05 */
    CHECK(s.ch[4] > 0.9f && s.ch[5] < -0.9f && s.ch[6] > 0.9f && s.ch[7] < -0.9f);
    hid_to_rc(&s, &rc);
    CHECK(rc.rc_us[0] == 2000u); /* Roll (ch0) */
    CHECK(rc.rc_us[1] == 1000u); /* Pitch (ch1) */
    CHECK(rc.rc_us[2] < 1060u);  /* Yaw (ch3 -0.95) */
    CHECK(rc.rc_us[3] == 2000u); /* Throttle (ch2) */
    CHECK(rc.rc_us[4] > 1900u && rc.rc_us[5] < 1100u); /* AUX1/AUX2 */
    CHECK(rc.rc_us[6] > 1900u && rc.rc_us[7] < 1100u); /* AUX3/AUX4 */
    CHECK(rc.switch_state[0] == 2u && rc.switch_state[1] == 0u);

    /* центр throttle внутри deadband -> ровно центр 1500 мкс */
    r = make_raw(1024, 1024, 1024, 1024);
    r.axis_raw[4] = 0;
    r.axis_raw[5] = 0;
    r.axis_raw[6] = 0;
    r.axis_raw[7] = 0;
    r.tick_hint = 8101u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(8101, &s) == 0);
    CHECK(s.ch[2] == 0.0f);
    CHECK(s.ch[0] > 0.0f && s.ch[0] < 0.02f); /* центр roll ~0 */
    hid_to_rc(&s, &rc);
    CHECK(rc.rc_us[3] == 1500u);
    CHECK(hid_close() == 0);
}

static void test_layout_override_non_hidapi(void) {
    hid_profile p;
    hid_report_layout layout;
    hid_device_config cfg;
    hid_raw_sample r;
    mt_input_tick_sample s;
    int i;

    hid__default_profile(&p);
    hid__default_layout(&layout);
    layout.axis_count = 4u;
    for (i = 0; i < 4; i++) {
        layout.axis[i].logical_min = 100;
        layout.axis[i].logical_max = 900;
    }
    p.layout = layout;
    CHECK(hid_set_profile(&p) == 0);
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = sizeof(cfg);
    cfg.backend = HID_BACKEND_REPLAY;
    cfg.poll_hz = 1000;
    cfg.channels = 8;
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
    memset(&r, 0, sizeof(r));
    r.axis_count = 8u;
    r.button_count = 24u;
    r.report_len = 19u;
    r.axis_raw[0] = 100; /* logical_min -> -1 */
    r.axis_raw[1] = 900; /* logical_max -> +1 */
    r.axis_raw[2] = 500;
    r.axis_raw[3] = 500;
    r.tick_hint = 7000u;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(7000, &s) == 0);
    CHECK(feq(s.ch[0], -1.0f, 0.02f));
    CHECK(feq(s.ch[1], 1.0f, 0.02f));
    CHECK(s.ch[2] > -0.01f && s.ch[2] < 0.01f);
    CHECK(s.ch[3] > -0.01f && s.ch[3] < 0.01f);
    CHECK(hid_close() == 0);
}

static void test_replay(void) {
    float ch[HID_MAX_CHANNELS];
    mt_input_tick_sample s;
    hid_status st;
    int i;

    CHECK(hid_init() == 0);
    hid_reset_stats();
    memset(ch, 0, sizeof(ch));
    ch[0] = 0.5f;
    CHECK(hid_replay_push(105, 7, ch, 0u, 1u) < 0); /* не в режиме replay */
    CHECK(hid_replay_begin(100) == 0);
    CHECK(hid_replay_push(105, 7, ch, 3u, 1u) == 0);
    ch[0] = -0.25f;
    CHECK(hid_replay_push(110, 8, ch, 1u, 0u) == 0);
    CHECK(hid_replay_push(110, 9, ch, 0u, 1u) < 0); /* дубль тика */
    CHECK(hid_replay_push(109, 9, ch, 0u, 1u) < 0); /* не возрастает */

    hid_replay_end();
    CHECK(hid_replay_begin(100) == 0);
    ch[0] = 0.5f;
    CHECK(hid_replay_push(105, 7, ch, 3u, 1u) == 0);
    ch[0] = -0.25f;
    CHECK(hid_replay_push(110, 8, ch, 1u, 0u) == 0);

    CHECK(hid_tick_begin(99, &s) == 0);
    CHECK(s.flags == (uint8_t)(HID_TICK_VALID | HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED));
    CHECK(s.tick == 99u);
    CHECK(hid_tick_begin(100, &s) == 0);
    CHECK(s.flags == (uint8_t)(HID_TICK_VALID | HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED));
    CHECK(hid_tick_begin(104, &s) == 0);
    CHECK(s.flags == (uint8_t)(HID_TICK_VALID | HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED));
    CHECK(hid_tick_begin(105, &s) == 0);
    CHECK(s.flags == (uint8_t)(HID_TICK_VALID | HID_TICK_NEW));
    CHECK(s.seq == 7u);
    CHECK(feq(s.ch[0], 0.5f, 1e-7f));
    CHECK(s.switches == 3u);
    CHECK(hid_tick_begin(106, &s) == 0);
    CHECK(s.flags == (uint8_t)(HID_TICK_VALID | HID_TICK_HOLD));
    CHECK(s.seq == 7u);
    CHECK(feq(s.ch[0], 0.5f, 1e-7f));
    CHECK(hid_tick_begin(110, &s) == 0);
    CHECK((s.flags & HID_TICK_NEW) != 0u);
    CHECK((s.flags & HID_TICK_FAILSAFE) != 0u);
    CHECK((s.flags & HID_TICK_DISCONNECTED) != 0u);
    CHECK(s.seq == 8u);
    CHECK(feq(s.ch[0], -0.25f, 1e-7f));
    CHECK(hid_tick_begin(111, &s) == 0);
    CHECK((s.flags & HID_TICK_HOLD) != 0u);
    CHECK((s.flags & HID_TICK_FAILSAFE) != 0u);
    hid_get_status(&st);
    CHECK((st.flags & HID_STATUS_REPLAY) != 0u);

    hid_replay_end();
    hid_get_status(&st);
    CHECK((st.flags & HID_STATUS_REPLAY) == 0u);
    CHECK(hid_tick_begin(112, &s) == 0);
    CHECK(s.flags == (uint8_t)(HID_TICK_VALID | HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED));

    /* переполнение буфера реплея */
    CHECK(hid_replay_begin(0) == 0);
    memset(ch, 0, sizeof(ch));
    for (i = 0; i < (int)HID_REPLAY_CAP; i++) {
        CHECK(hid_replay_push((mt_tick_t)(i + 1), (uint64_t)(i + 1), ch, 0u, 1u) == 0);
    }
    CHECK(hid_replay_push((mt_tick_t)(HID_REPLAY_CAP + 1), 1000, ch, 0u, 1u) < 0);
    hid_replay_end();
}

static void test_keyboard_and_status(void) {
    hid_device_config cfg;
    mt_input_tick_sample s;
    hid_status st;
    uint8_t keys[HID_KB_KEY_COUNT];
    int i;
    int key_supported;
    hid_profile clean;

    CHECK(hid_init() == 0);
    hid__default_profile(&clean);
    CHECK(hid_set_profile(&clean) == 0);
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = sizeof(cfg);
    cfg.backend = HID_BACKEND_KEYBOARD;
    cfg.flags = HID_OPEN_KEYBOARD_FALLBACK;
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
    hid_get_status(&st);
    CHECK(st.backend == (uint8_t)HID_BACKEND_KEYBOARD);
    CHECK(hid_tick_begin(1, &s) == 0);
    CHECK((s.flags & HID_TICK_VALID) != 0u);
    CHECK(hid_close() == 0);

    memset(keys, 0, sizeof(keys));
    key_supported = (hid__virtual_set_keys(keys) == 0);
    if (key_supported) {
        CHECK(open_replay() == 0);
        CHECK(hid_close() == 0);
        CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
        keys[HID_KB_PITCH_FWD] = 1u;
        keys[HID_KB_SW1] = 1u;
        CHECK(hid__virtual_set_keys(keys) == 0);
        for (i = 0; i < 1001; i++) {
            CHECK(hid_tick_begin((mt_tick_t)(100 + i), &s) == 0);
        }
        CHECK(s.ch[1] > 0.4f && s.ch[1] < 0.51f);
        keys[HID_KB_PITCH_FWD] = 0u;
        keys[HID_KB_SW1] = 0u;
        CHECK(hid__virtual_set_keys(keys) == 0);
        for (i = 0; i < 2500; i++) {
            CHECK(hid_tick_begin((mt_tick_t)(2000 + i), &s) == 0);
        }
        CHECK(feq(s.ch[1], 0.0f, 0.01f));
        /* T-250: мастер калибровки на экране без hid_tick_begin получает сырые
         * сэмплы клавиатурного fallback через hid__keyboard_poll_raw. */
        keys[HID_KB_PITCH_FWD] = 1u;
        CHECK(hid__virtual_set_keys(keys) == 0);
        {
            hid_raw_sample raws[8];
            int n = 0;
            int last_n = 0;
            hid_raw_sample dummy[8];
            while (hid_poll_raw(dummy, 8) > 0) {}
            for (i = 0; i < 30; i++) {
                hid__keyboard_poll_raw((mt_tick_t)(6000 + i));
                last_n = hid_poll_raw(raws, 8);
                if (last_n > 0)
                    n = last_n;
            }
            CHECK(n >= 1 && raws[n - 1].axis_count >= 4u);
            CHECK(raws[n - 1].axis_raw[1] > 1024);
            /* удержание: даже без изменений поток сэмплов продолжается */
            last_n = 0;
            for (i = 0; i < 90; i++) {
                hid__keyboard_poll_raw((mt_tick_t)(7000 + i));
                last_n = hid_poll_raw(raws, 8);
            }
            CHECK(last_n >= 1 && raws[last_n - 1].axis_raw[1] > 1024);
        }
        keys[HID_KB_PITCH_FWD] = 0u;
        CHECK(hid__virtual_set_keys(keys) == 0);
        CHECK(hid_close() == 0);
    }

    /* backend_supported / request_device / ошибки */
    CHECK(hid_backend_supported(HID_BACKEND_REPLAY) == 1);
    CHECK(hid_backend_supported(HID_BACKEND_AUTO) == 1);
    CHECK(hid_backend_supported((hid_backend)99) == 0);
#if defined(__EMSCRIPTEN__)
    CHECK(hid_backend_supported(HID_BACKEND_HIDAPI) == 0);
    CHECK(hid_request_device() < 0);
#elif defined(MT_HID_TEST_VIRTUAL)
    CHECK(hid_backend_supported(HID_BACKEND_HIDAPI) == 0);
    CHECK(hid_request_device() == 0);
#else
    CHECK(hid_backend_supported(HID_BACKEND_HIDAPI) == 1);
    CHECK(hid_request_device() == 0);
#endif
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = sizeof(cfg);
    cfg.backend = HID_BACKEND_WEBHID;
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) < 0);
    hid_get_status(&st);
    CHECK((st.event_flags & HID_EVT_OPEN_FAILED) != 0u);
    hid_get_status(&st);
    CHECK(st.event_flags == 0u);
}

static void test_enumerate_and_lifecycle(void) {
    hid_device_info devs[4];
    int n;
    int i;

    (void)i;
    CHECK(hid_init() == 0);
    CHECK(hid_init() == 0);
    memset(devs, 0, sizeof(devs));
    n = hid_enumerate(devs, 4);
    CHECK(n >= 0);
#ifdef MT_HID_TEST_VIRTUAL
    CHECK(n == 1);
    CHECK(devs[0].backend == (uint8_t)HID_BACKEND_REPLAY);
    CHECK(devs[0].vendor_id == 0x1209u);
    CHECK(devs[0].usage_page == 1u && devs[0].usage == 5u);
    CHECK(devs[0].report_len == 19u);
    CHECK(devs[0].poll_hz_max == 1000u);
    CHECK(strcmp(devs[0].path, "virtual://edgetx-classic") == 0);
    CHECK(strcmp(devs[0].product, "Virtual EdgeTX Joystick (Classic)") == 0);
    CHECK(hid_enumerate(NULL, 0) == 1);
#else
    for (i = 0; i < n; i++) {
        CHECK(devs[i].backend >= 1u && devs[i].backend <= 6u);
    }
#endif
    CHECK(hid_enumerate(devs, 0) == 0);
    CHECK(hid_enumerate(NULL, 2) < 0);
    CHECK(hid_enumerate(devs, -1) < 0);

    /* open с HID_DEVICE_ANY через профиль AUTO на виртуальном бэкенде */
    hid_shutdown();
    CHECK(hid_init() == 0);
#ifdef MT_HID_TEST_VIRTUAL
    {
        hid_device_config cfg;
        memset(&cfg, 0, sizeof(cfg));
        cfg.struct_size = sizeof(cfg);
        cfg.flags = HID_OPEN_AUTO_RECONNECT | HID_OPEN_STATS_WALLCLOCK;
        CHECK(hid_enumerate(devs, 4) == 1);
        CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
        CHECK(hid_close() == 0);
    }
#endif
    hid_shutdown();
    CHECK(hid_init() == 0);
    hid_shutdown();
    hid_shutdown();
}

/* ---------------------------------------------------------------- T-101 hot-plug */

static void hp_make_dev(hid_device_info *d, uint16_t vid, uint16_t pid, const char *product,
                        const char *path) {
    memset(d, 0, sizeof(*d));
    d->vendor_id = vid;
    d->product_id = pid;
    strncpy(d->path, path, sizeof(d->path) - 1u);
    strncpy(d->product, product, sizeof(d->product) - 1u);
    d->usage_page = 1u;
    d->usage = 5u;
    d->release_number = 0x0100u;
    d->bus = 3u;
    d->backend = (uint8_t)HID_BACKEND_REPLAY;
    d->is_gamepad = 1u;
    d->report_len = 19u;
    d->poll_hz_max = 1000u;
}

static void hp_cfg_auto(hid_device_config *cfg, uint32_t flags) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->struct_size = (uint32_t)sizeof(*cfg);
    cfg->backend = HID_BACKEND_AUTO;
    cfg->channels = 16u;
    cfg->poll_hz = 1000u;
    cfg->read_timeout_ms = 1u;
    cfg->flags = flags;
}

static int hp_find_dev(const char *path) {
    int i;
    hid_device_info d;
    int n = hid__hotplug_device_count();
    for (i = 0; i < n; i++) {
        memset(&d, 0, sizeof(d));
        if (hid__hotplug_device_get(i, &d) == 0 && strcmp(d.path, path) == 0) {
            return i;
        }
    }
    return -1;
}

static void test_hotplug_debug_hook(void) {
    hid_device_info a;
    hid_device_info b;
    hid_device_info ab[2];
    hid_device_info none;
    hid_device_config cfg;
    hid_hotplug_status hs;
    hid_raw_sample r;
    mt_input_tick_sample s;
    uint32_t ev;
    uint32_t refresh0;
    int i;
    int bi;

    memset(&none, 0, sizeof(none));
    hp_make_dev(&a, 0x1209u, 0x4F55u, "Virtual Pocket A", "virtual://hp-a");
    hp_make_dev(&b, 0x1209u, 0x4F56u, "Virtual Pocket B", "virtual://hp-b");
    ab[0] = a;
    ab[1] = b;

    CHECK(hid_init() == 0);
    hp_cfg_auto(&cfg, HID_OPEN_KEYBOARD_FALLBACK | HID_OPEN_AUTO_RECONNECT);
    CHECK(hid__hotplug_debug_set_devices(&a, 1) == 0);
    hid__hotplug_enable(&cfg);
    hid__hotplug_set_preference(NULL, 0);
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
    memset(&hs, 0, sizeof(hs));
    hs.struct_size = (uint32_t)sizeof(hs);
    hid__hotplug_status_get(&hs);
    CHECK(hs.device_open == 1u);
    CHECK(hs.device_count == 1);
    CHECK(hs.active_index == 0 && hs.selected_index == 0);
    CHECK(strcmp(hs.active_path, "virtual://hp-a") == 0);
    CHECK(hs.keyboard_fallback == 0u && hs.manual_keyboard == 0u);
    ev = hid__hotplug_poll();
    CHECK(ev == 0u);
    /* «нет enumerate/refresh на каждом кадре»: 1000 poll без изменений дёшевы. */
    refresh0 = hid__hotplug_refresh_count();
    for (i = 0; i < 1000; i++) {
        CHECK(hid__hotplug_poll() == 0u);
    }
    CHECK(hid__hotplug_refresh_count() == refresh0);

    /* attach второго устройства: активное не меняется, событие attached. */
    CHECK(hid__hotplug_debug_set_devices(ab, 2) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_ATTACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) == 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.device_count == 2 && hs.active_index == 0);
    CHECK(strcmp(hs.active_path, "virtual://hp-a") == 0);

    /* выбор второго устройства (горячее переключение). */
    bi = hp_find_dev("virtual://hp-b");
    CHECK(bi >= 0);
    CHECK(hid__hotplug_select(bi) == 0);
    hid__hotplug_status_get(&hs);
    CHECK(hs.active_index == 0); /* активное устройство первым в списке */
    CHECK(strcmp(hs.active_path, "virtual://hp-b") == 0);
    CHECK(strcmp(hs.selected_path, "virtual://hp-b") == 0);
    CHECK(hs.keyboard_fallback == 0u);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    {
        hid_device_info devs[4];
        int n = hid_enumerate(devs, 4);
        CHECK(n == 2);
        CHECK(strcmp(devs[0].path, "virtual://hp-b") == 0);
    }
    memset(&r, 0, sizeof(r));
    r.axis_count = 8u;
    for (i = 0; i < 8; i++)
        r.axis_raw[i] = 1024;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(9000, &s) == 0);
    CHECK((s.flags & HID_TICK_VALID) != 0u && (s.flags & HID_TICK_NEW) != 0u);

    /* отключение активного B: автопереход на оставшееся A. */
    CHECK(hid__hotplug_debug_set_devices(&a, 1) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_DETACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.device_open == 1u && hs.device_count == 1);
    CHECK(strcmp(hs.active_path, "virtual://hp-a") == 0);
    CHECK(hs.keyboard_fallback == 0u);
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(9001, &s) == 0);
    CHECK((s.flags & HID_TICK_NEW) != 0u);

    /* отключение последнего устройства: переключение на клавиатурный fallback. */
    CHECK(hid__hotplug_debug_set_devices(&none, 0) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_DETACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_KEYBOARD_FALLBACK) != 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.device_count == 0 && hs.active_index == -1);
    CHECK(hs.keyboard_fallback == 1u);
    CHECK(hs.active_backend == (uint8_t)HID_BACKEND_KEYBOARD);
    CHECK(hid_tick_begin(9002, &s) == 0);
    CHECK((s.flags & HID_TICK_VALID) != 0u);

    /* подключение устройства при клавиатурном fallback: автовыход с клавиатуры. */
    CHECK(hid__hotplug_debug_set_devices(&b, 1) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_ATTACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_KEYBOARD_LEFT) != 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.keyboard_fallback == 0u && hs.active_index == 0);
    CHECK(strcmp(hs.active_path, "virtual://hp-b") == 0);

    /* явный выбор клавиатуры: устройство не перехватывает ввод. */
    CHECK(hid__hotplug_select(-1) == 0);
    hid__hotplug_status_get(&hs);
    CHECK(hs.manual_keyboard == 1u && hs.keyboard_fallback == 1u);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_KEYBOARD_FALLBACK) != 0u);
    CHECK(hid__hotplug_debug_set_devices(ab, 2) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_ATTACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) == 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.manual_keyboard == 1u && hs.keyboard_fallback == 1u);
    /* явный выбор устройства возвращает управление. */
    bi = hp_find_dev("virtual://hp-a");
    CHECK(bi >= 0);
    CHECK(hid__hotplug_select(bi) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_KEYBOARD_LEFT) != 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.manual_keyboard == 0u && hs.keyboard_fallback == 0u);
    CHECK(strcmp(hs.active_path, "virtual://hp-a") == 0);
    CHECK(hid__hotplug_select(99) < 0);
    CHECK(hid__hotplug_select_path("virtual://missing") < 0);
    hid_shutdown();
}

static void test_hotplug_preference_and_no_fallback(void) {
    hid_device_info a;
    hid_device_info b;
    hid_device_info ab[2];
    hid_device_info none;
    hid_device_config cfg;
    hid_hotplug_status hs;
    mt_input_tick_sample s;
    uint32_t ev;

    memset(&none, 0, sizeof(none));
    hp_make_dev(&a, 0x1209u, 0x4F55u, "Virtual Pocket A", "virtual://hp-a");
    hp_make_dev(&b, 0x1209u, 0x4F56u, "Virtual Pocket B", "virtual://hp-b");
    ab[0] = a;
    ab[1] = b;

    /* Сохранённое предпочтение B открывается сразу. */
    CHECK(hid_init() == 0);
    hp_cfg_auto(&cfg, HID_OPEN_KEYBOARD_FALLBACK | HID_OPEN_AUTO_RECONNECT);
    CHECK(hid__hotplug_debug_set_devices(ab, 2) == 0);
    hid__hotplug_enable(&cfg);
    hid__hotplug_set_preference("virtual://hp-b", 0);
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
    hid__hotplug_status_get(&hs);
    CHECK(strcmp(hs.active_path, "virtual://hp-b") == 0);
    CHECK(hs.selected_index == 0 && hs.active_index == 0);
    CHECK(hid__hotplug_poll() == 0u);
    hid_shutdown();

    /* Без HID_OPEN_KEYBOARD_FALLBACK: отключение активного закрывает устройство
     * (failsafe, без зависания), клавиатура не включается. */
    CHECK(hid_init() == 0);
    hp_cfg_auto(&cfg, HID_OPEN_AUTO_RECONNECT);
    CHECK(hid__hotplug_debug_set_devices(&a, 1) == 0);
    hid__hotplug_enable(&cfg);
    hid__hotplug_set_preference(NULL, 0);
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
    CHECK(hid__hotplug_poll() == 0u);
    CHECK(hid__hotplug_debug_set_devices(&none, 0) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_DETACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_KEYBOARD_FALLBACK) == 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.device_open == 0u && hs.device_count == 0 && hs.active_index == -1);
    CHECK(hs.keyboard_fallback == 0u);
    CHECK(hid_tick_begin(9500, &s) == 0);
    CHECK((s.flags & (HID_TICK_VALID | HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED)) ==
          (HID_TICK_VALID | HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED));
    hid_shutdown();
}

#ifdef MT_HID_TEST_VIRTUAL
static void test_hotplug_virtual_backend(void) {
    hid_device_config cfg;
    hid_hotplug_status hs;
    hid_raw_sample r;
    mt_input_tick_sample s;
    uint32_t ev;
    int idx;
    int i;

    CHECK(hid_init() == 0);
    CHECK(hid__virtual_device_count() == 1);
    hp_cfg_auto(&cfg, HID_OPEN_KEYBOARD_FALLBACK | HID_OPEN_AUTO_RECONNECT);
    hid__hotplug_enable(&cfg);
    hid__hotplug_set_preference(NULL, 0);
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
    hid__hotplug_status_get(&hs);
    CHECK(strcmp(hs.active_path, "virtual://edgetx-classic") == 0);
    CHECK(hs.device_count == 1);
    CHECK(hid__hotplug_poll() == 0u);

    /* подключение второго виртуального устройства. */
    CHECK(hid__virtual_device_add(0x1209u, 0x4F57u, "Virtual Pocket B", "virtual://pocket-b") >= 0);
    CHECK(hid__virtual_device_count() == 2);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_ATTACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) == 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.device_count == 2);
    idx = hp_find_dev("virtual://pocket-b");
    CHECK(idx >= 0);
    CHECK(hid__hotplug_select(idx) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    hid__hotplug_status_get(&hs);
    CHECK(strcmp(hs.active_path, "virtual://pocket-b") == 0);
    memset(&r, 0, sizeof(r));
    r.axis_count = 8u;
    for (i = 0; i < 8; i++)
        r.axis_raw[i] = 1024;
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(100, &s) == 0);
    CHECK((s.flags & HID_TICK_NEW) != 0u);

    /* отключение активного виртуального устройства -> переход на первое. */
    CHECK(hid__virtual_device_remove("virtual://pocket-b") == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_DETACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.device_count == 1);
    CHECK(strcmp(hs.active_path, "virtual://edgetx-classic") == 0);

    /* отключение всех устройств -> клавиатурный fallback. */
    CHECK(hid__virtual_device_remove("virtual://edgetx-classic") == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_DETACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_KEYBOARD_FALLBACK) != 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.device_count == 0 && hs.keyboard_fallback == 1u);

    /* новое подключение выводит с клавиатуры. */
    CHECK(hid__virtual_device_add(0x1209u, 0x4F57u, "Virtual Pocket B", "virtual://pocket-b") >= 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_ATTACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_KEYBOARD_LEFT) != 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.keyboard_fallback == 0u);
    CHECK(strcmp(hs.active_path, "virtual://pocket-b") == 0);
    hid__virtual_devices_reset();
    CHECK(hid__virtual_device_count() == 1);
    CHECK(hid__hotplug_poll() != 0u);
    hid_shutdown();
}
#endif

static void t144_make_dev(hid_device_info *d, uint16_t vid, uint16_t pid, const char *path,
                          const char *serial, uint8_t backend) {
    memset(d, 0, sizeof(*d));
    d->vendor_id = vid;
    d->product_id = pid;
    snprintf(d->path, sizeof(d->path), "%s", path);
    snprintf(d->serial, sizeof(d->serial), "%s", serial);
    snprintf(d->product, sizeof(d->product), "%s", "Pocket");
    d->usage_page = 1u;
    d->usage = 5u;
    d->backend = backend;
}

static void test_t144_device_keys_and_policy(void) {
    hid_device_info a;
    hid_device_info b;
    hid_device_info list[2];
    hid_device_key_info k1;
    hid_device_key_info k2;
    hid_device_key_info k3;
    hid_device_info di;
    hid_device_config cfg;
    hid_device_info devs[2];
    uint64_t dh = 0x1122334455667788ull;

    /* Уникальный непустой serial — основной ключ. */
    t144_make_dev(&a, 0x1209u, 0x4F54u, "usb://radio-a", "RM-POCKET-1234",
                  (uint8_t)HID_BACKEND_HIDAPI);
    list[0] = a;
    CHECK(hid__device_key_compute(&a, list, 1, dh, &k1) == 0);
    CHECK(k1.kind == HID_DEVICE_KEY_SERIAL && k1.shared == 0u && k1.serial_unique == 1u);
    CHECK(strcmp(k1.key, "serial:RM-POCKET-1234") == 0);
    CHECK(k1.descriptor_hash == dh);

    /* Пустой/общий/дублирующийся serial -> fallback по descriptor hash. */
    t144_make_dev(&b, 0x1209u, 0x4F54u, "usb://radio-b", "0000", (uint8_t)HID_BACKEND_HIDAPI);
    list[0] = b;
    CHECK(hid__device_key_compute(&b, list, 1, dh, &k1) == 0);
    CHECK(k1.kind == HID_DEVICE_KEY_DESCRIPTOR && k1.shared == 1u);
    CHECK(strncmp(k1.key, "desc:1209:4f54:0001:0005:", 25) == 0);
    /* одинаковые пульты без уникального serial делят запись (общий ключ) */
    t144_make_dev(&a, 0x1209u, 0x4F54u, "usb://radio-c", "none", (uint8_t)HID_BACKEND_HIDAPI);
    CHECK(hid__device_key_compute(&a, &a, 1, dh, &k2) == 0);
    CHECK(strcmp(k1.key, k2.key) == 0 && k2.shared == 1u);
    /* дублирующийся serial не считается уникальным */
    t144_make_dev(&a, 0x1209u, 0x4F54u, "usb://dup-a", "SAME-SER", (uint8_t)HID_BACKEND_HIDAPI);
    t144_make_dev(&b, 0x1209u, 0x4F54u, "usb://dup-b", "SAME-SER", (uint8_t)HID_BACKEND_HIDAPI);
    list[0] = a;
    list[1] = b;
    CHECK(hid__device_key_compute(&a, list, 2, dh, &k1) == 0);
    CHECK(k1.kind == HID_DEVICE_KEY_DESCRIPTOR && k1.shared == 1u && k1.serial_unique == 0u);

    /* Без descriptor hash — fallback по стабильному device path. */
    CHECK(hid__device_key_compute(&a, list, 2, 0u, &k1) == 0);
    CHECK(k1.kind == HID_DEVICE_KEY_PATH && k1.shared == 1u);
    CHECK(strncmp(k1.key, "path:1209:4f54:0001:0005:", 25) == 0);
    CHECK(hid__device_key_compute(&b, list, 2, 0u, &k2) == 0);
    CHECK(strcmp(k1.key, k2.key) != 0);

    /* Тестовый/синтетический ключ. */
    CHECK(hid__device_test_key(&k3) == 0);
    CHECK(k3.kind == HID_DEVICE_KEY_TEST && k3.shared == 0u);
    CHECK(strcmp(k3.key, "test:default") == 0);

    /* Политика required: физические HID/joystick требуют калибровку;
     * клавиатура/веб-HID/виртуальный/тест — нет. */
    CHECK(hid_init() == 0);
    {
        static const struct {
            uint8_t backend;
            const char *path;
            int want;
        } cases[] = {
            {(uint8_t)HID_BACKEND_HIDAPI, "usb://real", 1},
            {(uint8_t)HID_BACKEND_HIDAPI, "virtual://vradio", 0},
            {(uint8_t)HID_BACKEND_SDL_JOYSTICK, "sdl://pad", 1},
            {(uint8_t)HID_BACKEND_WEBHID, "web://hid", 0},
            {(uint8_t)HID_BACKEND_GAMEPAD, "web://pad", 0},
            {(uint8_t)HID_BACKEND_REPLAY, "virtual://replay", 0},
        };
        size_t i;
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            t144_make_dev(&devs[0], 0x1209u, 0x4F54u, cases[i].path, "", cases[i].backend);
            CHECK(hid__hotplug_debug_set_devices(devs, 1) == 0);
            CHECK(hid__hotplug_device_key(0, &k1) == 0);
            CHECK((int)k1.calibration_required == cases[i].want);
        }
        /* T-150: клавиатурный backend не попадает в список кандидатов-пультов. */
        t144_make_dev(&devs[0], 0x046du, 0xc31cu, "usb://keyboard", "",
                      (uint8_t)HID_BACKEND_KEYBOARD);
        CHECK(hid__hotplug_debug_set_devices(devs, 1) == 0);
        CHECK(hid__hotplug_device_count() == 0);
    }
    /* Клавиатурный backend и replay не требуют калибровки, keyboard исключён из key. */
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = (uint32_t)sizeof(cfg);
    cfg.backend = HID_BACKEND_KEYBOARD;
    cfg.channels = 16u;
    cfg.poll_hz = 1000u;
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
    CHECK(hid__device_calibration_required() == 0);
    CHECK(hid__device_key_active(&k1) < 0);
    CHECK(hid__device_active_info(&di) == 1);
    CHECK(hid_close() == 0);
    t144_make_dev(&devs[0], 0x1209u, 0x4F54u, "virtual://replay-test", "SER-R1",
                  (uint8_t)HID_BACKEND_REPLAY);
    CHECK(hid__hotplug_debug_set_devices(devs, 1) == 0);
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = (uint32_t)sizeof(cfg);
    cfg.backend = HID_BACKEND_REPLAY;
    cfg.channels = 16u;
    cfg.poll_hz = 1000u;
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
    CHECK(hid__device_calibration_required() == 0);
    CHECK(hid__device_key_active(&k1) == 0);
    CHECK(k1.kind == HID_DEVICE_KEY_SERIAL && k1.calibration_required == 0u);
    CHECK(hid_close() == 0);
    hid_shutdown();
}

/* T-145: hot-plug — замена на том же порту, смена порта с выбором по ключу,
 * безопасное состояние при отключении, клавиатурный fallback и политика T-144. */
static void test_t145_hotplug_flow(void) {
    hid_device_info a;
    hid_device_info b;
    hid_device_info c;
    hid_device_info ab[2];
    hid_device_info one[1];
    hid_device_info none;
    hid_device_config cfg;
    hid_hotplug_status hs;
    hid_device_key_info k;
    hid_raw_sample r;
    mt_input_tick_sample s;
    mt_rc_frame rc;
    uint32_t ev;
    int i;

    memset(&none, 0, sizeof(none));
    memset(&r, 0, sizeof(r));
    r.axis_count = 8u;
    for (i = 0; i < 8; i++)
        r.axis_raw[i] = 1024;

    CHECK(hid_init() == 0);
    hid__hotplug_debug_set_calibration_required(1);
    t144_make_dev(&a, 0x1209u, 0x4F54u, "usb://port1", "HP-A", (uint8_t)HID_BACKEND_REPLAY);
    t144_make_dev(&b, 0x1209u, 0x4F54u, "usb://port2", "HP-B", (uint8_t)HID_BACKEND_REPLAY);
    t144_make_dev(&c, 0x1209u, 0x4F54u, "usb://port1", "HP-C", (uint8_t)HID_BACKEND_REPLAY);
    ab[0] = a;
    ab[1] = b;
    hp_cfg_auto(&cfg, HID_OPEN_KEYBOARD_FALLBACK | HID_OPEN_AUTO_RECONNECT);
    CHECK(hid__hotplug_debug_set_devices(ab, 2) == 0);
    hid__hotplug_enable(&cfg);
    hid__hotplug_set_preference(NULL, 0);
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
    hid__hotplug_status_get(&hs);
    CHECK(strcmp(hs.active_path, "usb://port1") == 0);
    CHECK(hid__device_calibration_required() == 1);
    CHECK(hid__device_key_active(&k) == 0 && strcmp(k.key, "serial:HP-A") == 0);
    CHECK(k.calibration_required == 1u);
    CHECK(hid__hotplug_select_path("usb://port1") == 0);
    CHECK(hid__hotplug_poll() != 0u);

    /* Замена устройства на том же USB-порту (другой serial) — новое устройство. */
    one[0] = c;
    CHECK(hid__hotplug_debug_set_devices(one, 1) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_ATTACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_DETACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    CHECK(hid__device_key_active(&k) == 0 && strcmp(k.key, "serial:HP-C") == 0);
    hid__hotplug_status_get(&hs);
    CHECK(strcmp(hs.active_path, "usb://port1") == 0);

    /* Возврат A+B, выбор A по пути, отключение A -> B, переподключение A на
     * новом порту -> автопереход по стабильному ключу serial:HP-A. */
    CHECK(hid__hotplug_debug_set_devices(ab, 2) == 0);
    CHECK(hid__hotplug_poll() != 0u);
    CHECK(hid__hotplug_select_path("usb://port1") == 0);
    CHECK(hid__hotplug_poll() != 0u);
    CHECK(hid__hotplug_debug_set_devices(&b, 1) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_DETACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    hid__hotplug_status_get(&hs);
    CHECK(strcmp(hs.active_path, "usb://port2") == 0);
    t144_make_dev(&a, 0x1209u, 0x4F54u, "usb://port3", "HP-A", (uint8_t)HID_BACKEND_REPLAY);
    ab[0] = b;
    ab[1] = a;
    CHECK(hid__hotplug_debug_set_devices(ab, 2) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_ATTACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    hid__hotplug_status_get(&hs);
    CHECK(strcmp(hs.active_path, "usb://port3") == 0);
    CHECK(strcmp(hs.selected_path, "usb://port3") == 0);
    CHECK(hid__device_key_active(&k) == 0 && strcmp(k.key, "serial:HP-A") == 0);
    CHECK(hid__device_calibration_required() == 1);

    /* Отключение последнего устройства -> клавиатурный fallback: исключение T-144
     * и безопасный нейтральный RC (газ 1000). */
    CHECK(hid__hotplug_debug_set_devices(&none, 0) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_DETACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_KEYBOARD_FALLBACK) != 0u);
    CHECK(hid__device_calibration_required() == 0);
    CHECK(hid__device_key_active(&k) < 0);
    CHECK(hid_tick_begin(7000, &s) == 0);
    CHECK((s.flags & HID_TICK_VALID) != 0u);
    hid_to_rc(&s, &rc);
    CHECK(rc.rc_us[0] == 1500u && rc.rc_us[1] == 1500u && rc.rc_us[2] == 1500u);
    CHECK(rc.rc_us[3] == 1000u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.keyboard_fallback == 1u && hs.manual_keyboard == 0u);
    CHECK(hid__hotplug_select(-1) == 0);
    CHECK(hid__hotplug_poll() != 0u);
    /* Подключение устройства при ручной клавиатуре не перехватывает ввод. */
    ab[0] = a;
    ab[1] = b;
    CHECK(hid__hotplug_debug_set_devices(ab, 2) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_ATTACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) == 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.manual_keyboard == 1u && hs.keyboard_fallback == 1u);
    hid_shutdown();

    /* Без HID_OPEN_KEYBOARD_FALLBACK: отключение -> safe failsafe (RC нейтраль),
     * переподключение -> восстановление приёма. */
    CHECK(hid_init() == 0);
    hid__hotplug_debug_set_calibration_required(1);
    t144_make_dev(&a, 0x1209u, 0x4F54u, "usb://port1", "HP-A", (uint8_t)HID_BACKEND_REPLAY);
    hp_cfg_auto(&cfg, HID_OPEN_AUTO_RECONNECT);
    CHECK(hid__hotplug_debug_set_devices(&a, 1) == 0);
    hid__hotplug_enable(&cfg);
    hid__hotplug_set_preference(NULL, 0);
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
    CHECK(hid__hotplug_poll() == 0u);
    CHECK(hid__hotplug_debug_set_devices(&none, 0) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_DETACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_KEYBOARD_FALLBACK) == 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.device_open == 0u && hs.device_count == 0 && hs.active_index == -1);
    CHECK(hid_tick_begin(7100, &s) == 0);
    CHECK((s.flags & (HID_TICK_VALID | HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED)) ==
          (HID_TICK_VALID | HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED));
    hid_to_rc(&s, &rc);
    CHECK(rc.rc_us[0] == 1500u && rc.rc_us[1] == 1500u && rc.rc_us[2] == 1500u);
    CHECK(rc.rc_us[3] == 1000u);
    t144_make_dev(&a, 0x1209u, 0x4F54u, "usb://port9", "HP-A", (uint8_t)HID_BACKEND_REPLAY);
    CHECK(hid__hotplug_debug_set_devices(&a, 1) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_ATTACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(7101, &s) == 0);
    CHECK((s.flags & HID_TICK_NEW) != 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.connected == 1u && strcmp(hs.active_path, "usb://port9") == 0);
    hid_shutdown();

    /* virtual:// и клавиатура остаются исключениями T-144 даже с тестовым хуком. */
    CHECK(hid_init() == 0);
    hid__hotplug_debug_set_calibration_required(1);
    t144_make_dev(&a, 0x1209u, 0x4F54u, "virtual://vradio", "V-1", (uint8_t)HID_BACKEND_REPLAY);
    CHECK(hid__hotplug_debug_set_devices(&a, 1) == 0);
    CHECK(hid__hotplug_device_key(0, &k) == 0);
    CHECK(k.calibration_required == 0u && strcmp(k.key, "serial:V-1") == 0);
    hp_cfg_auto(&cfg, HID_OPEN_KEYBOARD_FALLBACK | HID_OPEN_AUTO_RECONNECT);
    hid__hotplug_enable(&cfg);
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
    CHECK(hid__device_calibration_required() == 0);
    hid_shutdown();
}

static void t150_make_dev(hid_device_info *d, uint16_t vid, uint16_t pid, const char *product,
                          const char *path, const char *serial, uint16_t usage_page, uint16_t usage,
                          uint8_t backend) {
    memset(d, 0, sizeof(*d));
    d->vendor_id = vid;
    d->product_id = pid;
    snprintf(d->product, sizeof(d->product), "%s", product);
    snprintf(d->path, sizeof(d->path), "%s", path);
    snprintf(d->serial, sizeof(d->serial), "%s", serial);
    d->usage_page = usage_page;
    d->usage = usage;
    d->backend = backend;
    d->is_gamepad = (usage_page == 1u && (usage == 4u || usage == 5u)) ? 1u : 0u;
    d->report_len = 19u;
}

/* T-150: только контроллеры выбираются активным пультом и попадают в список;
 * MI Mouse A1w Col02 (usage 0xf1f2) и клавиатура игнорируются, не дают событий
 * и переключений; serial-ключ T-144 сохраняется при изменении порядка/портов. */
static void test_t150_controller_only_hotplug(void) {
    hid_device_info pocket;
    hid_device_info pocket2;
    hid_device_info mouse;
    hid_device_info kbd;
    hid_device_info list[4];
    hid_device_info devs[8];
    hid_device_config cfg;
    hid_hotplug_status hs;
    hid_device_key_info k;
    hid_raw_sample r;
    mt_input_tick_sample s;
    mt_rc_frame rc;
    uint32_t ev;
    int i;

    memset(&r, 0, sizeof(r));
    r.axis_count = 8u;
    for (i = 0; i < 8; i++)
        r.axis_raw[i] = 1024;
    t150_make_dev(&pocket, 0x1209u, 0x4F54u, "Radiomaster Pocket Joystick", "usb://rm-pocket",
                  "00000000001B", 1u, 5u, (uint8_t)HID_BACKEND_REPLAY);
    t150_make_dev(&pocket2, 0x1209u, 0x4F54u, "Radiomaster Pocket Joystick", "usb://rm-pocket-2",
                  "00000000001B", 1u, 5u, (uint8_t)HID_BACKEND_REPLAY);
    t150_make_dev(&mouse, 0x2717u, 0x004bu, "MI Mouse A1w", "usb://mi-mouse-col02", "", 0xf1f2u,
                  0xf1f2u, (uint8_t)HID_BACKEND_REPLAY);
    t150_make_dev(&kbd, 0x046du, 0xc31cu, "USB Keyboard", "usb://keyboard", "", 1u, 6u,
                  (uint8_t)HID_BACKEND_REPLAY);

    /* Мышь и клавиатура идут раньше пульта — активным всё равно выбирается пульт. */
    list[0] = mouse;
    list[1] = kbd;
    list[2] = pocket;
    CHECK(hid_init() == 0);
    hid__hotplug_debug_set_calibration_required(1);
    CHECK(hid__hotplug_debug_set_devices(list, 3) == 0);
    hp_cfg_auto(&cfg, HID_OPEN_KEYBOARD_FALLBACK | HID_OPEN_AUTO_RECONNECT);
    hid__hotplug_enable(&cfg);
    hid__hotplug_set_preference(NULL, 0);
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
    memset(&hs, 0, sizeof(hs));
    hs.struct_size = (uint32_t)sizeof(hs);
    hid__hotplug_status_get(&hs);
    CHECK(hs.device_count == 1);
    CHECK(hs.active_index == 0 && hs.selected_index == 0);
    CHECK(strcmp(hs.active_path, "usb://rm-pocket") == 0);
    CHECK(hs.keyboard_fallback == 0u && hs.manual_keyboard == 0u);
    CHECK(hid__device_calibration_required() == 1);
    CHECK(hid__device_key_active(&k) == 0);
    CHECK(strcmp(k.key, "serial:00000000001B") == 0 && k.calibration_required == 1u);
    CHECK(hid_enumerate(devs, 8) == 1);
    CHECK(strcmp(devs[0].path, "usb://rm-pocket") == 0);
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(20000, &s) == 0);
    ev = hid__hotplug_poll();
    CHECK(ev == 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.connected == 1u && strcmp(hs.active_path, "usb://rm-pocket") == 0);

    /* Появление/исчезновение/перестановка мыши и клавиатуры не дают событий. */
    list[0] = pocket;
    list[1] = mouse;
    list[2] = kbd;
    CHECK(hid__hotplug_debug_set_devices(list, 3) == 0);
    ev = hid__hotplug_poll();
    CHECK(ev == 0u);
    list[0] = kbd;
    list[1] = pocket;
    CHECK(hid__hotplug_debug_set_devices(list, 2) == 0); /* мышь исчезла */
    ev = hid__hotplug_poll();
    CHECK(ev == 0u);
    list[0] = mouse;
    list[1] = kbd;
    list[2] = pocket;
    CHECK(hid__hotplug_debug_set_devices(list, 3) == 0); /* мышь появилась */
    ev = hid__hotplug_poll();
    CHECK(ev == 0u);
    list[0] = mouse;
    list[1] = pocket;
    list[2] = kbd;
    CHECK(hid__hotplug_debug_set_devices(list, 3) == 0);
    ev = hid__hotplug_poll();
    CHECK(ev == 0u);
    hid__hotplug_status_get(&hs);
    CHECK(strcmp(hs.active_path, "usb://rm-pocket") == 0);
    CHECK(hs.device_count == 1);
    CHECK(hs.connected == 1u);
    CHECK(hid__device_key_active(&k) == 0);
    CHECK(strcmp(k.key, "serial:00000000001B") == 0);

    /* Реальное отключение пульта при мыши/клавиатуре -> клавиатурный fallback,
     * мышь не выбирается; переподключение на другом порту -> выбор по serial. */
    list[0] = mouse;
    list[1] = kbd;
    CHECK(hid__hotplug_debug_set_devices(list, 2) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_DETACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_KEYBOARD_FALLBACK) != 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.device_count == 0 && hs.active_index == -1);
    CHECK(hs.keyboard_fallback == 1u);
    CHECK(hs.active_path[0] == '\0');
    CHECK(hid__device_calibration_required() == 0);
    CHECK(hid__device_key_active(&k) < 0);
    CHECK(hid_inject_sample(&r) == 0);
    CHECK(hid_tick_begin(20001, &s) == 0);
    hid_to_rc(&s, &rc);
    CHECK(rc.rc_us[0] == 1500u && rc.rc_us[1] == 1500u && rc.rc_us[2] == 1500u);
    CHECK(rc.rc_us[3] == 1000u);

    list[0] = mouse;
    list[1] = kbd;
    list[2] = pocket2;
    CHECK(hid__hotplug_debug_set_devices(list, 3) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_ATTACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_KEYBOARD_LEFT) != 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.device_count == 1 && hs.active_index == 0);
    CHECK(strcmp(hs.active_path, "usb://rm-pocket-2") == 0);
    CHECK(hs.keyboard_fallback == 0u);
    CHECK(hid__device_key_active(&k) == 0);
    CHECK(strcmp(k.key, "serial:00000000001B") == 0 && k.calibration_required == 1u);
    hid_shutdown();

    /* Без HID_OPEN_KEYBOARD_FALLBACK отключение пульта при наличии мыши/клавиатуры
     * закрывает устройство (безопасный нейтральный RC), мышь не выбирается. */
    CHECK(hid_init() == 0);
    hid__hotplug_debug_set_calibration_required(1);
    list[0] = mouse;
    list[1] = kbd;
    list[2] = pocket;
    CHECK(hid__hotplug_debug_set_devices(list, 3) == 0);
    hp_cfg_auto(&cfg, HID_OPEN_AUTO_RECONNECT);
    hid__hotplug_enable(&cfg);
    hid__hotplug_set_preference(NULL, 0);
    CHECK(hid_open(HID_DEVICE_ANY, &cfg) == 0);
    CHECK(hid__hotplug_poll() == 0u);
    list[0] = mouse;
    list[1] = kbd;
    CHECK(hid__hotplug_debug_set_devices(list, 2) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_DETACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_KEYBOARD_FALLBACK) == 0u);
    hid__hotplug_status_get(&hs);
    CHECK(hs.device_open == 0u && hs.device_count == 0 && hs.active_index == -1);
    CHECK(hs.keyboard_fallback == 0u);
    CHECK(hs.active_path[0] == '\0');
    CHECK(hid_tick_begin(20002, &s) == 0);
    CHECK((s.flags & (HID_TICK_VALID | HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED)) ==
          (HID_TICK_VALID | HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED));
    hid_to_rc(&s, &rc);
    CHECK(rc.rc_us[0] == 1500u && rc.rc_us[1] == 1500u && rc.rc_us[2] == 1500u);
    CHECK(rc.rc_us[3] == 1000u);
    list[0] = mouse;
    list[1] = kbd;
    list[2] = pocket;
    CHECK(hid__hotplug_debug_set_devices(list, 3) == 0);
    ev = hid__hotplug_poll();
    CHECK((ev & HID_HOTPLUG_EVT_ATTACHED) != 0u);
    CHECK((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u);
    hid__hotplug_status_get(&hs);
    CHECK(strcmp(hs.active_path, "usb://rm-pocket") == 0);
    CHECK(hid__device_key_active(&k) == 0);
    CHECK(strcmp(k.key, "serial:00000000001B") == 0);
    hid_shutdown();
}

int main(void) {
    test_profile_json();
    test_pure_math();
    test_descriptor_parse();
    test_auto_aux_layouts();
    test_auto_aux_additive();
    test_t250_explicit_priority_over_auto_buttons();
    test_tick_policy();
    test_t250_reopen_preserves_hold();
    test_calibration();
    test_calibration_all_axes();
    test_t099_calibration_edges_and_mapping();
    test_t250_calibration_to_flight_rc();
    test_layout_override_non_hidapi();
    test_replay();
    test_keyboard_and_status();
    test_enumerate_and_lifecycle();
    test_hotplug_debug_hook();
    test_hotplug_preference_and_no_fallback();
    test_t144_device_keys_and_policy();
    test_t145_hotplug_flow();
    test_t150_controller_only_hotplug();
#ifdef MT_HID_TEST_VIRTUAL
    test_hotplug_virtual_backend();
#endif
    hid_shutdown();

    printf("platform_hid_unit: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
