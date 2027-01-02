/* ui_gfx.h — приватный интерфейс UI для графических/оконных/OSD/HUD/VTX настроек
 * (T-098, T-114). Не публичный заголовок include/mt_api: ui_settings заморожен,
 * поэтому расширенные настройки хранятся в ui_ctx и синхронизируются с mt_app
 * через эти функции (персистентность — settings_graphics.json в app_graphics.c).
 *
 * T-114: 7 курируемых пресетов (Performance/Competitive/Balanced/Quality/High/
 * Ultra/True) + Custom. Все поля, кроме window_mode/resolution/vsync (они
 * отвязаны от пресетов), входят в сравнение «совпадает с пресетом»; любое
 * отличие переводит настройки в Custom (сравнение по значениям). */
#ifndef UI_GFX_H
#define UI_GFX_H

#include <stdint.h>

#include "mt_api/ui_layer.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_GFX_RES_COUNT 5u
#define UI_GFX_WINDOW_COUNT 3u
#define UI_GFX_QUALITY_COUNT 3u
#define UI_GFX_VIS_COUNT 4u
#define UI_GFX_CAM_COUNT 5u

#define UI_GFX_PRESET_CUSTOM 7u
#define UI_GFX_PRESET_COUNT 8u /* 7 пресетов + custom */

#define UI_GFX_SCALE_MIN 25u
#define UI_GFX_SCALE_MAX 200u
#define UI_GFX_STRENGTH_MAX 2.0f
#define UI_GFX_HUD_SCALE_DEFAULT 100u
#define UI_GFX_OSD_ALPHA_DEFAULT 80u
/* T-252: прицел-крестик по центру экрана в полёте (вкладка «Интерфейс»,
 * независим от пресетов графики и HUD). */
#define UI_GFX_CROSSHAIR_COUNT 3u
#define UI_GFX_CROSSHAIR_OFF 0u
#define UI_GFX_CROSSHAIR_UI 1u
#define UI_GFX_CROSSHAIR_INVERT 2u
/* Основной цвет UI (UI_COL_HI #d8f4ec) в упаковке render_retro RGBA8. */
#define UI_GFX_CROSSHAIR_UI_RGBA 0xFFECF4D8u
/* T-159: пользовательские FOV и угол подъёма камеры (градусы). */
#define UI_GFX_CAM_FOV_DEFAULT 110u
#define UI_GFX_CAM_FOV_MIN 60u
#define UI_GFX_CAM_FOV_MAX 150u
#define UI_GFX_CAM_FOV_STEP 1u
#define UI_GFX_CAM_TILT_DEFAULT 30u
#define UI_GFX_CAM_TILT_MIN 0u
#define UI_GFX_CAM_TILT_MAX 60u
#define UI_GFX_CAM_TILT_STEP 1u

/* Маска проходов/эффектов постобработки (1:1 с rr__post_controls из
 * src/render/rr_core.h; ui_layer не включает приватный render-заголовок). */
#define UI_GFX_POST_PASS_OPTICS (1u << 0)
#define UI_GFX_POST_PASS_VTX (1u << 1)
#define UI_GFX_POST_PASS_GRADE (1u << 2)
#define UI_GFX_POST_PASS_ALL                                                                       \
    (UI_GFX_POST_PASS_OPTICS | UI_GFX_POST_PASS_VTX | UI_GFX_POST_PASS_GRADE)

#define UI_GFX_POST_FX_AGC (1u << 0)
#define UI_GFX_POST_FX_CRT (1u << 1)
#define UI_GFX_POST_FX_VIGNETTE (1u << 2)
#define UI_GFX_POST_FX_DITHER (1u << 3)
#define UI_GFX_POST_FX_SATURATION (1u << 4)
#define UI_GFX_POST_FX_CA (1u << 5)
#define UI_GFX_POST_FX_PROFILE (1u << 6)
#define UI_GFX_POST_FX_ALL                                                                         \
    (UI_GFX_POST_FX_AGC | UI_GFX_POST_FX_CRT | UI_GFX_POST_FX_VIGNETTE | UI_GFX_POST_FX_DITHER |   \
     UI_GFX_POST_FX_SATURATION | UI_GFX_POST_FX_CA | UI_GFX_POST_FX_PROFILE)

