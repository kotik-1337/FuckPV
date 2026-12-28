# T-212 — replay/logging multi-segment BF-сессий (replay/validator/meta fix)

**Дата:** 2026-12-28
**База:** `main` `9834cd1`
**Ветка:** `task/T-212-replay-multisegment-fix`
**Задача:** исправить multi-segment логирование/ replay/валидацию/сравнение без ослабления
проверок; получить `manifest all_ok=true` на 12 новых BF-логах PO; зафиксировать сравнение
до/после (в т.ч. `20261228-104242`/`20261228-104346`).

## 1. Подтверждение проблемы (до фикса)

Исходный replay `output/build/261228-102349-main/windows-x64/replay_cr_t212_round4b`
(`main` `9834cd1`): `manifest all_ok=false 12`, падали 2 multi-segment сессии:

| Сессия | source segments | source rows_total | source duration_ms | CR (old) rows | CR (old) duration_ms | Причина |
|---|---:|---:|---:|---:|---:|---|
| `20261228-104242` | 2 (43114+18489) | 61603 | 18488 (посл. сегм.) | 43114 | 43113 | CR читал только `flight.csv`; validator ждал meta rows_total/duration |
| `20261228-104346` | 2 (37808+38582) | 76390 | 38581 (посл. сегм.) | 38582 (в manifest ошибочно 37808) | 38581 | CR читал только `flight.csv` (37808 строк), но растягивал span до meta duration 38581 → 774 мс stale-RC хвоста; `zip_longest`-цикл с ранним `break` недосчитывал строки |

Дополнительно проверено новой валидацией на **старом** бинарнике round4b (чтение бинаря, без
изменения `output/build/261228-*`): новая проверка воспроизводит баг и падает —
`stdout REPLAY_SEGMENT_END count=0 (want 2)`, `CR segments files=1 want 2`,
`meta segments=1 want 2`, `duration_ms=43113 vs 18488`, `rows_total=43114 vs 61603`,
`segment 2: missing source/CR file`.

## 2. Изменения

### 2.1 Логирование (`src/app/app_flight_log.{h,c}`)

- Сессия хранит per-segment записи `segments_detail[]` (до 64 сегментов): `index`,
  `csv_file` (`flight.csv`/`flight_2.csv`/…), `bbl_file` (`flight.bbl`/`flight_2.bbl`/…),
  `rows`, `duration_ms`, `end_reason`, `closed`, `replay_source_sha256`.
- В `meta.json` добавлены **`duration_ms_total`** (сумма длительностей сегментов) и
  **`segments_detail`**; верхнеуровневые `segments`/`rows_total`/`duration_ms` (последний
  сегмент)/`end_reason` сохранены для обратной совместимости. `blackbox_file` сохранён,
  per-segment BBL — в `segments_detail`.
- В replay-маркеры `meta.json`/CSV добавлены `replay_source_segments`,
  `replay_source_sha256_segments[]`, а в заголовке каждого CR-сегмента — `# replay_segment=N`,
  `# replay_source_segment_sha256=<sha source-сегмента>` (для привязки CR-сегмента к источнику).
- Длительности/строки/`end_reason` фиксируются при `flight_restart`/`flight_end`/`discard`/`close`;
  при `restart` сохраняется длительность предыдущего сегмента, новая сессия не создаётся.

### 2.2 Загрузка/replay (`src/app/app_flight_replay.{h,c}`, `src/app/mt_app.c`)

- `app_flight_replay_load()` перебирает все сегменты сессии `flight.csv`, `flight_2.csv`, …;
  хранит per-segment `samples`, `rows`, `base_ms/last_ms`, фактический `duration_ms`
  (`last_ms - base_ms`), `end_reason` (из `event=end` сегмента, для последнего — приоритет meta),
  `has_pause`, начальное состояние АКБ первой строки сегмента и SHA-256 CSV сегмента.
- Top-level совместимость: `source_sha256` = SHA первого сегмента, `rows` = сумма строк,
  `duration_ms`/`duration_ms_total` = сумма span сегментов, `samples`/`sample_count` — алиас
  первого сегмента; добавлены `app_flight_replay_segment_at()` и
  `app_flight_replay_at_segment()` (старый `app_flight_replay_at()` — первый сегмент).
