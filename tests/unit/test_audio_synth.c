/* test_audio_synth.c — unit/contract-тесты audio_synth (T-254, ADR-048, v1.1).
 *
 * Покрывают: layout/append-only поля API v1.1; init/shutdown/reinit и валидацию
 * конфигурации; дескриптор дрона (legacy 208/full 348, диапазоны); seqlock/peek и
 * ретраи; очереди impact/event и переполнение; beep/события; детерминизм и as_reset;
 * mute/master/profile; постобработку/лимитер; mic ring (stereo/mono/переполнение);
 * границы block_frames/каналов/структур статистики; первичный BENCH.
 */
#include "audio_internal.h"
#include "mt_api/audio_synth.h"
#include "mt_api/core_math.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

_Static_assert(sizeof(as_telemetry) == 128u, "as_telemetry v1.1 size");
_Static_assert(offsetof(as_telemetry, thrust_n) == 96u, "thrust_n offset");
_Static_assert(offsetof(as_telemetry, v_ax_m_s) == 112u, "v_ax offset");
_Static_assert(offsetof(as_telemetry, _reserved) == 84u, "_reserved offset");
_Static_assert(sizeof(as_impact) == 32u, "as_impact size");
_Static_assert(sizeof(as_event) == 32u, "as_event size");
_Static_assert(offsetof(as_event, type) == 8u, "as_event.type offset");
_Static_assert(offsetof(as_event, strength) == 16u, "as_event.strength offset");
_Static_assert(sizeof(as_drone_desc) == 356u, "as_drone_desc v1.2 size");
_Static_assert(offsetof(as_drone_desc, rotor_pos_frd) == 20u, "rotor_pos offset");
_Static_assert(offsetof(as_drone_desc, _reserved) == 196u, "desc reserved offset");
_Static_assert(offsetof(as_drone_desc, prop_pitch_m) == 208u, "prop_pitch offset");
_Static_assert(offsetof(as_drone_desc, beep_firmware) == 212u, "beep_firmware offset");
_Static_assert(offsetof(as_drone_desc, beep_strength) == 213u, "beep_strength offset");
_Static_assert(offsetof(as_drone_desc, startup_beep_enable) == 214u, "startup offset");
_Static_assert(offsetof(as_drone_desc, beacon_enable) == 215u, "beacon offset");
_Static_assert(offsetof(as_drone_desc, beacon_delay_s) == 216u, "beacon_delay offset");
_Static_assert(offsetof(as_drone_desc, melody) == 220u, "melody offset");
_Static_assert(offsetof(as_drone_desc, prop_gain) == 348u, "prop_gain offset");
_Static_assert(offsetof(as_drone_desc, beep_source) == 352u, "beep_source offset");
_Static_assert(AS_LEGACY_DRONE_DESC_SIZE == 208u, "legacy desc size");
_Static_assert(AS_LEGACY_V11_DRONE_DESC_SIZE == 348u, "legacy v1.1 desc size");
_Static_assert(AS_BEEP_PCM_RING_FRAMES == 32768u, "beep pcm ring frames");
_Static_assert(sizeof(as_config) == 40u, "as_config size");
_Static_assert(offsetof(as_config, flags) == 20u, "as_config.flags offset");
_Static_assert(offsetof(as_config, limiter_ceiling) == 24u, "as_config.ceiling offset");
_Static_assert(sizeof(as_stats) == 72u, "as_stats v1.1 size");
_Static_assert(offsetof(as_stats, blocks_rendered) == 16u, "stats blocks offset");
_Static_assert(offsetof(as_stats, peak_abs) == 40u, "stats peak offset");
_Static_assert(offsetof(as_stats, _pad) == 52u, "stats pad offset");
_Static_assert(offsetof(as_stats, dropped_events) == 56u, "stats dropped_events offset");
_Static_assert(offsetof(as_stats, events_processed) == 64u, "stats events_processed offset");
_Static_assert(sizeof(as_mic_config) == 12u, "as_mic_config size");
_Static_assert(AS_API_VERSION == 0x0140u, "AS_API_VERSION v1.4");

static int checks = 0;
static int fails = 0;

#define CHECK(cond, msg)                                                              \
    do {                                                                              \
        checks++;                                                                     \
        if (!(cond)) {                                                                \
            printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);                    \
            fails++;                                                                  \
        }                                                                             \
    } while (0)

#define AS_PI_LOCAL 3.141592653589793f

static int nearf(float a, float b, float tol) { return mt_fabsf(a - b) <= tol; }

static as_config base_cfg(void) {
    as_config c;
    memset(&c, 0, sizeof(c));
    c.struct_size = (uint32_t)sizeof(c);
    c.sample_rate = 48000u;
    c.max_voices = 64u;
    c.master_gain = 0.8f;
    c.profile = (uint8_t)AS_PROFILE_MEDIUM;
    c.channels = 2u;
    c.block_frames = 256u;
    c.flags = 0u;
    c.limiter_ceiling = 0.89f;
    return c;
}

static as_telemetry make_tele(uint32_t k) {
    as_telemetry t;
    memset(&t, 0, sizeof(t));
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        t.rpm[i] = 12000.0f + 150.0f * (float)i + 40.0f * (float)(k % 7u);
        t.cmd[i] = 0.45f + 0.02f * (float)(k % 5u);
        t.thrust_n[i] = 3.0f + 0.1f * (float)i;
        t.v_ax_m_s[i] = 5.0f + 0.2f * (float)(k % 3u);
    }
    t.airspeed_m_s = 12.0f;
    t.vbat_v = 24.0f;
    t.ibat_a = 25.0f;
    t.wind_gain = 0.7f;
    t.contact = 0.05f;
    t.ambient = 0.03f;
    t.tick = (mt_tick_t)k;
    t.gyro_body[0] = 0.1f;
    t.gyro_body[1] = -0.2f;
    t.gyro_body[2] = 0.05f;
    return t;
}

static uint64_t fnv_bytes(uint64_t h, const void* data, size_t len) {
    const unsigned char* p = (const unsigned char*)data;
    for (size_t i = 0; i < len; ++i) {
        h ^= (uint64_t)p[i];
        h *= 1099511628211ull;
    }
    return h;
}

static int all_finite(const float* buf, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (!mt_is_finite(buf[i])) return 0;
    }
    return 1;
}

static float max_abs(const float* buf, size_t n) {
    float m = 0.0f;
    for (size_t i = 0; i < n; ++i) {
        float a = mt_fabsf(buf[i]);
        if (a > m) m = a;
    }
    return m;
}

static int all_zero(const float* buf, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (buf[i] != 0.0f) return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ init */

static void test_init_shutdown_reinit(void) {
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init default ok");
    CHECK(as_get_master_gain() == 0.8f, "default master gain 0.8");
    CHECK(as__g.sample_rate == 48000u, "sample rate 48000");
    CHECK(as__g.block_frames == ((as__g.profile_cur == (uint8_t)AS_PROFILE_LOW) ? 512u : 256u),
          "default block by profile (LOW 512, MEDIUM/HIGH 256)");
    CHECK(as__g.base_channels == 2u, "default channels 2");
    CHECK(as__g.max_voices == 64u, "default max voices 64");
    CHECK(as__g.limiter_ceiling == 0.89f, "default ceiling 0.89");
    CHECK(as__g.desc_cur.beep_firmware == AS_BEEP_FIRMWARE_BLUEJAY, "default Bluejay beeps");
    CHECK(as__g.desc_cur.startup_beep_enable == 1u, "default startup beep on");
    CHECK(as__g.desc_cur.beacon_enable == 1u, "default beacon on");
    CHECK(as__g.desc_cur.beep_strength == 40u, "default beep strength 40");
    CHECK(as__g.desc_cur.prop_pitch_m == 0.11684f, "default prop pitch");
    CHECK(as__g.desc_cur.beacon_delay_s == 600.0f, "default beacon delay 600");
    CHECK(as__g.desc_cur.prop_gain == 1.0f, "default prop_gain 1");
    CHECK(as__g.desc_cur.beep_source == AS_BEEP_SOURCE_SYNTH, "default beep_source SYNTH");
#ifdef __EMSCRIPTEN__
    CHECK(as__g.profile_cur == (uint8_t)AS_PROFILE_LOW, "WASM AUTO resolves Low");
    CHECK(as__g.os_factor_cur == 2u, "WASM AUTO Low => OS x2");
#else
    CHECK(as__g.profile_cur == (uint8_t)AS_PROFILE_MEDIUM, "desktop AUTO resolves Medium");
    CHECK(as__g.os_factor_cur == 4u, "AUTO desktop => Medium OS x4");
#endif
    CHECK(as__g.post_os_cur == AS_POST_OS_DEFAULT, "postfx OS x4 default");
    CHECK(as__g.desc_cur._reserved[0] == 0.0f, "default desc reserved 0");

    /* Таблица синусов: 1024+1, ключевые точки. */
    CHECK(as__g.sine[0] == 0.0f, "sine[0] == 0");
    CHECK(nearf(as__g.sine[256], 1.0f, 2.0e-4f), "sine[256] ~ 1");
    CHECK(nearf(as__g.sine[512], 0.0f, 2.0e-4f), "sine[512] ~ 0");
    CHECK(nearf(as__g.sine[768], -1.0f, 2.0e-4f), "sine[768] ~ -1");
    CHECK(as__g.sine[1024] == as__g.sine[0], "sine[1024] wraps sine[0]");

    as_stats st;
    memset(&st, 0, sizeof(st));
    st.struct_size = (uint32_t)sizeof(st);
    as_get_stats(&st);
    CHECK(st.struct_size == sizeof(as_stats), "stats size echo");
    CHECK(st.blocks_rendered == 0u, "stats blocks zero after init");
    CHECK(st.active_voices == 0u, "stats active zero after init");
    CHECK(st.cpu_load == 0.0f && st.max_block_us == 0.0f, "stats timing placeholders zero");
    CHECK(st.peak_abs == 0.0f, "stats peak zero");
    CHECK(st.dropped_events == 0u && st.dropped_impacts == 0u, "stats drops zero");
    CHECK(st.events_processed == 0u, "stats events processed zero");

    /* Повторный init переинициализирует состояние. */
    float out[256 * 2];
    as_telemetry t = make_tele(0u);
    as_push_telemetry(&t);
    as_render(out, 256u, 2u);
    st.struct_size = (uint32_t)sizeof(st);
    as_get_stats(&st);
    CHECK(st.blocks_rendered == 1u, "blocks rendered 1");
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "reinit ok");
    st.struct_size = (uint32_t)sizeof(st);
    as_get_stats(&st);
    CHECK(st.blocks_rendered == 0u, "reinit resets blocks");
    CHECK(st.active_voices == 0u, "reinit resets active voices");

    as_shutdown();
    CHECK(as__g.initialized == 0, "shutdown clears initialized");
    memset(out, 0x11, sizeof(out));
    as_render(out, 256u, 2u);
    CHECK(out[0] == *(float*)&(unsigned){0x11111111u} || out[0] == 0.0f || mt_is_finite(out[0]),
          "render after shutdown no crash");
    CHECK(as_set_drone_desc(NULL) == MT_ERR_INVALID, "desc after shutdown invalid");
    as_telemetry pk;
    CHECK(as_peek_telemetry(&pk) == 0, "peek after shutdown 0");
    as_mic_config mc;
    memset(&mc, 0, sizeof(mc));
    mc.struct_size = (uint32_t)sizeof(mc);
    mc.sample_rate = 48000u;
    mc.channels = 2u;
    CHECK(as_mic_enable(&mc) == MT_ERR_INVALID, "mic enable after shutdown invalid");
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "reinit after shutdown ok");
    CHECK(as__g.initialized == 1, "initialized after reinit");
}