/* T-240/T-241/T-242: численные силы эффектов постобработки в процентах
 * (0 = ВЫКЛ, 100 = поведение по умолчанию, максимум 300 %, шаг стрелок 25 %).
 * Для эффектов, генерируемых радиолинком (noise/snow/chroma/ringing/ghost/
 * sync/dirt/interlace/AGC/vignette/saturation/CA), сила — множитель к
 * значению mt_analog_params (1.0 при 100 %; клип к допустимому диапазону
 * параметра). 0 отключает эффект и сбрасывает его флаг MT_POSTF_*.
 * T-242: виньетка разделена на две настройки:
 *   - UI_GFX_FX_LENS_VIGNETTE_IDX (fx_lens_vignette_pct) — линзовая виньетка
 *     прохода post_optics (базовая HIGH 0.30 * pct/100, clamp 0..1);
 *   - UI_GFX_FX_VIGNETTE_IDX (fx_vignette_pct) — аналоговая виньетка VTX
 *     (post_vtx, mt_vl_post_strength/mt_vl_apply_post_strength). */
#define UI_GFX_FX_PCT_MIN 0u
#define UI_GFX_FX_PCT_MAX 300u
#define UI_GFX_FX_PCT_STEP 25u
#define UI_GFX_FX_PCT_DEFAULT 100u
#define UI_GFX_FX_PCT_COUNT 15u

#define UI_GFX_FX_AGC_IDX 0u
#define UI_GFX_FX_VIGNETTE_IDX 1u
#define UI_GFX_FX_SATURATION_IDX 2u
#define UI_GFX_FX_CA_IDX 3u
#define UI_GFX_FX_NOISE_IDX 4u
#define UI_GFX_FX_SNOW_IDX 5u
#define UI_GFX_FX_CHROMA_IDX 6u
#define UI_GFX_FX_RINGING_IDX 7u
#define UI_GFX_FX_GHOST_IDX 8u
#define UI_GFX_FX_SYNC_IDX 9u
#define UI_GFX_FX_DIRT_IDX 10u
#define UI_GFX_FX_INTERLACE_IDX 11u
#define UI_GFX_FX_MOTION_BLUR_IDX 12u
#define UI_GFX_FX_ROLLING_SHUT_IDX 13u
#define UI_GFX_FX_LENS_VIGNETTE_IDX 14u

/* T-243: 18 настроек-эффектов постобработки (оптика 4 + VTX 11 + грейд 2 +
 * rolling shutter 1); проходы в счётчик мастера НЕ входят. FREEZE не
 * реализован и в список не входит. Согласовано с
 * bench_core.POST_TOGGLE_FIELDS/POST_COUNT_FORMULA. Экран «Постобработка»
 * состоит из 22 строк (master + 3 прохода + 18 настроек), порядок строк —
 * см. ui_gfx_post_row_kind/ui_gfx_post_row_index и UI_POST_ROW_COUNT. */
#define UI_GFX_POST_TOTAL 18u
#define UI_GFX_POST_PASS_COUNT 3u
/* Состояние общего (master) переключателя: 0 = ВЫКЛ (0/N), 1 = ВКЛ (N/N),
 * 2 = промежуточное [x/N] (1..N-1). */
#define UI_GFX_POST_MASTER_OFF 0u
#define UI_GFX_POST_MASTER_ON 1u
#define UI_GFX_POST_MASTER_PARTIAL 2u

/* Режим visibility prep (T-116). */
#define UI_GFX_VIS_OFF 0u
#define UI_GFX_VIS_CONTRAST 1u
#define UI_GFX_VIS_PRESHARP 2u
#define UI_GFX_VIS_CONTRAST_PRESHARP 3u

/* Класс GPU для auto-detect/предупреждений (T-114). */
#define UI_GPU_TIER_UNKNOWN 0u
#define UI_GPU_TIER_WEAK 1u
#define UI_GPU_TIER_GT_9600 2u
#define UI_GPU_TIER_MODERN 3u

/* T-186: постоянный SNR видеотракта (дБ) для теста VTX; диапазон/дефолт/шаг
 * совпадают с MT_VL_SNR_FIXED_* из src/app/video_link.h. */
