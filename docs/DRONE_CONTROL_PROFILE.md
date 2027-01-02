# Профиль управления дроном `drone_control` v1 (T-218, ADR-047)

**Формат:** JSON, `format_version: 1`, `$schema: urn:fuckpv:schema:drone_control:v1`.
**JSON Schema:** `docs/schemas/drone_control.v1.schema.json`.
**Валидатор/диапазоны:** `src/app/app_drone_control.c` (BF 4.5.1/ADR-040; значения PG).

## Границы

Профиль содержит только per-drone allowlist контура управления:

- `rates` — `rates_type` (только `ACTUAL`), `rc_rate`, `rate`, `expo`, `rate_limit`;
- `pid` — `p`, `i`, `d`, `f`, `d_min` (роль/питч/йоу);
- `pid_advanced` — `d_min_gain/advance`, `iterm_relax*`, `tpa_*` (включая `tpa_low_*`),
  `anti_gravity*`, `feedforward*`, `throttle_boost*`, `pid_sum_limit*`, `iterm_limit`,
  `iterm_windup_pct`, `yaw_lpf_hz`, `vbat_sag_compensation`;
- `filters` — `dyn_lpf`, gyro/dterm LPF1 dyn/static, LPF2, expo, `use_d_min`;
- `motor` — `minthrottle_us`, `maxthrottle_us`, `mincommand_us`.

**Не входят** (общие PG общего EEPROM `betaflight_eeprom.bin`): привязки/AUX/BOX-режимы,
RC-маппинг/протокол/failsafe, RC-настройки (`rc_smoothing*`, `midrc/rc_center`, `mincheck`,
`rc_deadband/trim`, `craft_name`), OSD, телеметрия, Blackbox, serial, features.

## Правила

- `drone_id` — строка `[A-Za-z0-9_.-]+`, стабильный id дрона/пресета (например,
  `drone_5_freestyle`).
- Неизвестные ключи игнорируются с предупреждением (`warn`).
- Неизвестная мажорная `format_version`, битый JSON, выход за диапазоны BF, `d_min > D`
  (BF сбрасывает такой `d_min` в 0) — отказ без применения и без изменения BF.
- Отсутствующие поля заполняются дефолтом класса (`fc_parity_default_for_class`).
- `d_min`/рейты/фильтры/моторные концы синхронизированы с `fc_parity.c` /
  `fc_parity_bf_defaults.h`; поставляемые профили — `presets/control/<id>.json`.

## Применение

`app_drone_control_apply_to_fc()` (desktop) / `bf_host_control_apply()` (host-HAL, патч 0044):

1. Валидация профиля.
2. Запрет при ARM/в полёте (`-2`, понятная ошибка; PG не меняются).
3. Запись allowlist в реальные PG + переинициализация (`validateAndFixGyroConfig`,
   `gyroInitFilters`, `pidInitFilters`, `pidInitConfig`, `initRcProcessing`,
   `initEscEndpoints`, `mixerInitProfile`) без reboot.
4. Readback-проверка по allowlist; при расхождении — откат на снимок предыдущих PG
   (`-3`) и без записи EEPROM.
5. Сохранение в общий EEPROM штатным путём (`bf_host_nvm_save_now`, без reboot) при
   необходимости; при ошибке записи — откат (`-5`).
6. Общие PG не изменяются. В web нет файлового NVM: профиль применяется в in-memory BF
   из `localStorage` (`fuckpv.drone_control.v1` — карта профилей + `active_drone_id`).

## Хранение и миграция (desktop)

- Поставляемые: `presets/control/<id>.json` (6 существующих пресетов, включая
  `drone_tinywhoop_75` — класс `FC_DRONE_CLASS_TINYWHOOP`, T-007-frames-fix).
- Пользовательские/снимки: `<каталог данных>/control/<id>.json` (рядом с `settings_ui.json`
  / `mt_app.exe`); пользовательские не перезаписываются обновлением приложения.
- Запись атомарная: `.tmp` → rename; предыдущая версия — `<path>.bak`.
- `active_drone_id` — аддитивно в `settings_ui.json` (без смены `format_version: 1`).
- Миграция при первом запуске (если не `--no-save`/headless без `--settings`):
  резервная копия `betaflight_eeprom.bin` → `.bak`, снимок текущих PG активного дрона
  в пользовательский профиль (если файла нет), маркер `<data>/control/.migrated_v1`;
  повторный запуск идемпотентен.
- Сброс профиля — к дефолту класса (`app_drone_control_default_for_drone_id`); сброс
  всего — штатный `defaults`/`fc_reset`. Экспорт/импорт — JSON-файл профиля; бэкап —
  копия `betaflight_eeprom.bin.bak` и `diff all` Configurator.

## Сохранение из UI (решение PO, сервисный API T-218)

Гибрид: UI/графика автосохраняются; параметры контура — только по явному
«Применить/Сохранить». Сервисное состояние dirty (`app_drone_control_state`:
`mark_dirty`, `discard_dirty`, `commit_fc`, `dirty`) и `active_drone_id` заложены в T-218;
диалоги подтверждения при смене дрона/выходе — T-219.

Конфликт BF vs JSON: **BF wins**. После внешних изменений Configurator актуальные PG
читаются из BF (`app_drone_control_read_from_fc`), JSON-снимок активного дрона
обновляется из BF при сохранении/переключении; устаревший JSON не перетирает BF
(применение сверяет readback и не является слепой записью из JSON).
