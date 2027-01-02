# ADR-001 — Эмуляция ESC Bluejay v0.21 (на каждый мотор свой регулятор) и хранение настроек

**Дата:** 2027-01-02. **Статус:** принято оркестратором ветки `esc_simulation_bluejay`.
**Задача:** пул ESC Bluejay (PO, 2027-01-02): Bluejay работает (на каждый мотор свой регулятор), настройки регуляторов сохраняются; основа — `docs/current_research/17_bluejay_firmware-esc_simulation_bluejay/report.md`.
**Зона:** `src/core/powertrain/`, `src/core/physics/cp_world.c`, `src/app/` (настройки/применение), `src/ui/`, `presets/`, `tests/` (при необходимости — только документация оркестратора).

## Контекст

1. Целевой эталон — Bluejay v0.21.0 (тег `v0.21.0`, форк BLHeli_S rev 16.7), EEPROM layout revision 208: 19 используемых полей EEPROM + мелодия 128 Б. `PWM Frequency` — вариант сборки (24/48/96 кГц), `Dithering` в 0.21 удалён, `Bidirectional DShot` автоопределяется, EDT — runtime-флаг по DShot-командам 13/14 (кадры 0x02/0x08/0x0A/0x0C/0x0E), ограничения тока в прошивке нет.
2. В текущей модели (`pt_esc.c`, `pt_world.c`) уже есть 4 независимых `pt_esc` (`esc[4]`), но: блоки `esc` во всех 6 пресетах идентичны, `pole_pairs` в `pt_esc` жёстко = 7 (у 3" и tinywhoop = 6), отсутствуют beep/beacon/melody/power_rating/safety_arm, а RPM Power Protection, демодуляция, старт/arming/таймаут, температура, brake/3D и EDT расходятся с прошивкой.
3. Запуск реального 8051-кода Bluejay несовместим с бюджетом C4 (2 ядра 2,4 ГГц) и детерминизмом; behavioural-модель по спецификации — принятый подход (`research/03_powertrain_battery/bluejay_emulation.md`). Исходники Bluejay GPL-3.0 используются только как референс, без копирования кода.
4. Требование PO: настройки регуляторов сохраняются; для начала — **общие настройки для всех дронов**.

## Решение

### 1. Модель Bluejay на каждый мотор

- 4 ESC в `pt_world` остаются независимыми экземплярами (`pt_esc esc[4]`) со своим состоянием, настройками, телеметрией и событиями; общих изменяемых полей между моторами нет.
- `pt_esc`/`pt_world`/`pt_internal.h` приводятся к семантике Bluejay v0.21: DShot-команды 1..5 (beep, 1 кадр), 7..14/20/21 (6 повторов подряд), `CMD_SAVE_SETTINGS=12`; команды 32/33 убираются (в 0.21 отсутствуют); RPM Power Protection по формуле `Power.asm` + high-RPM лимитер; демодуляция (firmware-метрика 0..255, пороги 130/160/255, срез); старт/arming/таймаут (~0.32 с idle / ~0.16 с run); температура 0..7 (ступени 200/150/100/50); brake/3D (`Braking_Strength` 0..255, `Brake_On_Stop`, 3D-порог); EDT runtime-флаг и 8-шаговый планировщик кадров; per-motor `pole_pairs`.
- Расширение структуры — **приватное** (в `pt_internal.h`/`pt_esc`/`pt_world`), публичный контракт `include/mt_api/*.h` не изменяется; связь «приложение ↔ powertrain» — через приватный мост по образцу `cp_world_set_powertrain_limits` (`extern`-функции в `pt_world.c`, обёртки в `cp_world.c` и приватный заголовок/объявления в `src/app`). Изменение публичного `pt_esc_desc` не требуется.
- Изменения, влияющие на канонический `pt_hash`, вносятся осознанно; golden и replay-манифесты обновляются по действующему порядку (double-gen + replay, см. `docs/perf/mt_sim.md`) с фиксацией в handoff/журнале.

### 2. Настройки ESC (`settings_esc.json` v1)

- Канон — JSON-файл `settings_esc.json` рядом с `settings_ui.json`/`settings_audio.json` (`src/app/app_settings.*`): `format_version: 1`, `firmware: "bluejay"`, `fw_revision: "0.21"`, `layout_revision: 208`, `defaults` (общие для всех дронов — обязательны), `by_drone` и `by_motor` (до 4 записей) — необязательные переопределения; web — ключ `fuckpv.esc.v1` в localStorage (по образцу `fuckpv.audio.v1`).
- Поля и диапазоны — по Bluejay v0.21/ECC Configurator layout 208: `pwm_khz_variant` (24/48/96), `startup_power_min` 0..255 (дефолт 21), `startup_power_max` 0..80 (дефолт 5, клампится как в прошивке), `commutation_timing` 1..5 (4), `demag_compensation` 1..3 (2), `direction` 1..4 (1), `rpm_power_slope` 0..13 (9), `braking_strength` 0..255 (255), `brake_on_stop` 0/1 (0), `temperature_protection` 0..7 (0), `beep_strength` 0..255 (40), `beacon_strength` 0..255 (80), `beacon_delay` 1..5 (4), `power_rating` 1/2 (2), `safety_arm_edt` 0/1 (0), `led_control` 0..63, `startup_beep` 0/1 (1), `startup_melody` (0..128 байт, допускается 25 Б + 0xFF), `startup_melody_wait_ms`.
- Валидация с клампами/ошибками без потери последнего валидного файла, атомарная запись (tmp+rename), `corrupt/warn` по образцу `app_audio`/`app_settings`. Неизвестные ключи игнорируются с предупреждением; неверные типы/версия — ошибка без перезаписи.
- Применение к 4 ESC — **в детерминированной точке** (создание/сброс мира, смена пресета/респавн, меню/земля в disarmed), не в горячем тике; при необходимости live-apply — по образцу ADR-047 с переинициализацией. `pt_esc_desc` заполняется из объединённых defaults/per-drone/per-motor на границе приложения; приватные поля Bluejay — через приватный мост.
- `CMD_SAVE_SETTINGS=12` формирует событие приложения для сохранения текущих runtime-настроек (direction/bidir) в JSON (без изменения EEPROM-файлов вне JSON).

### 3. UI и приёмка

- Вкладка «Дрон/VTX»: строка 9 «ESC (Bluejay)» рядом с Betaflight Configurator (строка 8), подэкран редактора настроек ESC (выбор ESC 1–4/Все, поля в человеческих единицах, сброс к дефолтам Bluejay v0.21, сохранение); тексты RU/EN; в web — локальный редактор без TCP.
- DoD: 4 ESC независимы (тест независимости), полный список полей покрыт JSON/моделью, дефолты совпадают с исходником v0.21, DShot-команды и алгоритмы проверены unit-тестами, `settings_esc.json`/`fuckpv.esc.v1` round-trip, golden/детерминизм зелёные, `check_mojibake`, `git diff --check`.

## Последствия

- Публичный API `mt_api` остаётся без изменений; поведение ESC меняется в сторону достоверности Bluejay v0.21 (ощущения газа, защита по RPM, демодуляция, телеметрия).
- Golden-хеши/калибровки пресетов требуют осознанного обновления и повторной проверки лётных метрик.
- Открытые вопросы к PO (не блокируют реализацию): закомментированные вызовы `Timing.asm` и соответствие hex v0.21 на реальном ESC — стендовая сверка пост-MVP; расхождение `STARTUP_POWER_MIN` 51 vs 21 — принято 21 по исходнику/вики.

## Источники

`docs/current_research/17_bluejay_firmware-esc_simulation_bluejay/report.md`; `research/03_powertrain_battery/bluejay_emulation.md`; `docs/adr/ADR-046-ui-betaflight-settings-projection.md`; `docs/adr/ADR-047-drone-settings-storage.md`.