#define UI_VTX_SNR_DEFAULT 40
#define UI_VTX_SNR_MIN (-10)
#define UI_VTX_SNR_MAX 60
#define UI_VTX_SNR_STEP 1

/* Настройки мощности VTX и SNR (редактируются; сохраняются в settings_ui.json). */
typedef struct {
    uint8_t vtx_power_dbm;      /* 23/27/30 dBm */
    uint8_t vtx_power_override; /* 0 = значение пресета, 1 = выбрано пользователем */
    int8_t vtx_snr_db;          /* T-186: -10..60 дБ, по умолчанию 40 */
    uint8_t reserved;
} ui_vtx_settings;

/* Данные пресета/FC для вкладки «Дрон/VTX» (только чтение). */
typedef struct {
    char antenna[32];
    char frequency[32];
    char mass_tw[48];
    char pid_rates[64];     /* PID/рейты Betaflight (bf-версия, Q13) */
    uint8_t vtx_preset_dbm; /* мощность VTX из пресета (23/27/30) */
    uint8_t has_info;
    uint8_t pid_valid;
    uint8_t reserved;
} ui_drone_info;

typedef struct {
    /* Служебные поля пресета. */
    uint8_t preset;      /* 0..6 пресет, 7 = custom */
    uint8_t base_preset; /* 0..6: к чему возвращает «Сбросить к пресету» */
    /* Поля, управляемые пресетом (сравниваются по значениям). */
    uint8_t internal_scale_pct; /* 25..200 */
    uint8_t quality; /* legacy, to remove: всегда 2 (high); поле читается/пишется
                      * для обратной совместимости settings_graphics.json */
    uint8_t post_enabled;       /* 0/1: общий выключатель постобработки */
    uint8_t post_passes;        /* UI_GFX_POST_PASS_* */
    uint8_t post_effects;       /* UI_GFX_POST_FX_* (legacy-биты синхронизируются
                                 * с fx_pct > 0; CRT/dither/profile — bool-биты) */
    uint8_t fx_profile_distortion; /* T-243: профиль камеры (дисторсия + border
                                    * falloff post_optics), bool, по умолчанию ВКЛ;
                                    * зеркалится битом UI_GFX_POST_FX_PROFILE */
    uint16_t fx_pct[UI_GFX_FX_PCT_COUNT]; /* T-241: силы эффектов 0..300 % */
    uint8_t vis_mode;           /* UI_GFX_VIS_* */
    float vis_contrast;         /* 0..2 */
    float vis_presharp;         /* 0..2 */
    uint8_t osd;                /* 0/1: OSD-проход FC */
    uint8_t hud;                /* 0/1: HUD в полёте */
    uint8_t crosshair_mode;     /* T-252: UI_GFX_CROSSHAIR_* (ВЫКЛ/цвет UI/инверсия) */
    uint8_t osd_readable;       /* 1=читаемый, 0=реалистичный (burn-in) */
    uint8_t hud_scale_pct;      /* 75/100/125 */
    uint8_t osd_alpha_pct;      /* 0..100 */
    uint8_t camera_profile;     /* 0..4 (P1..P5) */
    /* Независимые от пресета поля (не меняются при смене пресета и не
     * участвуют в сравнении Custom). T-176: hud (настройка вкладки
     * «Интерфейс») также независим от пресетов графики. */
    uint8_t resolution_idx; /* 0=1280x720, 1=1600x900, 2=1920x1080, 3=2560x1440, 4=1366x768 */
    uint8_t window_mode;    /* 0=window, 1=borderless, 2=fullscreen */
    uint8_t vsync;          /* 0/1 */
    /* T-159: FOV (горизонтальный) и угол подъёма камеры, градусы; независимы
     * от пресета графики (как окно/разрешение/VSync). */
    uint8_t camera_fov_deg;  /* 60..150, по умолчанию 110 */
    uint8_t camera_tilt_deg; /* 0..60, по умолчанию 30 */
    uint8_t reserved;
} ui_gfx_settings;

/* Заполняет дефолт первого запуска: Performance + независимые дефолты
 * (1280x720/window/vsync=1). */
