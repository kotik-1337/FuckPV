/* app_web_audio.h — T-259: чистые преобразования web-аудио (настройки ->
 * as_config/as_drone_desc, телеметрия/события из cp_state, условие вывода).
 * Отдельный приватный слой приложения: не зависит от GL/браузера, поэтому
 * проверяется unit-тестами на desktop и переиспользуется WASM-рантаймом.
 *
 * // thread: main (JS-поток)  // deterministic: yes (без времени/рандома)
 */
#ifndef APP_WEB_AUDIO_H
#define APP_WEB_AUDIO_H

#include <stdint.h>

#include "mt_api/audio_synth.h"
#include "mt_api/core_physics.h"
#include "ui_gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_WEB_AUDIO_SAMPLE_RATE 48000u
#define APP_WEB_AUDIO_CHANNELS 2u
#define APP_WEB_AUDIO_BLOCK_LOW 512u
#define APP_WEB_AUDIO_BLOCK_MED 256u
#define APP_WEB_AUDIO_MAX_FRAMES 2048u

/* Эффективные параметры синтеза из ui_audio_settings. */
typedef struct {
    uint32_t profile;       /* as_profile (LOW/MEDIUM/HIGH/AUTO) */
    uint32_t profile_resolved; /* LOW/MEDIUM/HIGH (AUTO -> LOW в WASM, MEDIUM на desktop) */
    uint32_t block_frames;  /* 256/512 по профилю/качеству */
    uint32_t api_block_frames; /* 0 для AUTO (по профилю в as_init), иначе block_frames */
    uint8_t oversampling;   /* T-266: UI_AUDIO_OVERSAMPLING_* */
    uint32_t os_factor;     /* T-266: AS_OVERSAMPLING_* (0/2/4/8) */
    float master_gain;      /* 0..1 */
    uint8_t beep_firmware;  /* AS_BEEP_FIRMWARE_* (с учётом beeps=0/off) */
    uint8_t beep_strength;  /* 1..255 (80 % -> 40, как дефолт Beep_Strength) */
} app_web_audio_mix;

/* Диагностика применённого дескриптора (для mt_web_audio_info). */
typedef struct {
    uint32_t beep_firmware;
    uint32_t beep_strength;
    uint32_t beep_source; /* AS_BEEP_SOURCE_* (v1.2: SYNTH) */
    uint32_t startup_beep_enable;
    uint32_t beacon_enable;
    uint32_t blades0;
    uint32_t pole_pairs0;
    uint32_t pwm_khz0;
    uint32_t spin_dir0;
    uint32_t rpm_max0;
    uint32_t prop_dia_mm;
    uint32_t prop_pitch_mm;
    uint32_t motor_gain_permille;
    uint32_t prop_gain_permille;
    uint32_t wind_gain_coeff_micro; /* coeff * 1e6 */
} app_web_audio_desc_diag;

/* quality UI (0 auto, 1 low, 2 medium, 3 high) -> as_profile + block_frames. */
void app_web_audio_map_quality(uint8_t quality, uint32_t *profile, uint32_t *resolved,
                               uint32_t *block_frames);
float app_web_audio_master_gain(uint8_t master_pct);
/* T-266: oversampling UI (0 auto..3 x8) -> AS_OVERSAMPLING_* (0/2/4/8). */
uint32_t app_web_audio_map_oversampling(uint8_t oversampling);
uint8_t app_web_audio_map_beep_firmware(uint8_t beep_profile, uint8_t beeps_pct,
                                        uint8_t *beep_strength);
int app_web_audio_build_mix(const ui_audio_settings *s, app_web_audio_mix *out);

/* Собрать as_drone_desc (v1.2, 356 Б) из cp_desc пресета и ui_audio_settings.
 * motors -> motor_gain, props -> prop_gain, wind -> wind_gain_coeff,
 * beeps/beep_profile -> beep_firmware/beep_strength, beep_source=SYNTH;
 * prop/двигатели/ESC — из пресета, rpm_max — оценка RESEARCH-16
 * (kv * cells * 4.2 * 0.70, кламп 5000..80000).
 * Возвращает 1 при успехе, 0 при некорректном входе. */
int app_web_audio_build_desc(const cp_desc *drone, const ui_audio_settings *ua,
                             as_drone_desc *out, app_web_audio_desc_diag *diag);

/* Условие, когда web-вывод должен звучать (focus/visibility/pause/меню). */
int app_web_audio_output_wanted(const ui_audio_settings *ua, int flight_ok,
                                int screen_flight, int modal_none, int loading,
                                int focus, int visible, int paused);

/* Телеметрия каждого тика: rpm/cmd/airspeed/vbat/ibat/wind_gain/contact/
 * gyro_body/thrust_n; v_ax_m_s — оценка по скорости в связанных осях (-vz FRD,
 * 0 => неизвестно на земле/в покое). */
void app_web_audio_fill_telemetry(const cp_state *st, as_telemetry *out);

/* Событие удара на фронте контакта/краша (0 — нет события). prev_contact и
 * was_crashed — предыдущие значения (обновляет вызывающий). */
int app_web_audio_impact_event(const cp_state *st, uint32_t prev_contact, int was_crashed,
                               as_impact *out);

/* T-006: событие Bluejay ESC (cp_esc_event_kind) -> тип события audio_synth.
 * 1 — есть звуковое событие (type_out), 0 — не озвучивается (SAVE_SETTINGS/NONE). */
int app_web_audio_map_esc_event(uint8_t kind, uint8_t tone_id, uint32_t *type_out);

/* T-006: применить реальную мелодию/startup_beep из настроек ESC к desc. */
void app_web_audio_apply_esc_config(as_drone_desc *d, const uint8_t *melody,
                                    uint8_t melody_len, int startup_beep);

#ifdef __cplusplus
}
#endif

#endif /* APP_WEB_AUDIO_H */
