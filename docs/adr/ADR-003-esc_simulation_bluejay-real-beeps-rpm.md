# ADR-003 — Реальные писки моторов от Betaflight и Bluejay и видимость RPM в Betaflight Configurator

**Дата:** 2027-01-02. **Статус:** принято оркестратором ветки `esc_simulation_bluejay`.
**Задача:** PO, 2027-01-02: «BF управляет моторами через ИМЕННО ЭТИ РЕГУЛЯТОРЫ по протоколу DSHOT; RPM виден через BF configurator»; «писк моторов РЕАЛЬНЫЙ и идёт к моторам от РЕАЛЬНЫХ источников (BF и BLUEJAY)»; основа — `docs/current_research/19_motor_beeps_rpm-esc_simulation_bluejay/report.md`.
**Зона:** `src/fc_sitl/` (патчи, host-HAL), `src/core/powertrain/` (события ESC), `src/audio/`, `src/app/` (аудио-маршрутизация, конфиги FC), `src/ui/` (тексты/диагностика), `tests/`.

## Контекст

1. Реальные писки моторов на квадрокоптере имеют два источника: пьезо-бипер FC (Betaflight `beeper.c`, 100 Гц, 10 мс шаг: arming/disarming, battery, failsafe и др.) и ESC Bluejay (стартовая мелодия по питанию, `CMD_BEEP1..5`, `f1_short`/`f2_short`, авто-маяк, `beep_signal_lost`, `beep_motor_stalled`). DShot beacon в моторы BF отправляет только для `BEEPER_RX_SET`/`BEEPER_RX_LOST` при разрешающих `dshotBeaconOffFlags` и тоне 1..5.
2. Сейчас `USE_BEEPER` в SITL не определён (`beeper()` — заглушка), `dshotCommandWrite` заменён заглушкой `host_last_dshot_cmd`, `pt_esc` игнорирует команды 1..5, звук событий синтетический (`beep_source=SYNTH`, таблицы `as_voice.c`) по событиям приложения/web, авто-маяк дублируется в web.
3. RPM: `MSP_MOTOR_TELEMETRY` (id 139) в Betaflight 4.5.1 и Configurator 10.x есть (Motors tab: RPM/Err/Temp, опрос каждые 50 мс при `use_dshot_telemetry`), но в игровом приложении и web не включены `enable_dshot_telemetry`/`enable_rpm_filter`; `USE_DSHOT_TELEMETRY_STATS` отсутствует → `Err: 100.00%`; `telemetryTypes` затирается температурным кадром; MSP-тестов на 139/134 нет.

## Решение

### 1. RPM в Betaflight Configurator

- В конфигурации FC по умолчанию для приложения и web (`mt_sim_fc_default_config`, `mt_app.c`, `mt_web_runtime.c`, `fc_msp_bridge.c`) включить `enable_dshot_telemetry = 1` и `enable_rpm_filter = 1`; DShot-телеметрия остаётся двунаправленной (bidirectional DShot) и проходит через реальную цепочку `pt_world` → `esc_erpm` → `bf_host_set_esc_telemetry` → `host_dshot_emit_telemetry` → `dshotTelemetryState` → `getDshotErpm/Rpm` → `MSP_MOTOR_TELEMETRY`.
- Исправить накопление `telemetryTypes` (OR, не затирать) и `invalidPct` (включить `USE_DSHOT_TELEMETRY_STATS`/обновлять качество в host-эмиттере так, чтобы при валидной телеметрии `invalidPct=0`).
- `motorPwmProtocol` остаётся `PWM_TYPE_STANDARD` (host motor vtable); в `MSP_MOTOR_CONFIG` отражать `use_dshot_telemetry`. Добавить unit-тест на `MSP_MOTOR_TELEMETRY` (139): `count=4`, `rpm[i] = round(erpm/pole_pairs)` в порядке BF-моторов, `invalidPct=0`, температуры; при выключенной телеметрии — 0; плюс проверки `MSP_MOTOR_CONFIG`, `MSP_ESC_SENSOR_DATA`; обновить/дополнить фикстуру Configurator без поломки существующей.
- Ручная приёмка на desktop: подключение реального Betaflight Configurator к TCP-мосту 5761, Motors tab показывает RPM > 0 при раскрутке и Err 0.00%; при disarm RPM 0.