void ui_gfx_defaults(ui_gfx_settings *out);
/* Валидация/клампы всех полей (масштаб 25..200, strength 0..2, перечисления). */
void ui_gfx_clamp(ui_gfx_settings *io);
/* Значения пресета (0..6) в preset-поля; независимые поля и base не трогает
 * (base_preset=preset). */
int ui_gfx_preset_values(uint8_t preset, ui_gfx_settings *out);
/* Выбор пресета 0..6: применяет все его значения, независимые поля сохраняются. */
int ui_gfx_select_preset(ui_gfx_settings *io, uint8_t preset);
/* Сброс preset-полей к base_preset (независимые поля сохраняются). */
int ui_gfx_reset_to_base(ui_gfx_settings *io);
/* Сравнение preset-полей с эталонами; возвращает 0..6 или UI_GFX_PRESET_CUSTOM. */
uint8_t ui_gfx_match_preset(const ui_gfx_settings *s);
/* Кламп + пересчёт имени пресета по значениям: совпало с эталоном -> имя
 * пресета (и base_preset), иначе custom (base_preset сохраняется). */
void ui_gfx_normalize(ui_gfx_settings *io);
/* Сравнение preset-полей двух снимков (1 = равны). */
int ui_gfx_preset_fields_equal(const ui_gfx_settings *a, const ui_gfx_settings *b);

/* T-240/T-241/T-242/T-243: постобработка — счётчик/общий tri-state (18
 * настроек-эффектов; проходы в счётчик мастера НЕ входят) и 18 индивидуальных
 * элементов (индексы 0..17):
 *   0 profile distortion (fx_profile_distortion, bool, оптика),
 *   1 lens vignette (fx_lens_vignette_pct, оптика),
 *   2 ca (fx_ca_pct, оптика), 3 motion blur (fx_motion_blur_pct, оптика),
 *   4 rolling shutter (fx_rolling_shut_pct, вне групп),
 *   5 agc, 6 analog vignette (fx_vignette_pct), 7 saturation, 8 noise,
 *   9 snow, 10 chroma, 11 ringing, 12 ghost, 13 sync, 14 dirt, 15 interlace
 *   (все — VTX),
 *   16 crt (bool), 17 dither (bool) — грейд.
 * Для числовых элементов значение — проценты 0..300 (0 = ВЫКЛ), для
 * bool-элементов (crt/dither) — 0/1.
 * T-242: биты проходов post_passes ПРОИЗВОДНЫЕ от состава групп эффектов
 * (бит прохода = в группе есть хотя бы один включённый эффект x > 0; при
 * выключенном мастере всё 0). Синхронизация централизована в
 * ui_gfx_clamp/ui_gfx_normalize и после каждого изменения поста. */
uint8_t ui_gfx_post_count(const ui_gfx_settings *s);
uint8_t ui_gfx_post_master_state(const ui_gfx_settings *s);
void ui_gfx_post_set_all(ui_gfx_settings *io, int on);
int ui_gfx_post_item_get(const ui_gfx_settings *s, uint8_t idx);
void ui_gfx_post_item_toggle(ui_gfx_settings *io, uint8_t idx);
int ui_gfx_post_item_numeric(uint8_t idx);
uint16_t ui_gfx_post_item_pct(const ui_gfx_settings *s, uint8_t idx);
void ui_gfx_post_item_pct_set(ui_gfx_settings *io, uint8_t idx, uint16_t pct);
const char *ui_gfx_post_item_key(uint8_t idx);
/* T-241/T-242: уникальная подсказка (RU/EN ключ) для каждой из 17 настроек. */
const char *ui_gfx_post_item_tip_key(uint8_t idx);
/* T-243: группы проходов. Проход 0 (оптика, N=4): profile distortion, lens
 * vignette, CA, motion blur; проход 1 (VTX, N=11): analog vignette (fx_vignette_pct), AGC,
 * saturation, noise, snow, chroma, ringing, ghost, sync, dirt, interlace;
 * проход 2 (грейд, N=2): CRT, dither. Rolling shutter вне групп (вершинные
 * шейдеры сцены). x = число включённых эффектов группы (при выключенном
 * мастере — 0); проход считается включённым при x > 0. */