static void test_init_validation(void) {
    as_config c = base_cfg();
    c.struct_size = 12u;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "cfg wrong struct_size");
    c = base_cfg();
    c.sample_rate = 44100u;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "cfg sample_rate 44100 rejected");
    CHECK(as_init(NULL, 44100u, 0u) == MT_ERR_INVALID, "param sample_rate 44100 rejected");
    c = base_cfg();
    c.max_voices = 65u;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "max_voices 65 rejected");
    CHECK(as_init(NULL, 0u, 65u) == MT_ERR_INVALID, "param max_voices 65 rejected");
    c = base_cfg();
    c.channels = 0u;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "channels 0 rejected");
    c.channels = 3u;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "channels 3 rejected");
    c = base_cfg();
    c.block_frames = 128u;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "block_frames 128 rejected");
    c.block_frames = 257u;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "block_frames not multiple 32 rejected");
    c.block_frames = 544u;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "block_frames 544 rejected");
    c.block_frames = 320u;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "block_frames 320 accepted");
    CHECK(as__g.block_frames == 320u, "block_frames stored 320");
    c = base_cfg();
    c.profile = 3u;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "profile 3 rejected");
    c.profile = (uint8_t)AS_PROFILE_AUTO;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "profile AUTO accepted");
#if defined(__EMSCRIPTEN__)
    CHECK(as__g.profile_cur == (uint8_t)AS_PROFILE_LOW, "AUTO => LOW on WASM");
#else
    CHECK(as__g.profile_cur == (uint8_t)AS_PROFILE_MEDIUM, "AUTO => MEDIUM on desktop");
#endif
    c = base_cfg();
    c.flags = 0x0200u;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "unknown flag bit rejected");
    c = base_cfg();
    c._reserved[1] = 1.0f;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "non-zero config reserved rejected");
    c = base_cfg();
    c.master_gain = 1.6f;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "master_gain > 1.5 rejected");
    c.master_gain = -0.1f;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "master_gain < 0 rejected");
    c.master_gain = MT_NAN;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "master_gain NaN rejected");
    c = base_cfg();
    c.limiter_ceiling = 0.05f;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "ceiling too low rejected");
    c.limiter_ceiling = 1.1f;
    CHECK(as_init(&c, 0u, 0u) == MT_ERR_INVALID, "ceiling too high rejected");
    c.limiter_ceiling = 0.0f;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "ceiling 0 => default");
    CHECK(as__g.limiter_ceiling == 0.89f, "ceiling default 0.89");
    c = base_cfg();
    c.profile = (uint8_t)AS_PROFILE_LOW;
    c.block_frames = 0u;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "LOW block 0 accepted");
    CHECK(as__g.block_frames == 512u, "LOW default block 512");
    c.block_frames = 512u;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "block 512 accepted");
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "restore default init");
}

