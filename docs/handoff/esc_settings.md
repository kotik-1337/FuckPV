# Handoff: настройки ESC Bluejay (`app_esc_settings`, `settings_esc.json` / `fuckpv.esc.v1`)

**Задача:** T-001-esc_simulation_bluejay (ветка `esc_simulation_bluejay`).
**Дата:** 2027-01-02. **Зона:** `src/app/app_esc_settings.*`, `src/app/app_settings.*`,
`src/app/app_web_storage.*`, `src/app/mt_app.c`, `src/app/mt_web_runtime.c`, `tests/`, `docs/handoff/`.
**Основа:** ADR-001, ADR-002, RESEARCH-001 §4.2–4.3/§6.1/§10, RESEARCH-002 §4.6/§10,
`docs/handoff/core_powertrain.md` (T-002), `docs/handoff/esc_bridge.md` (T-004), RESEARCH-014/ADR-047.

## Формат `settings_esc.json` (format_version 1)

Файл рядом с `settings_ui.json` / `settings_audio.json` (или явный `--esc-settings <file>`);
web — localStorage-ключ `fuckpv.esc.v1` с тем же JSON.

```json
{
  "$schema": "urn:fuckpv:schema:settings_esc:v1",
  "format_version": 1,
  "firmware": "bluejay",
  "fw_revision": "0.21",
  "layout_revision": 208,
  "defaults": {
    "pwm_khz_variant": 48,
    "startup_power_min": 21,
    "startup_power_max": 5,
    "commutation_timing": 4,
    "demag_compensation": 2,
    "direction": 1,
    "rpm_power_slope": 9,
    "braking_strength": 255,
    "brake_on_stop": 0,
    "temperature_protection": 0,
    "beep_strength": 40,
    "beacon_strength": 80,
    "beacon_delay": 4,
    "power_rating": 2,
    "safety_arm_edt": 0,
    "led_control": 0,
    "startup_beep": 1,
    "startup_melody": [2, 58, 4, "... 27 байт мелодии v0.21 ..."],
    "startup_melody_wait_ms": 0,
    "mcu_class": 0
  },
  "by_drone": {
    "drone_5_freestyle": { "startup_power_min": 40 }
  },
  "by_motor": [
    {},
    { "direction": 2 },
    {},
    {}
  ]
}
```

- `defaults` обязателен; отсутствующие в нём поля получают дефолты Bluejay v0.21
  (`cp_world_esc_cfg_default` / `esc_bluejay_settings_defaults`). Отсутствующие в override поля
  берутся из нижнего уровня: **defaults → by_drone[drone_id] → by_motor[esc_index]**.
- `by_drone` — объект `{ "<drone_id>": { ...частичный override... } }` (до 16 записей; id ≤ 63 Б).
- `by_motor` — массив до 4 объектов (`0..3` = ESC/моторы FR/RL/FL/RR); пустой `{}` — нет override.
- `pwm_khz_variant` — каноническое имя; при чтении принимается и алиас `pwm_khz`.
- `startup_melody` — **JSON-массив байтов 0..255** (0..128 элементов); отсутствие ключа в override
  наследует нижний уровень, в defaults — мелодию v0.21 (27 Б + 0xFF); `[]` — мелодия отключена.
  В `esc_bluejay_settings` мелодия всегда 128 Б с хвостом 0xFF; в `cp_esc_cfg` хранится
  `startup_melody_len` (значимая длина).
- `mcu_class` — 0 = BB2/BB51 (target 160), 1 = BB1 (target 228); в `esc_bluejay_settings` поля нет,
  при `apply_to_engine` mc_class 1 переключает сигнатуру виртуального ESC на `EFM8BB1` (`0xE8B1`).
- Валидация: числовые значения клампятся к диапазонам Bluejay v0.21 (pwm 24/48/96, startup_max
  ≤80, timing 1..5, demag 1..3, direction 1..4, rpm_slope 0..13, temp 0..7, beacon_delay 1..5,
  power_rating 1/2, led 0..63, bool 0/1, melody_wait 0..65535, мелодия ≤128 Б), неверные типы,
  версия/раскладка/прошивка и битый JSON — ошибка без изменения `out` и без перезаписи файла;
  неизвестные ключи игнорируются с предупреждением (`warn`: `unknown_keys=`, `clamped_fields=`).
- Атомарная запись: `.tmp` → backup `.bak` → rename с откатом при ошибке; при битом/нечитаемом
  файле — дефолты в памяти, файл не перезаписывается до явного изменения (`dirty=1`).

## Модуль `src/app/app_esc_settings.h/.c`

Состояние: `app_esc_settings_state` (`settings` с `defaults`/`by_drone`/`by_motor`, `path`,
`disabled`, `loaded`, `corrupt`, `dirty`, `active`, `saves`, `rev`, `warn`).
`active=1` — настройки применять к симуляции (файл успешно загружен или были явные
изменения/сохранение); при отсутствии файла/`--no-save`/битом файле — `active=0` (поведение по
умолчанию из пресета/T-002 не меняется, golden/детерминизм не затронуты).