uint8_t ui_gfx_post_get_pass_total(uint8_t pass_idx);
uint8_t ui_gfx_post_pass_count(const ui_gfx_settings *s, uint8_t pass_idx);
void ui_gfx_post_set_pass_all(ui_gfx_settings *io, uint8_t pass_idx, int on);
/* T-243: разбор строки экрана «Постобработка» (UI_POST_ROW_COUNT = 22):
 *   kind: 0 = master (row 0), 1 = проход (row 1/7/19), 2 = настройка эффекта,
 *   -1 = вне экрана. index: для прохода — pass_idx 0..2, для настройки — item
 *   idx 0..17. Порядок строк: 0 master; 1 pass optics; 2 profile distortion;
 *   3..6 lens vignette, CA, motion blur, rolling shutter; 7 pass VTX;
 *   8..18 AGC, analog vignette, saturation, noise, snow, chroma, ringing,
 *   ghost, sync, dirt, interlace; 19 pass grade; 20..21 CRT, dither. */
int ui_gfx_post_row_kind(uint16_t row);
uint8_t ui_gfx_post_row_index(uint16_t row);

const char *ui_gfx_preset_name(uint8_t preset); /* performance..true/custom */
int ui_gfx_preset_parse(const char *s, uint8_t *preset);
const char *ui_gfx_preset_title_key(uint8_t preset); /* ключ локализации */
const char *ui_gfx_preset_tip_key(uint8_t preset);
const char *ui_gfx_vis_mode_name(uint8_t mode);
int ui_gfx_vis_mode_parse(const char *s, uint8_t *mode);

int ui_gfx_resolution_get(uint8_t idx, int *w, int *h);
int ui_gfx_resolution_find(int w, int h, uint8_t *idx);
int ui_gfx_quality_scale_pct(uint8_t quality);
const char *ui_gfx_window_mode_name(uint8_t idx);
int ui_gfx_window_mode_parse(const char *s, uint8_t *idx);
const char *ui_gfx_quality_name(uint8_t quality);
int ui_gfx_quality_parse(const char *s, uint8_t *idx);

/* Доступ к состоянию в ui_ctx. */
void ui_gfx_get(const ui_ctx *ctx, ui_gfx_settings *out);
void ui_gfx_set(ui_ctx *ctx, const ui_gfx_settings *in);
/* T-114: подсказки/предупреждения по GPU и первому запуску (UI-local). */
void ui_gfx_set_gpu_info(ui_ctx *ctx, uint8_t gpu_tier, const char *renderer);
void ui_gfx_set_first_run(ui_ctx *ctx, int first_run);
uint8_t ui_gfx_gpu_tier(const ui_ctx *ctx);
const char *ui_gfx_gpu_renderer(const ui_ctx *ctx);
int ui_gfx_first_run(const ui_ctx *ctx);
/* Возвращает до max ключей локализации (RU/EN) для блока подсказок/предупреждений
 * экрана «Графика/Видео»; все ключи рисуются в note-области. */
int ui_gfx_note_keys(const ui_gfx_settings *s, uint8_t gpu_tier, int first_run, const char **keys,
                     int max);

/* Доступность (settings_ui.json): flicker reduce / flashes. */
void ui_a11y_get(const ui_ctx *ctx, uint8_t *flicker_reduce, uint8_t *flashes);
void ui_a11y_set(ui_ctx *ctx, uint8_t flicker_reduce, uint8_t flashes);

void ui_vtx_defaults(ui_vtx_settings *out);
void ui_vtx_get(const ui_ctx *ctx, ui_vtx_settings *out);
void ui_vtx_set(ui_ctx *ctx, const ui_vtx_settings *in);
uint8_t ui_vtx_power_effective(const ui_ctx *ctx, const ui_state *st);

void ui_drone_info_set(ui_ctx *ctx, const ui_drone_info *in);
void ui_drone_info_get(const ui_ctx *ctx, ui_drone_info *out);

/* T-219: per-drone профиль контура (ADR-047) — приватный канал app->UI.
 * UI только отображает и редактирует черновик через события 0x1400..,
 * запись в BF/EEPROM/JSON выполняет приложение (BF — источник истины). */