static void test_desc_validation(void) {
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init for desc tests");
    CHECK(as_set_drone_desc(NULL) == MT_ERR_INVALID, "desc NULL rejected");
    as_drone_desc d;
    memset(&d, 0, sizeof(d));
    d.struct_size = 123u;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc wrong struct_size rejected");

    /* Zero-filled full-size desc: скаляры получают дефолты, явные выключатели — 0/NONE. */
    memset(&d, 0, sizeof(d));
    d.struct_size = (uint32_t)sizeof(d);
    CHECK(as_set_drone_desc(&d) == MT_OK, "zero-filled full desc accepted");
    float tmp[256 * 2];
    as_render(tmp, 256u, 2u);
    CHECK(as__g.desc_cur.pole_pairs[0] == 7u, "desc default pole_pairs 7");
    CHECK(as__g.desc_cur.blades[0] == 3u, "desc default blades 3");
    CHECK(as__g.desc_cur.pwm_khz[0] == 24u, "desc default pwm 24");
    CHECK(as__g.desc_cur.rpm_max[0] == 40000.0f, "desc default rpm_max");
    CHECK(as__g.desc_cur.prop_dia_m == 0.127f, "desc default prop_dia");
    CHECK(as__g.desc_cur.prop_pitch_m == 0.11684f, "desc default prop_pitch");
    CHECK(as__g.desc_cur.frame_mode_count == 6u, "desc default frame modes 6");
    CHECK(as__g.desc_cur.frame_modes_hz[0] == 118.0f, "desc default mode0 hz");
    CHECK(as__g.desc_cur.frame_modes_q[5] == 14.0f, "desc default mode5 q");
    CHECK(as__g.desc_cur.motor_gain == 1.0f, "desc default motor_gain 1");
    CHECK(as__g.desc_cur.wind_lp_hz_min == 250.0f, "desc default wind lp 250");
    CHECK(as__g.desc_cur.whistle_q == 18.0f, "desc default whistle q 18");
    CHECK(as__g.desc_cur.esc_gain == 0.05f, "desc default esc_gain 0.05");
    CHECK(as__g.desc_cur.beep_firmware == AS_BEEP_FIRMWARE_NONE, "full desc firmware 0 => NONE");
    CHECK(as__g.desc_cur.beep_strength == 40u, "desc default beep strength 40");
    CHECK(as__g.desc_cur.startup_beep_enable == 0u, "full desc startup 0 stays off");
    CHECK(as__g.desc_cur.beacon_enable == 0u, "full desc beacon 0 stays off");
    CHECK(as__g.desc_cur.beacon_delay_s == 600.0f, "desc default beacon delay 600");
    CHECK(as__g.desc_cur.prop_gain == 1.0f, "full zero prop_gain => 1.0");
    CHECK(as__g.desc_cur.beep_source == AS_BEEP_SOURCE_SYNTH, "full beep_source 0 => SYNTH");

    /* Legacy-префикс 208: новые поля получают дефолты Bluejay/старт/маяк/v1.2. */
    memset(&d, 0, sizeof(d));
    d.struct_size = AS_LEGACY_DRONE_DESC_SIZE;
    d.motor_gain = 1.0f;
    CHECK(as_set_drone_desc(&d) == MT_OK, "legacy 208 desc accepted");
    as_render(tmp, 256u, 2u);
    CHECK(as__g.desc_cur.struct_size == sizeof(as_drone_desc), "legacy 208 normalized size");
    CHECK(as__g.desc_cur.beep_firmware == AS_BEEP_FIRMWARE_BLUEJAY, "legacy desc Bluejay");
    CHECK(as__g.desc_cur.startup_beep_enable == 1u, "legacy desc startup on");
    CHECK(as__g.desc_cur.beacon_enable == 1u, "legacy desc beacon on");
    CHECK(as__g.desc_cur.beep_strength == 40u, "legacy desc strength 40");
    CHECK(as__g.desc_cur.prop_pitch_m == 0.11684f, "legacy desc prop_pitch default");
    CHECK(as__g.desc_cur.beacon_delay_s == 600.0f, "legacy desc delay 600");
    CHECK(as__g.desc_cur.prop_gain == 1.0f, "legacy 208 prop_gain default 1.0");
    CHECK(as__g.desc_cur.beep_source == AS_BEEP_SOURCE_SYNTH, "legacy 208 beep_source SYNTH");

    /* Legacy-префикс 348 (v1.1): только новые поля v1.2 получают дефолты. */
    memset(&d, 0, sizeof(d));
    d.struct_size = AS_LEGACY_V11_DRONE_DESC_SIZE;
    d.beep_firmware = AS_BEEP_FIRMWARE_BLHELI_S;
    d.beep_strength = 80u;
    CHECK(as_set_drone_desc(&d) == MT_OK, "legacy 348 desc accepted");
    as_render(tmp, 256u, 2u);
    CHECK(as__g.desc_cur.struct_size == sizeof(as_drone_desc), "legacy 348 normalized size");
    CHECK(as__g.desc_cur.beep_firmware == AS_BEEP_FIRMWARE_BLHELI_S, "legacy 348 keeps firmware");
    CHECK(as__g.desc_cur.beep_strength == 80u, "legacy 348 keeps strength");
    CHECK(as__g.desc_cur.prop_gain == 1.0f, "legacy 348 prop_gain default 1.0");
    CHECK(as__g.desc_cur.beep_source == AS_BEEP_SOURCE_SYNTH, "legacy 348 beep_source SYNTH");

    /* Явная v1.1 конфигурация. */
    memset(&d, 0, sizeof(d));
    d.struct_size = (uint32_t)sizeof(d);
    d.prop_pitch_m = 0.0889f;
    d.beep_firmware = AS_BEEP_FIRMWARE_BLHELI_S;
    d.beep_strength = 80u;
    d.startup_beep_enable = 1u;
    d.beacon_enable = 1u;
    d.beacon_delay_s = 30.0f;
    d.melody[0] = 2u;
    d.melody[127] = 58u;
    CHECK(as_set_drone_desc(&d) == MT_OK, "custom v1.1 desc accepted");
    as_render(tmp, 256u, 2u);
    CHECK(as__g.desc_cur.prop_pitch_m == 0.0889f, "custom prop_pitch applied");
    CHECK(as__g.desc_cur.beep_firmware == AS_BEEP_FIRMWARE_BLHELI_S, "custom firmware applied");
    CHECK(as__g.desc_cur.beep_strength == 80u, "custom strength applied");
    CHECK(as__g.desc_cur.beacon_delay_s == 30.0f, "custom delay applied");
    CHECK(as__g.desc_cur.melody[0] == 2u && as__g.desc_cur.melody[127] == 58u,
          "custom melody copied");

    /* Невалидные значения. */
    memset(&d, 0, sizeof(d));
    d.struct_size = (uint32_t)sizeof(d);
    d._reserved[0] = 1.0f;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc reserved nonzero rejected");
    memset(&d, 0, sizeof(d));
    d.struct_size = (uint32_t)sizeof(d);
    d.pwm_khz[1] = 33u;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc pwm 33 rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.spin_dir[0] = 2u;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc spin_dir 2 rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.pole_pairs[0] = 33u;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc pole_pairs 33 rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.blades[0] = 9u;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc blades 9 rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.rpm_max[0] = 50.0f;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc rpm_max 50 rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.prop_dia_m = 0.001f;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc prop_dia tiny rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.frame_mode_count = 1u;
    d.frame_modes_hz[0] = 0.45f * 48000.0f;
    d.frame_modes_q[0] = 10.0f;
    d.frame_modes_gain[0] = 1.0f;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc mode freq >= 0.45Fs rejected");
    d.frame_modes_hz[0] = 1000.0f;
    d.frame_modes_q[0] = 0.5f;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc mode Q 0.5 rejected");
    d.frame_modes_q[0] = 65.0f;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc mode Q 65 rejected");
    d.frame_modes_q[0] = 10.0f;
    d.frame_modes_gain[0] = -1.0f;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc mode gain -1 rejected");
    d.frame_modes_gain[0] = 1.0f;
    d.frame_mode_count = 7u;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc mode count 7 rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.prop_pitch_m = -0.1f;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc negative pitch rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.beep_firmware = 5u;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc firmware 5 rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.startup_beep_enable = 2u;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc startup 2 rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.beacon_enable = 2u;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc beacon 2 rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.beacon_delay_s = -1.0f;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc negative beacon delay rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.motor_gain = MT_NAN;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc NaN motor_gain rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.rotor_pos_frd[0][1] = MT_INF;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "desc Inf rotor pos rejected");

    /* v1.2: prop_gain диапазон/дефолт и beep_source 0|1. */
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.prop_gain = 2.5f;
    d.beep_source = AS_BEEP_SOURCE_FIRMWARE;
    CHECK(as_set_drone_desc(&d) == MT_OK, "v1.2 custom prop_gain/firmware accepted");
    as_render(tmp, 256u, 2u);
    CHECK(as__g.desc_cur.prop_gain == 2.5f, "prop_gain applied");
    CHECK(as__g.desc_cur.beep_source == AS_BEEP_SOURCE_FIRMWARE, "beep_source applied");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.prop_gain = -0.1f;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "negative prop_gain rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.prop_gain = 10.5f;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "prop_gain > 10 rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.prop_gain = MT_NAN;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "NaN prop_gain rejected");
    d = (as_drone_desc){0};
    d.struct_size = (uint32_t)sizeof(d);
    d.beep_source = 2u;
    CHECK(as_set_drone_desc(&d) == MT_ERR_INVALID, "unknown beep_source rejected");
}

/* T-263: серия as_set_drone_desc без промежуточного as_render не должна терять
 * последний дескриптор (ABA parity в desc_requested/desc_applied). */
static as_drone_desc make_desc_variant(float motor_gain, float prop_gain,
                                       uint8_t beep_firmware, uint8_t beep_source) {
    as_drone_desc d;
    memset(&d, 0, sizeof(d));
    d.struct_size = (uint32_t)sizeof(d);
    d.motor_gain = motor_gain;
    d.prop_gain = prop_gain;
    d.beep_firmware = beep_firmware;
    d.beep_source = beep_source;
    return d;
}

static int desc_fields_match(const as_drone_desc* d, float motor_gain, float prop_gain,
                             uint8_t beep_firmware, uint8_t beep_source) {
    return nearf(d->motor_gain, motor_gain, 1e-6f) && nearf(d->prop_gain, prop_gain, 1e-6f) &&
           d->beep_firmware == beep_firmware && d->beep_source == beep_source;
}