Чистые функции:
- `app_esc_settings_defaults(&s)` — дефолты v0.21;
- `app_esc_settings_build_json(s, buf, cap, &len)` / `app_esc_settings_parse_json(json, out,
  warn, warn_cap, err, err_cap)` — JSON v1;
- `app_esc_settings_load_file(&out, path, warn, cap)` (1 — прочитан, 0 — нет файла, -1 — битый/
  ошибка чтения; дефолты в памяти, файл сохранён) / `app_esc_settings_save_file(s, path, err, cap)`;
- `app_esc_settings_clamp(&s)`, `app_esc_override_clamp(&ov)`, `app_esc_cfg_clamp(&cfg)`;
- `app_esc_settings_effective(s, drone_id, esc_index, &cp_esc_cfg)` — слияние
  defaults→by_drone→by_motor + клампы; `app_esc_settings_merge_override(s, drone_id, esc_index,
  &extra_override, &cfg)` — плюс произвольный частичный override;
- конвертеры: `app_esc_settings_cfg_to_engine(&cp_esc_cfg, &esc_bluejay_settings)` и
  `app_esc_settings_engine_to_cfg(&esc_bluejay_settings, &cp_esc_cfg)` (явный маппинг
  `pwm_khz`↔`pwm_khz_variant`, мелодия/длина, `mcu_class` только в `cp_esc_cfg`);
- `app_esc_settings_apply_to_world(s, &world, drone_id)` — `cp_world_set_esc_cfg` для ESC 0..3
  (вызывать только между тиками: create/reset/scene commit/respawn);
- `app_esc_settings_apply_to_engine(s, &esc_4way_engine, drone_id)` — `esc_engine_set_settings`
  для ESC 0..3 (+ сигнатура BB1 при `mcu_class=1`);
- `app_esc_settings_handle_save_event(state, esc_index, direction)` /
  `app_esc_settings_on_event(state, &cp_esc_event)` — обработка `CP_ESC_EV_SAVE_SETTINGS`
  (`CMD_SAVE_SETTINGS=12`): фиксирует `direction` в `by_motor[esc_index]` (dirty/active);
  аудио-канал T-006 не реализуется — T-006/UI сами вычерпывают `cp_world_poll_esc_event`.

Состояние/зеркало (аналог `app_audio`):
- `app_esc_settings_init(st, path, disabled)`; `app_esc_settings_load(st, err, cap)` (1/0/-1);
  `app_esc_settings_save(st, err, cap)` (0 ok; disabled/ corrupt без dirty — no-op);
- `app_esc_settings_get(st)`, `app_esc_settings_is_dirty/is_active`,
  `app_esc_settings_source_name(st)` (`default|loaded|corrupt|disabled`),
  `app_esc_settings_info_get(st, &app_esc_settings_info)` (loaded/corrupt/dirty/disabled/active/
  saves/rev/by_drone_count/by_motor_count/path/warn/source);
- `app_esc_settings_set(st, &s)`, `app_esc_settings_reset_to_defaults(st)` (dirty/active).

## API для T-005 (встроенный редактор ESC)

```c
#include "app_esc_settings.h"

/* Чтение эффективного значения поля (0..3 ESC, drone_id из пресета/активного дрона). */
uint32_t v = 0;
app_esc_settings_get_field(&ctx->settings.esc.settings, "drone_5_freestyle", 1,
                           APP_ESC_FIELD_STARTUP_POWER_MIN, &v);
/* Мелодия: */
uint8_t mel[APP_ESC_MELODY_SIZE], mlen = 0;
app_esc_settings_get_melody(&ctx->settings.esc.settings, "drone_5_freestyle", 0,
                            mel, sizeof(mel), &mlen);

/* Запись override: scope DEFAULTS (глобально) / DRONE (by_drone[drone_id]) /
 * MOTOR (by_motor[esc_index]). Значение клампится; 1 — изменено (dirty/active/rev). */
app_esc_settings_set_field(&ctx->settings.esc, APP_ESC_SCOPE_MOTOR, NULL, 1,
                           APP_ESC_FIELD_DIRECTION, 2u);
app_esc_settings_set_melody(&ctx->settings.esc, APP_ESC_SCOPE_DRONE,
                            "drone_5_freestyle", -1, bytes, len);
app_esc_settings_clear_motor_override(&ctx->settings.esc, 1);
app_esc_settings_clear_drone_override(&ctx->settings.esc, "drone_5_freestyle");
app_esc_settings_reset_to_defaults(&ctx->settings.esc);

/* Сохранение в settings_esc.json (атомарно; создаёт файл при первом сохранении):
 * app_settings_save(...) также сохраняет settings_esc.json; напрямую: */
app_esc_settings_save(&ctx->settings.esc, err, sizeof(err));

/* Применение к миру после изменения (только между тиками/в disarmed): */
app_esc_settings_apply_to_world(&ctx->settings.esc.settings, ctx->sim.world, drone_id);
/* Применение к движку 4-way (T-004/T-005 мост/EEPROM): */
app_esc_settings_apply_to_engine(&ctx->settings.esc.settings, &engine, drone_id);
```