#define UI_CONTROL_FIELDS 35
typedef struct {
    char drone_id[64];
    char name[128];
    char source[24];
    int has_profile;
    int dirty;
    int armed;
    int external_change; /* BF изменён извне (Configurator/CLI), снимок обновлён */
    char warning[192];
    char error[160];
    int field[UI_CONTROL_FIELDS];
} ui_control_info;
void ui_control_info_set(ui_ctx *ctx, const ui_control_info *in);
void ui_control_info_get(const ui_ctx *ctx, ui_control_info *out);

/* T-219: события экрана «Профиль управления» (UI_EVT_VALUE_CHANGED a=...).
 * 0x1400+field — шаг поля черновика (b = signed delta); 0x1430 применить
 * (live-apply/readback/rollback + EEPROM + JSON-снимок); 0x1431 сбросить
 * черновик; 0x1432 сброс к дефолту класса; 0x1433 обновить из BF; 0x1434
 * отменить dirty (подтверждено); 0x1435 открыть экран/прочитать BF;
 * 0x1437/0x1439 подтверждение открыто/отменено. */
#define UI_CTRL_EVT_FIELD_BASE 0x1400u
#define UI_CTRL_EVT_APPLY 0x1430u
#define UI_CTRL_EVT_DISCARD 0x1431u
#define UI_CTRL_EVT_RESET 0x1432u
#define UI_CTRL_EVT_REFRESH 0x1433u
#define UI_CTRL_EVT_DISCARD_CONFIRMED 0x1434u
#define UI_CTRL_EVT_OPEN 0x1435u
#define UI_CTRL_EVT_CONFIRM_OPEN 0x1437u
#define UI_CTRL_EVT_CONFIRM_CANCEL 0x1439u
#define UI_CTRL_ROW_COUNT 22u /* 4 действия + 18 редактируемых allowlist-полей */
#define UI_CTRL_VISIBLE_ROWS 10u

/* T-255/T-262/T-266/ADR-048 §5, ADR-049 §4, ADR-050: настройки звука
 * (RESEARCH-16 §9.2). Приватная модель ui_layer и приложения (app_audio):
 * 10 строк подэкрана «Звук» (enabled, master, motors, props, wind, beeps,
 * beep_profile, quality, oversampling, mute_unfocused), отдельный
 * settings_audio.json (format_version 1), web — fuckpv.audio.v1. Не входит в
 * пресеты графики и не хранится в settings_graphics.json/settings_ui.json. */
#define UI_AUDIO_ROW_COUNT 10u
#define UI_AUDIO_VISIBLE_ROWS 10u
#define UI_AUDIO_FIELD_COUNT 10u
#define UI_AUDIO_FIELD_ENABLED 0u
#define UI_AUDIO_FIELD_MASTER 1u
#define UI_AUDIO_FIELD_MOTORS 2u
#define UI_AUDIO_FIELD_PROPS 3u
#define UI_AUDIO_FIELD_WIND 4u
#define UI_AUDIO_FIELD_BEEPS 5u
#define UI_AUDIO_FIELD_BEEP_PROFILE 6u
#define UI_AUDIO_FIELD_QUALITY 7u
#define UI_AUDIO_FIELD_OVERSAMPLING 8u
#define UI_AUDIO_FIELD_MUTE_UNFOCUSED 9u
#define UI_AUDIO_PCT_MIN 0u
#define UI_AUDIO_PCT_MAX 100u
#define UI_AUDIO_PCT_STEP 5u
#define UI_AUDIO_MASTER_DEFAULT 70u
#define UI_AUDIO_MOTORS_DEFAULT 70u
#define UI_AUDIO_PROPS_DEFAULT 100u
#define UI_AUDIO_WIND_DEFAULT 60u
#define UI_AUDIO_BEEPS_DEFAULT 80u
#define UI_AUDIO_BEEP_PROFILE_COUNT 3u
#define UI_AUDIO_BEEP_PROFILE_OFF 0u
#define UI_AUDIO_BEEP_PROFILE_BLUEJAY 1u
#define UI_AUDIO_BEEP_PROFILE_BLHELI_S 2u
#define UI_AUDIO_BEEP_PROFILE_DEFAULT UI_AUDIO_BEEP_PROFILE_BLUEJAY
#define UI_AUDIO_QUALITY_COUNT 4u
#define UI_AUDIO_QUALITY_AUTO 0u
#define UI_AUDIO_QUALITY_LOW 1u
#define UI_AUDIO_QUALITY_MEDIUM 2u
#define UI_AUDIO_QUALITY_HIGH 3u
#define UI_AUDIO_QUALITY_DEFAULT UI_AUDIO_QUALITY_AUTO
/* T-266/ADR-050: независимый per-layer oversampling (ENUM; маппится в
 * AS_OVERSAMPLING_* в app_audio/app_web_audio). */