static void test_desc_latest_update(void) {
    float out[256 * 2];
    const as_drone_desc def = make_desc_variant(1.0f, 1.0f, AS_BEEP_FIRMWARE_BLUEJAY,
                                                AS_BEEP_SOURCE_SYNTH);
    const as_drone_desc A = make_desc_variant(0.25f, 0.5f, AS_BEEP_FIRMWARE_BLUEJAY,
                                              AS_BEEP_SOURCE_SYNTH);
    const as_drone_desc B = make_desc_variant(2.0f, 2.5f, AS_BEEP_FIRMWARE_BLHELI_S,
                                              AS_BEEP_SOURCE_FIRMWARE);
    const as_drone_desc C = make_desc_variant(4.0f, 5.0f, AS_BEEP_FIRMWARE_NONE,
                                              AS_BEEP_SOURCE_SYNTH);

    /* Начальный apply одиночного desc без регрессии. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init desc latest single");
    CHECK(desc_fields_match(&as__g.desc_cur, def.motor_gain, def.prop_gain, def.beep_firmware,
                            def.beep_source),
          "initial default desc");
    CHECK(as_set_drone_desc(&A) == MT_OK, "single desc accepted");
    as_render(out, 256u, 2u);
    CHECK(desc_fields_match(&as__g.desc_cur, A.motor_gain, A.prop_gain, A.beep_firmware,
                            A.beep_source),
          "initial single desc applied on first render");

    /* Чётное число обновлений (2) без рендера: применяется последний desc. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init desc latest even2");
    CHECK(as_set_drone_desc(&B) == MT_OK, "even2 update 1");
    CHECK(as_set_drone_desc(&C) == MT_OK, "even2 update 2");
    as_render(out, 256u, 2u);
    CHECK(desc_fields_match(&as__g.desc_cur, C.motor_gain, C.prop_gain, C.beep_firmware,
                            C.beep_source),
          "2 updates before render apply last desc C");
    as_drone_desc saved = as__g.desc_cur;
    as_render(out, 256u, 2u);
    CHECK(memcmp(&as__g.desc_cur, &saved, sizeof(saved)) == 0 &&
              desc_fields_match(&as__g.desc_cur, C.motor_gain, C.prop_gain, C.beep_firmware,
                                C.beep_source),
          "repeated render keeps last desc stable");
    CHECK(all_finite(out, 256u * 2u), "render after even desc updates finite");

    /* A -> B -> A (два обновления после старта, финальный A отличен от default). */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init desc latest A-B-A");
    CHECK(as_set_drone_desc(&B) == MT_OK, "A-B-A update B");
    CHECK(as_set_drone_desc(&A) == MT_OK, "A-B-A update A");
    as_render(out, 256u, 2u);
    CHECK(desc_fields_match(&as__g.desc_cur, A.motor_gain, A.prop_gain, A.beep_firmware,
                            A.beep_source),
          "A->B->A applies final desc A");

    /* Нечётное число (3) и чётное (4) без рендера. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init desc latest odd3");
    CHECK(as_set_drone_desc(&A) == MT_OK && as_set_drone_desc(&B) == MT_OK &&
              as_set_drone_desc(&C) == MT_OK,
          "odd3 updates accepted");
    as_render(out, 256u, 2u);
    CHECK(desc_fields_match(&as__g.desc_cur, C.motor_gain, C.prop_gain, C.beep_firmware,
                            C.beep_source),
          "3 updates before render apply last desc C");
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init desc latest even4");
    CHECK(as_set_drone_desc(&A) == MT_OK && as_set_drone_desc(&B) == MT_OK &&
              as_set_drone_desc(&C) == MT_OK && as_set_drone_desc(&A) == MT_OK,
          "even4 updates accepted");
    as_render(out, 256u, 2u);
    CHECK(desc_fields_match(&as__g.desc_cur, A.motor_gain, A.prop_gain, A.beep_firmware,
                            A.beep_source),
          "4 updates before render apply final desc A");

    /* Быстрые обновления (16 и 101) без рендера. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init desc latest rapid16");
    for (uint32_t i = 0u; i < 16u; ++i) {
        as_drone_desc d = make_desc_variant(0.1f + 0.05f * (float)i, 0.2f + 0.07f * (float)i,
                                            (i & 1u) ? AS_BEEP_FIRMWARE_BLHELI_S
                                                     : AS_BEEP_FIRMWARE_BLUEJAY,
                                            AS_BEEP_SOURCE_SYNTH);
        CHECK(as_set_drone_desc(&d) == MT_OK, "rapid16 update accepted");
    }
    as_render(out, 256u, 2u);
    CHECK(desc_fields_match(&as__g.desc_cur, 0.1f + 0.05f * 15.0f, 0.2f + 0.07f * 15.0f,
                            AS_BEEP_FIRMWARE_BLHELI_S, AS_BEEP_SOURCE_SYNTH),
          "16 rapid updates before render apply last desc");

    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init desc latest rapid101");
    for (uint32_t i = 0u; i < 101u; ++i) {
        as_drone_desc d = make_desc_variant(0.2f + 0.03f * (float)i, 0.3f + 0.04f * (float)i,
                                            AS_BEEP_FIRMWARE_BLUEJAY, AS_BEEP_SOURCE_SYNTH);
        CHECK(as_set_drone_desc(&d) == MT_OK, "rapid101 update accepted");
    }
    as_render(out, 256u, 2u);
    CHECK(desc_fields_match(&as__g.desc_cur, 0.2f + 0.03f * 100.0f, 0.3f + 0.04f * 100.0f,
                            AS_BEEP_FIRMWARE_BLUEJAY, AS_BEEP_SOURCE_SYNTH),
          "101 rapid updates before render apply last desc");

    /* Серия после уже применённого desc (applied parity != 0) и финальный A. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init desc latest applied-then-even");
    CHECK(as_set_drone_desc(&A) == MT_OK, "baseline A set");
    as_render(out, 256u, 2u);
    CHECK(desc_fields_match(&as__g.desc_cur, A.motor_gain, A.prop_gain, A.beep_firmware,
                            A.beep_source),
          "baseline A applied");
    CHECK(as_set_drone_desc(&B) == MT_OK && as_set_drone_desc(&C) == MT_OK &&
              as_set_drone_desc(&A) == MT_OK && as_set_drone_desc(&C) == MT_OK,
          "4 updates after applied A accepted");
    as_render(out, 256u, 2u);
    CHECK(desc_fields_match(&as__g.desc_cur, C.motor_gain, C.prop_gain, C.beep_firmware,
                            C.beep_source),
          "even updates after applied desc apply final C");
}

/* -------------------------------------------------------------- seqlock */

static void test_seqlock_peek(void) {
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init seqlock");
    CHECK(as_peek_telemetry(NULL) == 0, "peek NULL returns 0");
    as_telemetry t = make_tele(42u);
    t.thrust_n[3] = 7.5f;
    t.v_ax_m_s[2] = -3.25f;
    t._reserved[1] = 0.0f;
    as_push_telemetry(&t);
    as_telemetry p;
    memset(&p, 0x5A, sizeof(p));
    CHECK(as_peek_telemetry(&p) == 1, "peek success");
    CHECK(memcmp(&p, &t, sizeof(p)) == 0, "peek exact copy incl v1.1 fields");
    CHECK(p.thrust_n[3] == 7.5f && p.v_ax_m_s[2] == -3.25f, "peek v1.1 values");
    as_push_telemetry(NULL); /* no crash */
    CHECK(as_peek_telemetry(&p) == 1 && p.tick == 42u, "peek after NULL push intact");

    /* Искусственно нечётный seq: peek не меняет out и возвращает 0; рендер делает 4 ретрая. */
    as_telemetry sentinel;
    memset(&sentinel, 0x33, sizeof(sentinel));
    as_telemetry saved = sentinel;
    as_atomic_store_u32(&as__g.snap.seq, 1u);
    CHECK(as_peek_telemetry(&sentinel) == 0, "peek odd seq returns 0");
    CHECK(memcmp(&sentinel, &saved, sizeof(sentinel)) == 0, "peek failure leaves out unchanged");
    float out[256 * 2];
    as_render(out, 256u, 2u);
    as_stats st;
    memset(&st, 0, sizeof(st));
    st.struct_size = (uint32_t)sizeof(st);
    as_get_stats(&st);
    CHECK(st.seqlock_retries == 4u, "render odd seq => 4 seqlock retries");
    as_atomic_store_u32(&as__g.snap.seq, 2u);
    as_push_telemetry(&t);
    CHECK(as_peek_telemetry(&p) == 1 && memcmp(&p, &t, sizeof(p)) == 0,
          "peek recovers after odd seq cleared");
}

/* ------------------------------------------------------- queues / events */

static void test_impact_event_queues(void) {
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init queues");
    float out[256 * 2];
    as_stats st;
    memset(&st, 0, sizeof(st));
    st.struct_size = (uint32_t)sizeof(st);
    as_render(out, 256u, 2u);
    CHECK(all_zero(out, 256u * 2u), "silent render with zero telemetry");
    as_get_stats(&st);
    CHECK(st.active_voices == 0u, "no active voices in silence");
    CHECK(st.blocks_rendered == 1u, "blocks rendered after silent block");

    /* Активная телеметрия. */
    as_telemetry t = make_tele(0u);
    as_push_telemetry(&t);
    as_render(out, 256u, 2u);
    as_get_stats(&st);
    CHECK(st.active_voices == AS_MOTORS, "4 rotor voices active");
    CHECK(all_finite(out, 256u * 2u), "render finite");
    CHECK(max_abs(out, 256u * 2u) > 1.0e-4f, "render nonzero with telemetry");
    CHECK(st.peak_abs > 0.0f && st.peak_abs <= 0.89f + 1.0e-6f, "peak within ceiling");

    /* Impact queue: 16 записей, 20 push => 4 dropped, drain по 4 за блок. */
    as_impact imp;
    memset(&imp, 0, sizeof(imp));
    imp.tick = 1u;
    imp.strength = 0.8f;
    imp.pos_frd[0] = 0.1f;
    imp.surface = 1u;
    for (uint32_t i = 0; i < 20u; ++i) as_push_impact(&imp);
    as_get_stats(&st);
    CHECK(st.dropped_impacts == 4u, "impact ring overflow drops 4");
    as_push_telemetry(&t);
    as_render(out, 256u, 2u);
    as_get_stats(&st);
    CHECK(st.active_voices >= AS_MOTORS, "impact voice counted active");
    CHECK(st.dropped_impacts == 4u, "dropped impacts unchanged after drain");
    for (uint32_t b = 0; b < 4u; ++b) {
        as_push_telemetry(&t);
        as_render(out, 256u, 2u);
    }
    as_push_impact(NULL); /* no crash */
    as_get_stats(&st);
    CHECK(st.blocks_rendered == 7u, "blocks count after impacts");

    /* Event queue: 16 записей, 20 push => 4 dropped; drain по 4 за блок. */
    as_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = AS_EVENT_ARM;
    ev.strength = 0.5f;
    for (uint32_t i = 0; i < 20u; ++i) as_push_event(&ev);
    as_get_stats(&st);
    CHECK(st.dropped_events == 4u, "event ring overflow drops 4");
    as_push_telemetry(&t);
    as_render(out, 256u, 2u);
    as_get_stats(&st);
    CHECK(st.events_processed == 4u, "events drained 4 per block");
    CHECK(st.dropped_events == 4u, "dropped events unchanged after drain");
    for (uint32_t b = 0; b < 3u; ++b) {
        as_push_telemetry(&t);
        as_render(out, 256u, 2u);
    }
    as_get_stats(&st);
    CHECK(st.events_processed == 16u, "all queued events processed");

    /* Невалидные события отклоняются и считаются в dropped_events; NULL — no-op. */
    uint64_t before = st.dropped_events;
    memset(&ev, 0, sizeof(ev));
    ev.type = 0u;
    as_push_event(&ev);
    ev.type = 99u;
    as_push_event(&ev);
    ev.type = AS_EVENT_ARM;
    ev.flags = 1u;
    as_push_event(&ev);
    ev.flags = 0u;
    ev._reserved[0] = 1.0f;
    as_push_event(&ev);
    ev._reserved[0] = 0.0f;
    ev.strength = MT_NAN;
    as_push_event(&ev);
    as_push_event(NULL);
    as_get_stats(&st);
    CHECK(st.dropped_events == before + 5u, "5 invalid events dropped");
    ev.strength = 2.0f; /* санитизируется в 1 */
    ev.type = AS_EVENT_RESPAWN;
    as_push_event(&ev);
    as_push_telemetry(&t);
    as_render(out, 256u, 2u);
    as_get_stats(&st);
    CHECK(st.events_processed == 17u, "valid clamped event processed");
    CHECK(as__g.events[0].type == AS_EVENT_ARM || as__g.event_head >= as__g.event_tail,
          "event ring indices sane");
}

/* ---------------------------------------------------- v1.2 PCM/firmware */

static void set_firmware_desc(uint8_t strength) {
    as_drone_desc d;
    memset(&d, 0, sizeof(d));
    d.struct_size = (uint32_t)sizeof(d);
    d.prop_gain = 1.0f;
    d.beep_source = AS_BEEP_SOURCE_FIRMWARE;
    d.beep_strength = strength;
    d.startup_beep_enable = 1u;
    d.beacon_enable = 1u;
    d.beacon_delay_s = 600.0f;
    CHECK(as_set_drone_desc(&d) == MT_OK, "set firmware desc");
}

static float pcm_src[AS_BEEP_PCM_RING_FRAMES + 512u];
static float pcm_out[256u * 2u];

static void fill_pcm_const(float* buf, uint32_t frames, float v) {
    for (uint32_t i = 0; i < frames; ++i) buf[i] = v;
}

static void test_beep_pcm_firmware(void) {
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init pcm synth mode");
    float vals[5] = {MT_NAN, MT_INF, -2.0f, 2.0f, 0.25f};
    CHECK(as_push_beep_pcm(NULL, 4u) == 0u, "push pcm NULL returns 0");
    CHECK(as_push_beep_pcm(vals, 0u) == 0u, "push pcm 0 frames returns 0");
    CHECK(as_push_beep_pcm(vals, 5u) == 5u, "push pcm accepts 5 frames");
    CHECK(as__g.pcm_buf[0] == 0.0f && as__g.pcm_buf[1] == 0.0f, "pcm NaN/Inf sanitized to 0");
    CHECK(as__g.pcm_buf[2] == -1.0f && as__g.pcm_buf[3] == 1.0f, "pcm clamped to [-1,1]");
    CHECK(as__g.pcm_buf[4] == 0.25f, "pcm finite value preserved");

    /* SYNTH: кольцо принимается, но не воспроизводится. */
    fill_pcm_const(pcm_src, 256u, 0.5f);
    as_reset();
    as_push_telemetry(&(as_telemetry){0});
    as_push_beep_pcm(pcm_src, 256u);
    for (uint32_t b = 0; b < 4u; ++b) as_render(pcm_out, 256u, 2u);
    CHECK(all_zero(pcm_out, 256u * 2u), "SYNTH mode pcm ring silent");

    /* Переполнение: принимается 32768, новые теряются. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init pcm overflow");
    fill_pcm_const(pcm_src, AS_BEEP_PCM_RING_FRAMES + 100u, 0.1f);
    uint32_t acc = as_push_beep_pcm(pcm_src, AS_BEEP_PCM_RING_FRAMES + 100u);
    CHECK(acc == AS_BEEP_PCM_RING_FRAMES, "pcm overflow accepts ring capacity");
    CHECK(as_push_beep_pcm(pcm_src, 100u) == 0u, "pcm overflow drops new frames");
    uint32_t used = as__g.pcm_head - as__g.pcm_tail;
    CHECK(used == AS_BEEP_PCM_RING_FRAMES, "pcm ring filled to capacity");

    /* as_reset очищает кольцо (применяется на границе блока). */
    as_reset();
    as_render(pcm_out, 256u, 2u);
    CHECK(as__g.pcm_head == 0u && as__g.pcm_tail == 0u, "as_reset clears pcm ring");

    /* FIRMWARE: PCM звучит в event-шине с gain beep_strength/40. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init pcm firmware");
    set_firmware_desc(40u);
    as_render(pcm_out, 256u, 2u); /* применить desc */
    fill_pcm_const(pcm_src, 4096u, 0.5f);
    CHECK(as_push_beep_pcm(pcm_src, 4096u) == 4096u, "push firmware pcm");
    as_telemetry zero;
    memset(&zero, 0, sizeof(zero));
    for (uint32_t b = 0; b < 4u; ++b) {
        as_push_telemetry(&zero);
        as_render(pcm_out, 256u, 2u);
    }
    float peak40 = max_abs(pcm_out, 256u * 2u);
    CHECK(peak40 > 0.05f && all_finite(pcm_out, 256u * 2u), "firmware pcm audible");
    CHECK(as__g.pcm_head - as__g.pcm_tail == 4096u - 4u * 256u,
          "firmware pcm consumed one frame per 48k output frame");

    /* beep_strength 80 => gain x2. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init pcm firmware x2");
    set_firmware_desc(80u);
    as_render(pcm_out, 256u, 2u);
    CHECK(as_push_beep_pcm(pcm_src, 4096u) == 4096u, "push firmware pcm x2");
    for (uint32_t b = 0; b < 4u; ++b) {
        as_push_telemetry(&zero);
        as_render(pcm_out, 256u, 2u);
    }
    float peak80 = max_abs(pcm_out, 256u * 2u);
    printf("Firmware PCM peak: strength40=%.4f strength80=%.4f\n", (double)peak40,
           (double)peak80);
    CHECK(peak80 > peak40 * 1.5f, "pcm gain scales with beep_strength/40");

    /* FIRMWARE: встроенные ESC-события не синтезируются, состояние обновляется. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init firmware events");
    set_firmware_desc(40u);
    as_render(pcm_out, 256u, 2u);
    as_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = AS_EVENT_STARTUP;
    ev.strength = 1.0f;
    as_push_event(&ev);
    for (uint32_t b = 0; b < 4u; ++b) {
        as_push_telemetry(&zero);
        as_render(pcm_out, 256u, 2u);
    }
    CHECK(all_zero(pcm_out, 256u * 2u), "firmware mode built-in startup silent");
    CHECK(as__g.ev_active == 0, "firmware mode no built-in event voice");
    CHECK(as__g.disarmed == 1, "firmware mode startup updates disarmed state");
    as_stats st;
    memset(&st, 0, sizeof(st));
    st.struct_size = (uint32_t)sizeof(st);
    as_get_stats(&st);
    CHECK(st.events_processed == 1u, "firmware mode event counted processed");

    /* FC buzzer остаётся встроенным при FIRMWARE. */
    as_trigger_beeper(2000u, 100u);
    as_push_telemetry(&zero);
    as_render(pcm_out, 256u, 2u);
    CHECK(max_abs(pcm_out, 256u * 2u) > 1.0e-3f, "FC buzzer stays built-in in firmware mode");

    /* DISABLE_BEEP глушит PCM и встроенные события/buzzer. */
    as_config c = base_cfg();
    c.flags = AS_FLAG_DISABLE_BEEP;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "init firmware disable beep");
    set_firmware_desc(40u);
    as_render(pcm_out, 256u, 2u);
    as_push_beep_pcm(pcm_src, 1024u);
    as_render(pcm_out, 256u, 2u);
    as_trigger_beeper(2000u, 100u);
    as_render(pcm_out, 256u, 2u);
    CHECK(all_zero(pcm_out, 256u * 2u), "DISABLE_BEEP suppresses firmware pcm/buzzer");

    /* RESPAWN очищает кольцо PCM детерминированно. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init pcm respawn");
    set_firmware_desc(40u);
    as_render(pcm_out, 256u, 2u);
    as_push_beep_pcm(pcm_src, 2048u);
    ev = (as_event){0};
    ev.type = AS_EVENT_RESPAWN;
    ev.strength = 1.0f;
    as_push_event(&ev);
    as_push_telemetry(&zero);
    as_render(pcm_out, 256u, 2u);
    CHECK(as__g.pcm_head == 0u && as__g.pcm_tail == 0u, "respawn clears pcm ring");

    /* Детерминизм PCM-пути: одинаковые входы => одинаковые байты. */
    static float a[4u * 256u * 2u];
    static float b[4u * 256u * 2u];
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init pcm determinism 1");
    set_firmware_desc(40u);
    as_render(pcm_out, 256u, 2u);
    for (uint32_t i = 0; i < 1024u; ++i)
        pcm_src[i] = 0.25f * mt_sin(MT_TWO_PI * 500.0f * (float)i / 48000.0f);
    as_push_beep_pcm(pcm_src, 1024u);
    for (uint32_t k = 0; k < 4u; ++k) {
        as_push_telemetry(&zero);
        as_render(a + (size_t)k * 512u, 256u, 2u);
    }
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init pcm determinism 2");
    set_firmware_desc(40u);
    as_render(pcm_out, 256u, 2u);
    as_push_beep_pcm(pcm_src, 1024u);
    for (uint32_t k = 0; k < 4u; ++k) {
        as_push_telemetry(&zero);
        as_render(b + (size_t)k * 512u, 256u, 2u);
    }
    CHECK(memcmp(a, b, sizeof(a)) == 0, "firmware pcm deterministic bytes");
}