### 2. Реальные писки моторов (BF + Bluejay)

- **Betaflight SITL:** включить `USE_BEEPER` в `target/SITL/target.h`, слинковать `sound_beeper.c`, `pg/beeper.c`, `pg/beeper_dev.c`; host-реализация `systemBeep`/`systemBeepToggle` без GPIO/PWM, с очередью событий `{virtual_time_us, on, freq}`; хук смены режима бипера (для диагностики/причины). Заменить заглушку `dshotCommandWrite` в `fc_host.c` на минимальную host-очередь BF-команд (beacon 1..5, повторы/интервалы/условия INLINE) и экспортировать командные кадры по моторам через приватный `bf_host.h`. Очереди не входят в `fc_state_hash`/`sim_state_hash`.
- **Powertrain:** `esc_execute_cmd` обрабатывает `CMD_BEEP1..5` как событие без изменения состояния ESC и без требования 6 повторов (как Bluejay), с учётом `beep_strength`/`beacon_strength`; добавить события Bluejay: startup-мелодия по питанию/сбросу, `f1_short` (первый валидный кадр), `f2_short` (armed после 300 мс нуля), beacon (таймер 10 мин/3 с), `signal_lost` (f1,f2,f3), `motor_stalled` (f3,f2,f1). События — приватная очередь фиксированного размера `{tick, esc_index, kind, tone/freq/dur/strength}`, экспорт через приватный мост (по образцу `pt_world_get_diag_raw`) без изменения публичного ABI.
- **Приложение и звук:** desktop (`app_audio_output.c`) и web (`mt_web_runtime.c`) забирают реальные события BF/ESC из приватного канала: BF-бипер → `as_trigger_beeper(freq, on_ms)` по фронтам; события Bluejay → существующие события/тона `audio_synth` (startup/ARM/DISARM/BEACON и beep 1..5) с частотами/длительностями из `RESEARCH-16`/таблиц Bluejay/BLHeli_S; для MVP публичный API `audio_synth` не меняется (per-motor тона — при возможности маски моторов/существующие события; расширение — только append-only ADR при необходимости). Убрать дубли: при реальных событиях отключить синтетический авто-маяк `as_voice` и web-таймер; startup — только по событию питания/reset ESC; 10 строк UI звука не менять (`beep_profile`/`beeps %` продолжают управлять таблицами/громкостью).
- **Тесты:** SITL — события BF beeper и DShot-команд доходят до `pt_esc`/приложения; `pt_esc` — startup, `CMD_BEEP_1..5` (в IDLE/armed, игнор на работающем), beacon, signal_lost, stall; детерминизм двойного прогона и отсутствие аллокаций в тике; аудио-тесты (desktop/web) на реальные триггеры и отсутствие двойного маяка; линия диагностики `AUDIO_EVENT`/`AUDIO_BEEPER` в `test_mt_app.py`.

## Последствия

- RPM и ошибка телеметрии видны в реальном Betaflight Configurator; писки моторов перестают быть декоративными и следуют реальным событиям Betaflight beeper/DShot и FSM Bluejay.
- Включение `USE_BEEPER` меняет линковку BF-исходников и фикстуру MSP (`MSP_BEEPER_CONFIG` 184) — требуется полный прогон default/slow тестов и проверка WASM.
- Длительности/тона Bluejay — расчётные (без стендового замера), помечаются как «не проверено» в handoff.

## Источники

`docs/current_research/19_motor_beeps_rpm-esc_simulation_bluejay/report.md`; `docs/current_research/16_procedural_audio/report.md`; `third_party/betaflight` 4.5.1 (`io/beeper.c`, `drivers/dshot_command.c`, `msp/msp.c`).