- Span replay берётся по **фактическим строкам сегмента** (`last_ms`), а не по глобальному
  `duration_ms` meta: последний RC-сэмпл не замораживается за пределами сегмента и не пишется
  лишний хвост.
- `app_replay_fill_rc()` подаёт RC активного сегмента; по исчерпании span не последнего сегмента
  `mt_app` завершает CR-сегмент как `restart` (`flight_2.csv`, `t_ms=0` на новом сегменте),
  вызывает `app_reset_flight()` (reset физики/FC, force-disarm, сброс таймеров), восстанавливает
  АКБ первого ряда нового сегмента и продолжает replay; последний сегмент закрывается с
  `end_reason` источника. `REPLAY_SEGMENT_END/START` логируются в stdout.
- Расчёт `--frames` учитывает число сегментов и pre-ARM задержку каждого.

### 2.3 Валидатор (`scripts/replay_bf_log_in_cr.py`)

- Перебирает все `flight*.csv` источника и CR; строки считаются полностью во время потокового
  сравнения (без раннего `break`), проверяются row-count/RC/t_ms каждого сегмента.
- Per-segment проверки: rows, duration, `t_ms=0` на старте CR-сегмента, `end_reason` (CSV +
  `segments_detail`), `closed`, pause, начальные АКБ, статус по контракту `0x81` (ARMED/overflow),
  отсутствие literal `0x95`, per-segment `replay_source_sha256`, `replay_segment`.
- Top-level: `cr_meta.segments == source segments` (вместо `== 1`), `rows_total`,
  `duration_ms` последнего сегмента, `duration_ms_total`, `replay_duration_ms`,
  `replay_source_segments`, SHA meta/всех файлов источника до/после (неизменность), SHA всех
  файлов CR; manifest фиксирует `source_segments_count`/`source_segments`/`cr_segments_count`/
  `cr_segments`/`source_files`/`cr_files` с SHA и деталями.
- Single-segment проверки сохранены и не ослаблены.

### 2.4 Компаратор (`scripts/compare_replay_logs.py`)

- Сессии сравниваются по-сегментно (`flight.csv` ↔ `flight.csv`, `flight_2.csv` ↔
  `flight_2.csv`), `t_ms` между сегментами не смешиваются.
- В `compare.json` добавлен `segments[]` с полным per-segment набором метрик (crash/respawn,
  overflow samples/runs, `low_peak_runs`, sat/peak, status contract, траектория full/pre);
  верхний уровень для multi — агрегат (суммы/максимумы, траектория суммируется по сегментам);
  для одного сегмента верхний уровень совпадает с прежним.
- Несовпадение числа сегментов BF/CR фиксируется как `error` (раньше молча сравнивался только
  первый сегмент). Статусный контракт/overflow/crash-метрики сохранены и не маскируются.

### 2.5 Тесты

- `tests/unit/test_app_flight_log.c`: multi-segment restart → `segments=2`, per-segment rows/
  duration/end_reason/BBL, `rows_total`, `duration_ms_total`, `segments_detail` (PASS 11653).
- `tests/unit/test_app_flight_replay.c`: загрузка 2 сегментов (rows/duration/battery/SHA/timeline),
  отсутствие cross-segment clamp, stale-tail (`meta duration 10` vs CSV span 3 → duration 3),
  multi replay-маркеры CSV/meta (PASS 162).
- `tests/tooling/test_compare_replay_logs.py`: 2-сегментная фикстура, per-segment метрики,
  агрегаты, ошибка при несовпадении числа сегментов (PASS 63).
- `tests/tooling/test_flight_replay_e2e.py`: 2-сегментная фикстура (`3100+3000` мс),
  `REPLAY_SEGMENT_END=2`, CR `flight.csv`+`flight_2.csv`, per-segment rows/duration/RC/t_ms/
  end_reason/pause/SHA/initial, нет .bbl/stale-tail, источник не изменён (PASS 315).

## 3. Replay 12 BF-логов (после фикса)

Команда (использован свежий `build/windows-clangcl-cleanroom/mt_app.exe`,
`sha256=5d4b05a6b2aafe57e2f54958b533896aef877bc29b3eee9ba85d52ccccf5bf58`;
старый `output/build/261228-102349-main/windows-x64/cleanroom/mt_app.exe` не изменялся
согласно ограничению на `output/build/261228-*`):