/* -------------------------------------------------------------- beep */

static void test_beep_and_events(void) {
    as_config c = base_cfg();
    c.flags = AS_FLAG_DISABLE_BEEP;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "init disable beep");
    float out[256 * 2];
    as_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = AS_EVENT_ARM;
    ev.strength = 1.0f;
    as_push_event(&ev);
    as_render(out, 256u, 2u);
    CHECK(all_zero(out, 256u * 2u), "DISABLE_BEEP suppresses event beep");
    as_stats st;
    memset(&st, 0, sizeof(st));
    st.struct_size = (uint32_t)sizeof(st);
    as_get_stats(&st);
    CHECK(st.events_processed == 1u, "event still counted processed when beep disabled");
    CHECK(st.active_voices == 0u, "no active beep voice with DISABLE_BEEP");
    as_trigger_beeper(1000u, 100u);
    as_render(out, 256u, 2u);
    CHECK(all_zero(out, 256u * 2u), "DISABLE_BEEP suppresses FC beeper");
    as_get_stats(&st);
    CHECK(st.active_voices == 0u, "beeper voice inactive with DISABLE_BEEP");

    /* Bluejay-старт: beep-голос звучит и заканчивается. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init for beep");
    memset(&ev, 0, sizeof(ev));
    ev.type = AS_EVENT_STARTUP;
    ev.strength = 1.0f;
    as_push_event(&ev);
    /* T-256: Bluejay startup = 100 мс pre + мелодия ≈1.04 с + 150 мс хвост;
     * 20 блоков (106.7 мс) — первая нота, 260 блоков (1.387 с) — конец цикла. */
    for (uint32_t b = 0; b < 20u; ++b) as_render(out, 256u, 2u);
    CHECK(max_abs(out, 256u * 2u) > 1.0e-4f, "startup beep produces nonzero");
    as_get_stats(&st);
    CHECK(st.active_voices == 1u, "startup beep voice active");
    for (uint32_t b = 0; b < 240u; ++b) as_render(out, 256u, 2u);
    as_get_stats(&st);
    CHECK(st.active_voices == 0u, "startup beep finished");
    for (uint32_t b = 0; b < 60u; ++b) as_render(out, 256u, 2u);
    CHECK(max_abs(out, 256u * 2u) < 1.0e-4f, "DC tail after beep decays to silence");

    /* Последняя команда бипера перекрывает предыдущую (20 мс вместо 100 мс). */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init beep override");
    as_trigger_beeper(1000u, 100u);
    as_trigger_beeper(2000u, 20u);
    for (uint32_t b = 0; b < 6u; ++b) as_render(out, 256u, 2u);
    as_get_stats(&st);
    CHECK(st.active_voices == 0u, "latest 20ms beep overrides 100ms command");
    for (uint32_t b = 0; b < 30u; ++b) as_render(out, 256u, 2u);
    CHECK(max_abs(out, 256u * 2u) < 1.0e-4f, "silence after short latest beep decays");

    /* Кламп частоты/длительности: (1,1) => 500 Гц / 10 мс (480 сэмплов). */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init beep clamp");
    as_trigger_beeper(1u, 1u);
    as_render(out, 256u, 2u);
    as_get_stats(&st);
    CHECK(st.active_voices == 1u, "clamped beep active first block");
    CHECK(max_abs(out, 256u * 2u) > 1.0e-4f, "clamped beep audible");
    as_render(out, 256u, 2u);
    CHECK(as__g.beep_active == 0, "clamped 10ms beep ends within <=512 samples");
    as_render(out, 256u, 2u);
    as_get_stats(&st);
    CHECK(st.active_voices == 0u, "clamped beep inactive on next block");

    /* Beacon/ARM при firmware NONE не звучат, но событие обрабатывается. */
    as_drone_desc d;
    memset(&d, 0, sizeof(d));
    d.struct_size = (uint32_t)sizeof(d);
    d.beep_firmware = AS_BEEP_FIRMWARE_NONE;
    d.startup_beep_enable = 0u;
    d.beacon_enable = 0u;
    CHECK(as_set_drone_desc(&d) == MT_OK, "desc none firmware");
    for (uint32_t b = 0; b < 60u; ++b) as_render(out, 256u, 2u);
    CHECK(max_abs(out, 256u * 2u) < 1.0e-4f, "DC tail settled before beacon");
    as_stats st0;
    memset(&st0, 0, sizeof(st0));
    st0.struct_size = (uint32_t)sizeof(st0);
    as_get_stats(&st0);
    ev.type = AS_EVENT_BEACON;
    ev.strength = 1.0f;
    as_push_event(&ev);
    as_render(out, 256u, 2u);
    as_get_stats(&st);
    CHECK(st.events_processed == st0.events_processed + 1u, "beacon event processed");
    CHECK(st.active_voices == 0u, "beacon silent with firmware NONE");
    CHECK(max_abs(out, 256u * 2u) < 1.0e-7f, "beacon output silent");
}