#define UI_AUDIO_OVERSAMPLING_COUNT 4u
#define UI_AUDIO_OVERSAMPLING_AUTO 0u
#define UI_AUDIO_OVERSAMPLING_X2 1u
#define UI_AUDIO_OVERSAMPLING_X4 2u
#define UI_AUDIO_OVERSAMPLING_X8 3u
#define UI_AUDIO_OVERSAMPLING_DEFAULT UI_AUDIO_OVERSAMPLING_AUTO

typedef struct {
    uint8_t enabled;        /* 0/1, по умолчанию 1 */
    uint8_t master;         /* 0..100 %, шаг 5, дефолт 70 */
    uint8_t motors;         /* 0..100 %, шаг 5, дефолт 70 (моторный слой) */
    uint8_t props;          /* 0..100 %, шаг 5, дефолт 100 (пропеллерный слой) */
    uint8_t wind;           /* 0..100 %, шаг 5, дефолт 60 */
    uint8_t beeps;          /* 0..100 %, шаг 5, дефолт 80 */
    uint8_t beep_profile;   /* UI_AUDIO_BEEP_PROFILE_*: 0 off, 1 bluejay, 2 blheli_s */
    uint8_t quality;        /* UI_AUDIO_QUALITY_*: 0 auto, 1 low, 2 medium, 3 high */
    uint8_t mute_unfocused; /* 0/1, по умолчанию 1 */
    uint8_t oversampling;   /* T-266: UI_AUDIO_OVERSAMPLING_* (0 auto..3 x8) */
} ui_audio_settings;

void ui_audio_defaults(ui_audio_settings *out);
/* Валидация/клампы: bool -> 0/1, проценты 0..100 с округлением к шагу 5,
 * enum-поля вне диапазона -> дефолт. */
void ui_audio_clamp(ui_audio_settings *io);
/* Шаг одного поля (0..8) на dir (-1/+1): BOOL переключается, ENUM циклически,
 * SLIDER — ±5 % с клампом 0..100. Возвращает 1, если значение изменилось. */
int ui_audio_step_value(ui_audio_settings *io, uint8_t field, int dir);
const char *ui_audio_beep_profile_key(uint8_t profile);
const char *ui_audio_quality_key(uint8_t quality);
const char *ui_audio_oversampling_key(uint8_t ov);
/* Доступ к состоянию в ui_ctx (зеркало app_audio; см. app_audio.c). */
void ui_audio_get(const ui_ctx *ctx, ui_audio_settings *out);
void ui_audio_set(ui_ctx *ctx, const ui_audio_settings *in);

/* T-255: события экрана «Звук» (UI_EVT_VALUE_CHANGED):
 * 0x1600+field — поле изменено (b = signed dir); 0x1620 — экран открыт;
 * 0x1621 — экран закрыт (BACK; приложение сохраняет settings_audio.json). */
#define UI_AUDIO_EVT_FIELD_BASE 0x1600u
#define UI_AUDIO_EVT_OPEN 0x1620u
#define UI_AUDIO_EVT_CLOSE 0x1621u

/* T-165: пользовательская настройка «писать логи полёта» (settings_ui.json,
 * по умолчанию ВЫКЛ). Хранится в ui_ctx (UI-local, не входит в ui_state_hash). */
uint8_t ui_flight_log_get(const ui_ctx *ctx);
void ui_flight_log_set(ui_ctx *ctx, uint8_t enabled);

#ifdef __cplusplus
}
#endif

#endif /* UI_GFX_H */