```powershell
python scripts\replay_bf_log_in_cr.py `
  --source-dir "output\build\261228-102349-main\windows-x64\betaflight\output\logs" `
  --cr-bin "build\windows-clangcl-cleanroom\mt_app.exe" `
  --out "output\build\261228-102349-main\windows-x64\replay_cr_t212_round4c" `
  --timeout 300
```

Итог: **12/12 OK, `manifest all_ok=true`**, 0 падений проверок (60–95 проверок/сессию;
у multi — 92/95). SHA всех файлов источника до/после совпали.

| Сессия | segs | source/CR rows_total | source/CR duration_total | last duration_ms | end_reason | closed | checks |
|---|---:|---:|---:|---:|---|---|---:|
| 20261228-103538 | 1 | 57895 / 57895 | 57894 / 57894 | 57894 | disarm | true | 60 |
| 20261228-103644 | 1 | 34328 / 34328 | 34327 / 34327 | 34327 | disarm | true | 60 |
| 20261228-103722 | 1 | 38581 / 38581 | 38580 / 38580 | 38580 | disarm | true | 60 |
| 20261228-103803 | 1 | 34429 / 34429 | 34428 / 34428 | 34428 | exit_flight | true | 62 |
| 20261228-103842 | 1 | 85251 / 85251 | 85250 / 85250 | 85250 | exit_flight | true | 62 |
| 20261228-104012 | 1 | 59390 / 59390 | 59389 / 59389 | 59389 | disarm | true | 60 |
| 20261228-104112 | 1 | 18342 / 18342 | 18341 / 18341 | 18341 | exit_flight | true | 62 |
| 20261228-104135 | 1 | 62942 / 62942 | 62941 / 62941 | 62941 | disarm | true | 60 |
| 20261228-104242 | 2 | 61603 / 61603 | 61601 / 61601 | 18488 | disarm | true | 92 |
| 20261228-104346 | 2 | 76390 / 76390 | 76388 / 76388 | 38581 | exit_flight | true | 95 |
| 20261228-104516 | 1 | 21101 / 21101 | 21100 / 21100 | 21100 | disarm | true | 60 |
| 20261228-104539 | 1 | 46536 / 46536 | 46535 / 46535 | 46535 | disarm | true | 60 |

Multi-segment детали:

| Сессия | сегмент | файл | source/CR rows | source/CR duration_ms | end_reason | RC/t_ms |
|---|---|---:|---:|---:|---|---|
| 104242 | 1 | flight.csv | 43114 / 43114 | 43113 / 43113 | restart | match |
| 104242 | 2 | flight_2.csv | 18489 / 18489 | 18488 / 18488 | disarm | match |
| 104346 | 1 | flight.csv | 37808 / 37808 | 37807 / 37807 | restart | match |
| 104346 | 2 | flight_2.csv | 38582 / 38582 | 38581 / 38581 | exit_flight | match |

## 4. Сравнение BF↔CR до/после

Команда: `python scripts\compare_replay_logs.py --source-dir ...\betaflight\output\logs
--cr-dir ...\replay_cr_t212_round4c --out ...\replay_cr_t212_round4c\compare.json`.

Single-segment 10 сессий: метрики `bf`/`cr`/`trajectory`/`status_contract_ok`/
`first_crash_any_ms` до (round4b) и после (round4c) **совпадают** (отличается только `path`
CR-лога и добавлены `segments`/segment counts). Multi-segment до/после:

| Сессия | вариант | BF/CR rows | crash BF→CR | overflow BF→CR | runs BF→CR | pre RMS | full RMS | status_ok | segments |
|---|---|---:|---:|---:|---:|---:|---:|---|---:|
| 104242 | до (round4b) | 43114 / 43114 | 2→11 | 698→1823 | 2→17 | 15.54 | 440.22 | true | 0 |
| 104242 | после (round4c) | 61603 / 61603 | 5→14 | 1100→2129 | 4→21 | 9.35 | 371.36 | true | 2 |
| 104346 | до (round4b) | 37808 / 38582 | 3→5 | 657→871 | 2→7 | 1.45 | 381.21 | true | 0 |
| 104346 | после (round4c) | 76390 / 76390 | 4→6 | 657→1218 | 2→9 | 11.18 | 296.75 | true | 2 |