/* -------------------------------------------------------- determinism */

static float det_buf1[20u * 256u * 2u];
static float det_buf2[20u * 256u * 2u];

static void run_det_script(float* buf, uint32_t blocks, uint64_t* out_hash) {
    uint64_t h = 1469598103934665603ull;
    for (uint32_t k = 0; k < blocks; ++k) {
        as_telemetry t = make_tele(k);
        as_push_telemetry(&t);
        if (k == 3u) {
            as_impact imp;
            memset(&imp, 0, sizeof(imp));
            imp.strength = 0.8f;
            imp.surface = 1u;
            as_push_impact(&imp);
        }
        if (k == 7u) {
            as_event ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = AS_EVENT_ARM;
            ev.strength = 1.0f;
            as_push_event(&ev);
        }
        if (k == 11u) {
            as_event ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = AS_EVENT_RESPAWN;
            ev.strength = 1.0f;
            as_push_event(&ev);
        }
        as_render(buf + (size_t)k * 256u * 2u, 256u, 2u);
        h = fnv_bytes(h, buf + (size_t)k * 256u * 2u, 256u * 2u * sizeof(float));
    }
    *out_hash = h;
}

static void test_determinism_and_reset(void) {
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init determinism");
    uint64_t h1 = 0u;
    run_det_script(det_buf1, 20u, &h1);
    CHECK(h1 != 0u, "determinism hash non-zero");
    CHECK(all_finite(det_buf1, 20u * 256u * 2u), "det run finite");

    as_reset();
    uint64_t h2 = 0u;
    run_det_script(det_buf2, 20u, &h2);
    CHECK(h1 == h2, "as_reset + same input => same hash");
    CHECK(memcmp(det_buf1, det_buf2, sizeof(det_buf1)) == 0,
          "as_reset + same input => identical bytes");

    /* Свежий init + тот же скрипт => тот же хеш/байты. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "reinit determinism");
    uint64_t h3 = 0u;
    run_det_script(det_buf2, 20u, &h3);
    CHECK(h3 == h1, "fresh init same hash");
    CHECK(memcmp(det_buf1, det_buf2, sizeof(det_buf1)) == 0, "fresh init identical bytes");

    /* Без as_reset состояние фаз продолжается — следующий блок отличается. */
    float a[256 * 2];
    float b[256 * 2];
    as_telemetry t = make_tele(5u);
    as_push_telemetry(&t);
    as_render(a, 256u, 2u);
    as_push_telemetry(&t);
    as_render(b, 256u, 2u);
    CHECK(memcmp(a, b, sizeof(a)) != 0, "consecutive blocks differ (phases advance)");
}

/* ------------------------------------------- mute/master/profile/postfx */

static void test_mute_master_profile(void) {
    float out[256 * 2];
    as_stats st;
    memset(&st, 0, sizeof(st));
    st.struct_size = (uint32_t)sizeof(st);

    /* Master gain: get/set, clamp, NaN. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init master");
    as_set_master_gain(0.7f);
    CHECK(nearf(as_get_master_gain(), 0.7f, 1.0e-6f), "master 0.7 round-trip");
    as_set_master_gain(2.0f);
    CHECK(as_get_master_gain() == 1.5f, "master clamp high 1.5");
    as_set_master_gain(-1.0f);
    CHECK(as_get_master_gain() == 0.0f, "master clamp low 0");
    as_set_master_gain(MT_NAN);
    CHECK(as_get_master_gain() == 0.0f, "master NaN => 0");

    /* Пропорциональность master gain (без сглаживания и без лимитера). */
    as_config c = base_cfg();
    c.flags = AS_FLAG_NO_SMOOTHING;
    c.master_gain = 0.25f;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "init gain 0.25");
    as_telemetry t = make_tele(0u);
    for (uint32_t i = 0; i < AS_MOTORS; ++i) t.cmd[i] = 0.2f;
    as_push_telemetry(&t);
    as_render(out, 256u, 2u);
    float p25 = max_abs(out, 256u * 2u);
    c.master_gain = 0.5f;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "init gain 0.5");
    as_push_telemetry(&t);
    as_render(out, 256u, 2u);
    float p50 = max_abs(out, 256u * 2u);
    CHECK(p25 > 1.0e-4f && p50 > p25, "higher master gain => higher peak");
    CHECK(nearf(p50 / p25, 2.0f, 0.05f), "master gain ratio ~2");

    /* Mute: плавное затухание до точной тишины и восстановление. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init mute");
    as_push_telemetry(&t);
    as_render(out, 256u, 2u);
    CHECK(max_abs(out, 256u * 2u) > 1.0e-4f, "audible before mute");
    as_set_muted(1u);
    int muted_first_nonzero = 0;
    for (uint32_t b = 0; b < 40u; ++b) {
        as_push_telemetry(&t);
        as_render(out, 256u, 2u);
        if (b == 0u && max_abs(out, 256u * 2u) > 0.0f) muted_first_nonzero = 1;
    }
    CHECK(muted_first_nonzero == 1, "mute fades smoothly (first muted block not instantly 0)");
    CHECK(all_zero(out, 256u * 2u), "muted output exactly zero after fade");
    as_get_stats(&st);
    CHECK(st.peak_abs > 0.0f, "peak_abs measured after limiter even when muted");
    as_set_muted(0u);
    as_push_telemetry(&t);
    as_render(out, 256u, 2u);
    CHECK(max_abs(out, 256u * 2u) > 1.0e-4f, "unmute restores audible output");

    /* Profile: LOW/MEDIUM/HIGH различаются числом гармоник; AUTO и смена на границе. */
    uint64_t ph[3] = {0u, 0u, 0u};
    const uint8_t profiles[3] = {(uint8_t)AS_PROFILE_LOW, (uint8_t)AS_PROFILE_MEDIUM,
                                 (uint8_t)AS_PROFILE_HIGH};
    for (uint32_t p = 0; p < 3u; ++p) {
        as_config pc = base_cfg();
        pc.profile = profiles[p];
        pc.flags = AS_FLAG_NO_SMOOTHING;
        CHECK(as_init(&pc, 0u, 0u) == MT_OK, "init profile");
        uint64_t h = 1469598103934665603ull;
        for (uint32_t k = 0; k < 2u; ++k) {
            as_telemetry tt = make_tele(k);
            as_push_telemetry(&tt);
            as_render(out, 256u, 2u);
            CHECK(all_finite(out, 256u * 2u), "profile render finite");
            h = fnv_bytes(h, out, 256u * 2u * sizeof(float));
        }
        ph[p] = h;
    }
    CHECK(ph[0] != ph[2], "LOW vs HIGH output differs (harmonics)");
    CHECK(ph[1] != ph[2], "MEDIUM vs HIGH output differs");
    CHECK(ph[0] != ph[1], "LOW vs MEDIUM output differs");

    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init profile switch");
    CHECK(as_set_profile((as_profile)7) == MT_ERR_INVALID, "set_profile invalid 7");
    CHECK(as_set_profile(AS_PROFILE_HIGH) == MT_OK, "set_profile HIGH ok");
    as_push_telemetry(&t);
    as_render(out, 256u, 2u);
    CHECK(as__g.profile_cur == (uint8_t)AS_PROFILE_HIGH, "profile applied at block boundary");
    CHECK(as_set_profile(AS_PROFILE_AUTO) == MT_OK, "set_profile AUTO ok");
    as_push_telemetry(&t);
    as_render(out, 256u, 2u);
