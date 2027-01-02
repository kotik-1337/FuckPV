# ADR-004 — Append-only расширение `audio_synth` v1.4: реальные события ESC Bluejay (T-006-esc_simulation_bluejay)

**Дата:** 2027-01-02. **Статус:** принято оркестратором ветки `esc_simulation_bluejay`.
**Задача:** T-006-esc_simulation_bluejay; дополняет `ADR-003-esc_simulation_bluejay-real-beeps-rpm.md`.
**Зона:** `include/mt_api/audio_synth.h`, `src/audio/`, `src/app/` (маршрутизация), `tests/`.
**Изменяет:** `AS_API_VERSION 0x0130 -> 0x0140` (v1.4); append-only типы `as_event.type`.

## Контекст

1. По T-006 писки моторов приходят из реальных источников: Betaflight beeper/DShot-команды и FSM Bluejay (`CP_ESC_EV_BEEP` 1..5, `SIGNAL_LOST`, `MOTOR_STALLED`, startup-мелодия, F1/F2/beacon).
2. Существующий `audio_synth` v1.3 имел типы событий 1..5 (`STARTUP/ARM/DISARM/BEACON/RESPAWN`) и один бипер `as_trigger_beeper`; он не выражает раздельные тоны `f1..f5` Bluejay/BLHeli_S и события потери сигнала/заглохания мотора без потери смысла.
3. Требование ADR-003: публичный API не менять без необходимости; при необходимости — только append-only с сохранением старых значений, размеров структур и обратной совместимости.

## Решение

- `AS_API_VERSION` = `0x0140` (v1.4). Новые типы `as_event.type` (append-only, в конец диапазона; структура `as_event` и `struct_size` не меняются):
  - `AS_EVENT_BEEP_1..5` = 6..10 — DShot-команды 1..5, тоны f1..f5 Bluejay/BLHeli_S;
  - `AS_EVENT_SIGNAL_LOST` = 11 — потеря DShot-сигнала (f1,f2,f3);
  - `AS_EVENT_MOTOR_STALLED` = 12 — заглохание мотора (f3,f2,f1);
  - `AS_EVENT_TYPE_LAST` = 12 — верхняя граница валидации (`as_push_event`/`as_voice`).
- `as_config`/`as_drone_desc`/`as_telemetry`/`as_stats` не изменяются; старые значения 1..5 сохраняются. Валидация `as_push_event` принимает 1..12, неизвестные/0 отклоняются как раньше.
- Синтезатор `src/audio/as_voice.c`/`as_events.c` воспроизводит новые типы по таблицам частот/длительностей Bluejay и BLHeli_S (`beep_firmware`), с учётом `AS_FLAG_DISABLE_BEEP`/`beep_strength`.
- Приложение маршрутизирует реальные события ESC в `as_push_event`; BF-бипер — в `as_trigger_beeper` (FC buzzer); синтетические дубли (авто-маяк, синтетические STARTUP/ARM/DISARM/BEACON) удалены.

## Последствия

- Закрывает требование PO «писк моторов РЕАЛЬНЫЙ и идёт к моторам от РЕАЛЬНЫХ источников (BF и BLUEJAY)» без разрыва существующего ABI: старые клиенты/тесты, использующие типы 1..5, продолжают работать.
- Требуется обновить тесты/handoff `audio` при изменении таблиц/проигрывания; WASM и desktop используют один и тот же `audio_synth`.

## Источники

`docs/current_research/19_motor_beeps_rpm-esc_simulation_bluejay/report.md`; `docs/current_research/16_procedural_audio/report.md`; `docs/adr/ADR-003-esc_simulation_bluejay-real-beeps-rpm.md`; `docs/handoff/audio.md`.