Per-segment после фикса:

- `104242`: seg1 crash 2→11, ovf 698→1823, runs 2→17, pre 15.54/full 440.22; seg2 crash 3→3,
  ovf 402→306, runs 2→4, pre 1.66/full 87.09; оба `status_ok=true`, `low_peak=0`.
- `104346`: seg1 crash 3→5, ovf 657→871, runs 2→7, pre 1.45/full 381.21; seg2 crash 1→1,
  ovf 0→347, runs 0→2, pre 12.05/full 178.76; оба `status_ok=true`, `low_peak=0`.

Физические расхождения (CR чаще падает/overflow выше, полный RMS 193–497 dps, pre-crash RMS
4.5–128 dps) не маскировались — это отдельные задачи паритета физики/FC.

## 5. Тесты и гейты

| Проверка | Результат |
|---|---|
| Сборка cleanroom (`build/windows-clangcl-cleanroom`, все цели) | OK |
| Сборка betaflight (`build/windows-clangcl`, все цели) | OK |
| `ctest -R "app_flight_replay_unit\|replay_log_compare_selftest\|flight_replay_e2e\|flight_log_e2e\|app_flight_log_unit"` cleanroom | 5/5 PASS |
| `ctest -R "app_flight_replay_unit\|replay_log_compare_selftest\|flight_log_e2e\|app_flight_log_unit"` betaflight | 4/4 PASS |
| `ctest -R "det_hover_fc"` cleanroom / `det_hover_bf` betaflight / `replay_v1_v2` cleanroom | PASS (golden не менялись) |
| `test_app_flight_log.exe` / `test_app_flight_replay.exe` | PASS 11653/0; PASS 162/0 |
| `test_compare_replay_logs.py` | PASS 63 |
| `test_flight_replay_e2e.py --fc-backend cleanroom` | PASS 315 |
| `check_deps.py` | OK (14 модулей, ацикличен) |
| `check_flags.py` cleanroom / betaflight | OK (33 / 143 файла, clang-cl) |
| `check_symbols.py` cleanroom / betaflight | OK (8 / 9 библиотек, windows) |
| `check_mojibake.py` | OK (830 файлов, бинарных пропущено 140) |
| `py_compile` изменённых Python-скриптов/тестов | OK |
| `git diff --check` | OK |

**Golden/ADR-040:** формат `.mtreplay`, физика, FC и `cp_state_hash` не менялись; изменения
касаются только CSV/meta метаданных логов и replay-таймлайна. Golden не перегенерировались,
`det_hover_fc`/`det_hover_bf`/`replay_v1_v2` зелёные.

## 6. Ограничения

- Собирались/проверялись только Windows x64 cleanroom и betaflight; x86/WASM/ARM64 и GUI/
  Configurator не пересобирались.
- `replay_bf_log_in_cr.py` запускался со свежей сборкой `build/windows-clangcl-cleanroom/mt_app.exe`
  (старый бинарь `output/build/261228-102349-main/windows-x64/cleanroom/mt_app.exe` не изменялся
  по ограничению задачи; проверка старого бинаря выполнена во временном каталоге и зафиксировала
  падение новой валидации).
- В multi-segment replay каждый сегмент стартует с reset/restart (как BF restart): физика/FC
  сбрасываются, АКБ восстанавливается из первой строки сегмента; сквозное продолжение состояния
  между сегментами не предусмотрено контрактом лога.
- Валидатор требует новые per-segment маркеры (`replay_segment`,
  `replay_source_segment_sha256`, `duration_ms_total`, `segments_detail`) от CR-лога; старые
  CR-бины без них не пройдут (что и требовалось для фикса бага), при этом single-segment формат
  верхнего уровня `meta.json`/CSV сохранён.

## 7. Артефакты

- `output/build/261228-102349-main/windows-x64/replay_cr_t212_round4c/manifest.json`
  (`all_ok=true`, 12/12);
- `output/build/261228-102349-main/windows-x64/replay_cr_t212_round4c/compare.json`
  (сегменты в `segments[]`);
- 12 CR-сессий в `output/build/261228-102349-main/windows-x64/replay_cr_t212_round4c/<session>/`.