#if defined(__EMSCRIPTEN__)
    CHECK(as__g.profile_cur == (uint8_t)AS_PROFILE_LOW, "AUTO switch => LOW wasm");
#else
    CHECK(as__g.profile_cur == (uint8_t)AS_PROFILE_MEDIUM, "AUTO switch => MEDIUM desktop");
#endif
    as_stats st2;
    memset(&st2, 0, sizeof(st2));
    st2.struct_size = (uint32_t)sizeof(st2);
    as_get_stats(&st2);
    CHECK(st2.blocks_rendered == 2u, "profile switch blocks counted");

    /* Лимитер: worst-case остаётся <= ceiling; DISABLE_POSTFX обходит лимитер. */
    c = base_cfg();
    c.limiter_ceiling = 0.5f;
    c.flags = AS_FLAG_NO_SMOOTHING;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "init limiter 0.5");
    as_telemetry hot;
    memset(&hot, 0, sizeof(hot));
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        hot.rpm[i] = 40000.0f;
        hot.cmd[i] = 1.0f;
    }
    hot.wind_gain = 2.0f;
    hot.airspeed_m_s = 60.0f;
    as_push_telemetry(&hot);
    as_impact imp;
    memset(&imp, 0, sizeof(imp));
    imp.strength = 1.0f;
    as_push_impact(&imp);
    as_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = AS_EVENT_STARTUP;
    ev.strength = 1.0f;
    as_push_event(&ev);
    float worst_peak = 0.0f;
    int worst_ok = 1;
    for (uint32_t b = 0; b < 8u; ++b) {
        as_push_telemetry(&hot);
        as_render(out, 256u, 2u);
        if (!all_finite(out, 256u * 2u)) worst_ok = 0;
        float m = max_abs(out, 256u * 2u);
        if (m > worst_peak) worst_peak = m;
        if (m > 0.5f + 1.0e-5f) worst_ok = 0;
    }
    CHECK(worst_ok == 1, "worst-case finite and <= custom ceiling 0.5");
    CHECK(worst_peak > 0.1f, "worst-case has nonzero output");
    as_get_stats(&st2);
    CHECK(st2.peak_abs <= 0.5f + 1.0e-5f, "stats peak_abs <= ceiling 0.5");
    CHECK(st2.limiter_blocks > 0u, "limiter engaged in worst-case");
    CHECK(st2.peak_abs >= worst_peak - 1.0e-6f, "stats peak covers blocks");

    c.flags = AS_FLAG_NO_SMOOTHING | AS_FLAG_DISABLE_POSTFX;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "init disable postfx");
    as_push_telemetry(&hot);
    as_push_impact(&imp);
    as_push_event(&ev);
    as_render(out, 256u, 2u);
    as_get_stats(&st2);
    CHECK(st2.limiter_blocks == 0u, "DISABLE_POSTFX bypasses limiter");
    CHECK(all_finite(out, 256u * 2u), "DISABLE_POSTFX output finite");
    CHECK(max_abs(out, 256u * 2u) <= 0.5f + 1.0e-5f, "final output clamp to ceiling");
}

/* ------------------------------------------------------------- mic ring */

static float mic_out[66000u * 2u];
static float mic_read_buf[AS_MIC_RING_FRAMES * 2u];

static void test_mic_ring(void) {
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init mic");
    as_mic_config mc;
    memset(&mc, 0, sizeof(mc));
    mc.struct_size = (uint32_t)sizeof(mc);
    mc.sample_rate = 48000u;
    mc.channels = 2u;
    mc.source = AS_MIC_SOURCE_POST_LIMITER;
    CHECK(as_mic_enable(NULL) == MT_ERR_INVALID, "mic NULL invalid");
    as_mic_config bad = mc;
    bad.struct_size = 4u;
    CHECK(as_mic_enable(&bad) == MT_ERR_INVALID, "mic wrong struct_size");
    bad = mc;
    bad.sample_rate = 44100u;
    CHECK(as_mic_enable(&bad) == MT_ERR_INVALID, "mic wrong sample_rate");
    bad = mc;
    bad.channels = 3u;
    CHECK(as_mic_enable(&bad) == MT_ERR_INVALID, "mic channels 3 rejected");
    bad = mc;
    bad.channels = 0u;
    CHECK(as_mic_enable(&bad) == MT_ERR_INVALID, "mic channels 0 rejected");
    bad = mc;
    bad.source = 1u;
    CHECK(as_mic_enable(&bad) == MT_ERR_INVALID, "mic source 1 rejected");
    bad = mc;
    bad._pad = 1u;
    CHECK(as_mic_enable(&bad) == MT_ERR_INVALID, "mic pad nonzero rejected");

    uint32_t och = 99u;
    CHECK(as_mic_read(mic_read_buf, 16u, &och) == 0u && och == 0u, "mic disabled read 0");
    CHECK(as_mic_enable(&mc) == MT_OK, "mic enable stereo");

    as_telemetry t = make_tele(0u);
    as_push_telemetry(&t);
    as_render(mic_out, 256u, 2u);
    och = 99u;
    uint32_t got = as_mic_read(mic_read_buf, 512u, &och);
    CHECK(got == 256u && och == 2u, "mic stereo read returns 256 frames/2ch");
    CHECK(memcmp(mic_read_buf, mic_out, 256u * 2u * sizeof(float)) == 0,
          "mic stereo data equals render output");
    CHECK(as_mic_read(mic_read_buf, 512u, &och) == 0u, "mic ring empty after read");

    as_mic_disable();
    as_push_telemetry(&t);
    as_render(mic_out, 128u, 2u);
    CHECK(as_mic_read(mic_read_buf, 128u, &och) == 0u && och == 0u,
          "mic disabled after disable");

    /* Mono mic из стерео-выхода = среднее каналов. */
    mc.channels = 1u;
    CHECK(as_mic_enable(&mc) == MT_OK, "mic enable mono");
    as_push_telemetry(&t);
    as_render(mic_out, 128u, 2u);
    got = as_mic_read(mic_read_buf, 128u, &och);
    CHECK(got == 128u && och == 1u, "mic mono read 128/1ch");
    int eq_avg = 1;
    for (uint32_t i = 0; i < 128u; ++i) {
        float avg = 0.5f * (mic_out[i * 2u] + mic_out[i * 2u + 1u]);
        if (mic_read_buf[i] != avg) eq_avg = 0;
    }
    CHECK(eq_avg == 1, "mono mic equals average of stereo output");
    as_mic_disable();

    /* Stereo mic из моно-выхода: L=R=моно. */
    mc.channels = 2u;
    CHECK(as_mic_enable(&mc) == MT_OK, "mic enable stereo from mono");
    as_push_telemetry(&t);
    as_render(mic_out, 128u, 1u);
    got = as_mic_read(mic_read_buf, 128u, &och);
    CHECK(got == 128u && och == 2u, "stereo mic from mono render count");
    int eq_dup = 1;
    for (uint32_t i = 0; i < 128u; ++i) {
        if (mic_read_buf[i * 2u] != mic_out[i] || mic_read_buf[i * 2u + 1u] != mic_out[i])
            eq_dup = 0;
    }
    CHECK(eq_dup == 1, "stereo mic duplicates mono output");
    as_mic_disable();

    /* Кольцо и чтение частями через несколько блоков (300 = 256 + 44). */
    CHECK(as_mic_enable(&mc) == MT_OK, "mic enable multi-block");
    as_push_telemetry(&t);
    as_render(mic_out, 300u, 2u);
    uint32_t total_read = 0u;
    uint32_t r1 = as_mic_read(mic_read_buf, 100u, &och);
    CHECK(r1 == 100u && och == 2u, "mic partial read 100");
    total_read += r1;
    uint32_t r2 = as_mic_read(mic_read_buf + r1 * 2u, 100u, &och);
    CHECK(r2 == 100u, "mic partial read second 100");
    total_read += r2;
    uint32_t r3 = as_mic_read(mic_read_buf + total_read * 2u, 100u, &och);
    CHECK(r3 == 100u, "mic partial read third 100");
    total_read += r3;
    CHECK(total_read == 300u, "mic total frames 300");
    CHECK(as_mic_read(mic_read_buf, 10u, &och) == 0u, "mic empty after partial reads");
    CHECK(memcmp(mic_read_buf, mic_out, 300u * 2u * sizeof(float)) == 0,
          "mic concatenated data equals output");
    as_mic_disable();

    /* Переполнение: 66000 фреймов > 65536; новые 464 отбрасываются. */
    CHECK(as_mic_enable(&mc) == MT_OK, "mic enable overflow");
    as_push_telemetry(&t);
    as_render(mic_out, 66000u, 2u);
    got = as_mic_read(mic_read_buf, AS_MIC_RING_FRAMES, &och);
    CHECK(got == AS_MIC_RING_FRAMES && och == 2u, "mic ring holds 65536 frames");
    CHECK(as_mic_read(mic_read_buf, 10u, &och) == 0u, "mic ring empty after overflow read");
    CHECK(memcmp(mic_read_buf, mic_out, (size_t)AS_MIC_RING_FRAMES * 2u * sizeof(float)) == 0,
          "mic overflow keeps oldest 65536 frames");
}