Поля (`app_esc_field`): `PWM_KHZ`, `STARTUP_POWER_MIN`, `STARTUP_POWER_MAX`,
`COMMUTATION_TIMING`, `DEMAG_COMPENSATION`, `DIRECTION`, `RPM_POWER_SLOPE`, `BRAKING_STRENGTH`,
`BRAKE_ON_STOP`, `TEMPERATURE_PROTECTION`, `BEEP_STRENGTH`, `BEACON_STRENGTH`, `BEACON_DELAY`,
`POWER_RATING`, `SAFETY_ARM_EDT`, `LED_CONTROL`, `STARTUP_BEEP`, `STARTUP_MELODY`,
`STARTUP_MELODY_WAIT_MS`, `MCU_CLASS`.

## Интеграция

- `app_settings`: путь `settings_esc.json` вычисляется рядом с `settings_ui.json` (как
  `settings_audio.json`); `app_settings_set_esc_path` — явный `--esc-settings`; `app_settings_load`
  подхватывает файл (не ломает `source`/формат `settings_ui.json`), `app_settings_save` сохраняет
  `settings_esc.json` (первое сохранение из UI/API создаёт файл с дефолтами/значениями).
- `mt_app`: `--esc-settings <file>`; при старте печатает
  `mt_app: ESC_SETTINGS loaded=... corrupt=... disabled=... active=... saves=... by_drone=...
  by_motor=... source=... path=... warn=...` и `ESC_SETTINGS_WARN` при предупреждениях;
  применяет настройки к 4 ESC мира в `app_world_prepare` (создание/смена пресета/загрузка),
  `app_reset_flight` (рестарт) и на `CP_STATE_FLAG_RESPAWNED` после `cp_step` (между тиками) с
  логом `mt_app: ESC_SETTINGS_APPLY target=world drone=... ok=1 esc0_... source=...`.
  При `active=0` (нет файла/`--no-save`/corrupt) вызовы — no-op. В сводке `mt_app: OK` добавлены
  поля `esc_settings_loaded=`, `esc_settings_corrupt=`, `esc_settings_active=`,
  `esc_settings_saves=`, `esc_settings_applies=` (старые поля не изменены). На shutdown
  несохранённые правки (`dirty`) сохраняются, если не disabled. UI-экраны (T-005) и аудио-канал
  T-006 не трогались; `CMD_SAVE_SETTINGS` — через `app_esc_settings_handle_save_event/on_event`.
- `web`: `app_web_storage` хранит `app_esc_settings esc` в ключе `fuckpv.esc.v1` тем же
  build/parse JSON; битый ключ не перезаписывается, отсутствие -> дефолты; `mt_web_runtime`
  применяет эффективные настройки к миру в `rt_build_scene`/`rt_reset_flight_state`/на respawn
  (при наличии валидного ключа; при отсутствии/ошибке — дефолты в памяти, поведение по умолчанию
  сохранено). `web/mt_web_storage.js` — универсальный localStorage-адаптер (без списка ключей),
  ключ `fuckpv.esc.v1` добавлен в описание `web/mt_web_shell.html` и JS-тест round-trip.

## Тесты и проверки

- `tests/unit/test_app_esc_settings.c` (ctest `app_esc_settings_test`): дефолты v0.21, клампы,
  JSON round-trip defaults/by_drone/by_motor, алиас `pwm_khz`, неизвестные ключи/предупреждения,
  ошибки версии/типа/формата без изменения out, приоритет defaults<by_drone<by_motor и
  независимость 4 ESC через `cp_world_get_esc_cfg`, применение к `cp_world` и
  `esc_4way_engine` (EEPROM/сигнатура BB1), конвертеры, атомарная запись/битый файл/`--no-save`,
  `CMD_SAVE_SETTINGS`-обработчик, детерминизм `cp_state_hash`.
- `tests/unit/test_web_runtime.c`: ключ `fuckpv.esc.v1` (round-trip, corrupt, отсутствие,
  независимость от ui/gfx/cal/audio), обновлены счётчики ключей (5).
- `tests/tooling/test_mt_app.py`: `run_t001_esc_settings_e2e` — baseline без файла, загрузка
  sibling-файла (`--settings`), `by_drone/by_motor`, `ESC_SETTINGS_APPLY`, отличимость/детерминизм
  `cp_hash`, `--esc-settings`, битый файл (baseline+файл цел), первое сохранение
  (`settings_esc.json` создаётся) и перезагрузка, `--no-save`.
- `tests/tooling/web_runtime_test.js`: round-trip `fuckpv.esc.v1` через `MTWebStorage`.
- Ограничения: `startup_melody` только JSON-массив чисел; `mcu_class` в модели `pt_esc`
  включается через `cp_esc_cfg`, в `esc_bluejay_settings` не хранится; прошивка/запись flash не
  входит (T-004); живое применение в полёте запрещено (только детерминированные точки).