/* ----------------------------------------------------- bounds / timeout */

static void test_bounds_and_timeout(void) {
    as_config bc = base_cfg();
    CHECK(as_init(&bc, 0u, 0u) == MT_OK, "init bounds");
    float out[1024 * 2];
    as_stats st;
    memset(&st, 0, sizeof(st));
    st.struct_size = (uint32_t)sizeof(st);

    as_render(NULL, 256u, 2u);
    as_render(out, 0u, 2u);
    as_render(out, 256u, 0u);
    as_render(out, 256u, 3u);
    as_get_stats(&st);
    CHECK(st.blocks_rendered == 0u, "invalid render args are no-op");

    as_telemetry t = make_tele(0u);
    as_push_telemetry(&t);
    memset(out, 0, sizeof(out));
    as_render(out, 1000u, 2u);
    as_get_stats(&st);
    CHECK(st.blocks_rendered == 4u, "1000 frames / 256 => 4 internal blocks");
    CHECK(all_finite(out, 1000u * 2u), "1000-frame render finite");
    CHECK(max_abs(out, 1000u * 2u) > 1.0e-4f, "1000-frame render nonzero");

    /* block_frames 320: 1000 => 320+320+320+40 = 4 блока. */
    as_config c = base_cfg();
    c.block_frames = 320u;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "init block 320");
    as_push_telemetry(&t);
    as_render(out, 1000u, 2u);
    as_get_stats(&st);
    CHECK(st.blocks_rendered == 4u, "block 320 gives 4 blocks for 1000 frames");

    /* FORCE_MONO: пишем только frames сэмплов, не задевая соседний canary. */
    c = base_cfg();
    c.flags = AS_FLAG_FORCE_MONO;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "init force mono");
    as_push_telemetry(&t);
    for (uint32_t i = 0; i < 512u; ++i) out[i] = 12345.0f;
    as_render(out, 256u, 2u);
    CHECK(out[256] == 12345.0f && out[511] == 12345.0f, "FORCE_MONO doesn't touch beyond mono");
    CHECK(max_abs(out, 256u) > 1.0e-4f, "FORCE_MONO mono output nonzero");

    /* channels=1 в конфиге при запросе 2 — тоже моно. */
    c = base_cfg();
    c.channels = 1u;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "init channels 1");
    as_push_telemetry(&t);
    for (uint32_t i = 0; i < 512u; ++i) out[i] = 12345.0f;
    as_render(out, 256u, 2u);
    CHECK(out[256] == 12345.0f && out[511] == 12345.0f, "cfg channels=1 forces mono");

    /* Таймаут телеметрии: 94 блока для 256/48k; underruns и затухание. */
    bc = base_cfg();
    bc.block_frames = 256u;
    CHECK(as_init(&bc, 0u, 0u) == MT_OK, "init timeout");
    as_push_telemetry(&t);
    as_render(out, 256u, 2u);
    as_get_stats(&st);
    CHECK(st.underruns == 0u, "no underrun right after telemetry");
    float first_peak = max_abs(out, 256u * 2u);
    /* T-263: гейт громкости отпускает с τ=120 мс, поэтому «старт затухания»
     * проверяется после 120 блоков (26 stale-блоков ≈139 мс после таймаута). */
    for (uint32_t b = 0; b < 120u; ++b) as_render(out, 256u, 2u);
    as_get_stats(&st);
    CHECK(st.underruns == 27u, "120 silent blocks => 27 underruns (94-block timeout)");
    float late_peak = max_abs(out, 256u * 2u);
    CHECK(late_peak < first_peak * 0.8f, "timeout starts fading output");
    for (uint32_t b = 0; b < 60u; ++b) as_render(out, 256u, 2u);
    as_get_stats(&st);
    CHECK(st.underruns == 87u, "180 silent blocks => 87 underruns");
    float faded_peak = max_abs(out, 256u * 2u);
    CHECK(faded_peak < first_peak * 0.05f, "timeout fades output toward zero");
    CHECK(st.active_voices == 0u, "rotors inactive after timeout fade");
    as_push_telemetry(&t);
    as_render(out, 256u, 2u);
    as_get_stats(&st);
    CHECK(st.underruns == 87u, "fresh telemetry stops underruns");
    float resumed_peak = max_abs(out, 256u * 2u);
    as_render(out, 256u, 2u);
    as_get_stats(&st);
    CHECK(st.underruns == 87u, "underruns stay after fresh block");
    CHECK(resumed_peak > first_peak * 0.05f, "telemetry resume restores output");
}

static void test_stats_struct_sizes(void) {
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init stats sizes");
    union {
        unsigned char b[72];
        as_stats s;
    } u;
    memset(u.b, 0xAA, sizeof(u.b));
    u.s.struct_size = AS_LEGACY_STATS_SIZE;
    as_get_stats(&u.s);
    CHECK(u.s.struct_size == AS_LEGACY_STATS_SIZE, "legacy stats struct_size kept 56");
    CHECK(u.s.blocks_rendered == 0u && u.s.dropped_impacts == 0u, "legacy stats fields filled");
    int tail_untouched = 1;
    for (size_t i = AS_LEGACY_STATS_SIZE; i < sizeof(u.b); ++i) {
        if (u.b[i] != 0xAA) tail_untouched = 0;
    }
    CHECK(tail_untouched == 1, "legacy stats write doesn't touch bytes 56..71");

    unsigned char saved[72];
    memset(u.b, 0xAA, sizeof(u.b));
    u.s.struct_size = 60u;
    memcpy(saved, u.b, sizeof(saved));
    as_get_stats(&u.s);
    CHECK(memcmp(u.b, saved, sizeof(u.b)) == 0, "invalid stats struct_size leaves out unchanged");

    memset(u.b, 0, sizeof(u.b));
    u.s.struct_size = 0u;
    as_get_stats(&u.s);
    CHECK(u.s.struct_size == sizeof(as_stats), "struct_size 0 filled to 72");
    CHECK(u.s.dropped_events == 0u && u.s.events_processed == 0u, "v1.1 stats fields zero");

    as_stats *null_stats = NULL;
    as_get_stats(null_stats); /* no crash */
    CHECK(1, "as_get_stats(NULL) no crash");
}

static void test_bench(void) {
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init bench");
    as_telemetry t = make_tele(0u);
    as_push_telemetry(&t);
    float out[256 * 2];
    const uint32_t blocks = 2000u;
    clock_t t0 = clock();
    for (uint32_t b = 0; b < blocks; ++b) {
        as_push_telemetry(&t);
        as_render(out, 256u, 2u);
    }
    clock_t t1 = clock();
    double sec = (double)(t1 - t0) / (double)CLOCKS_PER_SEC;
    double us_per_block = (sec * 1.0e6) / (double)blocks;
    double us_per_frame = us_per_block / 256.0;
    double budget = 256.0 / 48.0; /* 5.333 мс */
    printf("BENCH audio_synth: %.2f us/block, %.4f us/frame, %.2f%% of block budget "
           "(2000 blocks x 256, stereo, Medium)\n",
           us_per_block, us_per_frame, 100.0 * (us_per_block * 1.0e-6 * 1.0e3) / budget);
    CHECK(sec >= 0.0, "bench time non-negative");
    as_stats st;
    memset(&st, 0, sizeof(st));
    st.struct_size = (uint32_t)sizeof(st);
    as_get_stats(&st);
    CHECK(st.blocks_rendered == blocks, "bench blocks counted");
    CHECK(all_finite(out, 256u * 2u), "bench output finite");
}

int main(void) {
    test_init_shutdown_reinit();
    test_init_validation();
    test_desc_validation();
    test_desc_latest_update();
    test_seqlock_peek();
    test_impact_event_queues();
    test_beep_pcm_firmware();
    test_beep_and_events();
    test_determinism_and_reset();
    test_mute_master_profile();
    test_mic_ring();
    test_bounds_and_timeout();
    test_stats_struct_sizes();
    test_bench();
    as_shutdown();
    if (fails != 0) {
        printf("test_audio_synth: %d FAIL, %d checks\n", fails, checks);
        return 1;
    }
    printf("test_audio_synth: OK (%d checks)\n", checks);
    return 0;
}
