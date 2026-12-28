# T-212 — replay/parity под новую семантику force-disarm

**Дата:** 2026-12-28
**База:** `main` `c5d8297` (PR #230 force-disarm/reset, PR #231 physics/powertrain)
**Ветка:** `task/T-212-replay-force-disarm-parity`
**Задача:** адаптировать replay ручных BF-логов в cleanroom и контракт статусов к новой
семантике force-disarm/crash/respawn/rearm; прогнать 9 новых BF-логов PO и зафиксировать
фактический паритет.

## 1. Причина раннего завершения replay

Новые BF-логи (`output/build/261228-023507-main/windows-x64/betaflight/output/logs`) записаны
на `c5d8297`: после crash FC force-disarm'ится, поэтому в источнике появляются промежуточные
`armed=0` (статусы `0x10`/`0x90`) и события `# event=crash/respawn/rearm`; при этом старый
`app_flight_log_on_tick()` воспринимал спад `FC_STATUS_ARMED` как штатное завершение полёта:

- если CR к моменту спада `armed` в источнике не был в `force_disarm_active`, replay выставлял
  `replay_done=1`, закрывал полёт и выходил из приложения — лог обрывался на первом
  промежуточном `armed=0` (`003958` 37674 из 84989 строк, `004130` 25283 из 67087,
  `004311` 8966 из 59019 и т. д.);
- при промежуточном `armed=0` без `force_disarm_active` строки CSV перестали бы
  сэмплироваться, а повторный ARM начинал бы новый полёт/сбрасывал счётчики.

## 2. Изменения

- **`src/app/mt_app.c`** (`app_flight_log_on_tick`):
  - спад ARMED при активном replay и открытом полёте до исчерпания source-span
    (`!replay_source_ended`) больше не завершает полёт и не ставит `replay_done`; строки CSV
    продолжаются с `armed=0` без разрыва `t_ms`;
  - подъём ARMED при открытом полёте в replay (AUX low→high по `armed`/`rearm` источника)
    логирует `event=rearm`, не начинает новый полёт и не сбрасывает счётчики crash/respawn;
  - сэмплирование CSV продолжается, пока открыт replay-полёт (включая промежуточный
    `armed=0`);
  - явное завершение по `replay_source_ended` закрывает CR-лог с `duration_ms`/`rows_total`
    источника, `closed=true`, `end_reason` источника (`disarm`/`exit_flight`) и `pause` при
    наличии;
  - существующая обработка `force_disarm_active`/`fc_force_disarm()`/`fc_on_respawn()`
    сохранена.
- **`src/app/app_flight_replay.h`** — комментарий контракта статусов дополнен новой семантикой
  (`0x00/0x01/0x80/0x81`, disarmed+overflow `0x80/0x90`, literal `0x95` не обязателен;
  normalize-маска `0x81`, ARMED=`0x01`, overflow=`0x80`). Публичный ABI
  `include/mt_api/` не менялся.
- **`scripts/replay_bf_log_in_cr.py`** — CR и source статусы валидируются по нормализованному
  контракту `0x81`: допустимы `0x00/0x01/0x80/0x81`, ARMED сверяется с колонкой `armed`,
  overflow считается по биту `0x80` (для CR — сумма literal `0x80`+`0x81`), legacy-требование
  `literal 0x95 == overflow` для источника удалено; в `status_contract` добавлены
  `allowed_normalized`, `literal_0x80_samples` и описание новой семантики.
- **`scripts/compare_replay_logs.py`** — `status_contract_ok` допускает нормализованные
  `0x00/0x01/0x80/0x81` и у BF, и у CR; overflow по-прежнему определяется битом `0x80`
  без маскирования.
- **`tests/unit/test_app_flight_replay.c`** — unit-проверки новой семантики статусов
  (`0x00`, `0x10`, `0x90`, `0x80`, `0x81`) и разбора CSV с промежуточным `armed=0` и
  `rearm` (PASS: 113 проверок, 0 падений, CR и BF).
- **`tests/tooling/test_compare_replay_logs.py`** — self-test новой семантики
  (`0x90↔0x80`, `0x10↔0x00`, запрет маскирования overflow, синтетическая пара с
  промежуточным `armed=0`/disarmed+overflow; PASS: 41 проверка).
- **`tests/tooling/test_flight_replay_e2e.py`** — новый e2e-сценарий с промежуточным
  `armed=0`/`rearm` в источнике (полный span, `closed=true`, длительность/строки как у
  источника, строки `armed=0`, событие `rearm`); PASS: 258 проверок (cleanroom).

## 3. Replay 9 новых BF-логов

Команда:

```powershell
python scripts\replay_bf_log_in_cr.py `
  --cr-bin "build/windows-clangcl-cleanroom/mt_app.exe" `
  --out "output\build\261228-023507-main\windows-x64\replay_cr_t212e" `
  --source-dir "output\build\261228-023507-main\windows-x64\betaflight\output\logs" `
  --timeout 300
```

Итог: **9/9 OK, `all_ok=true`**, 0 падений проверок (36–37 проверок на сессию).
Длительности, число строк и `closed=true` совпадают с источником у всех 9; исходные
`flight.csv`/`meta.json` не изменены (SHA-256 проверены manifest).

| Сессия | source duration/rows | CR duration/rows | closed | end_reason | CR crash/respawn | CR events |
|---|---:|---:|---|---|---:|---|
| 20261228-003541 | 45496 / 45497 | 45496 / 45497 | true | disarm | 2 / 2 | start, crash, respawn, rearm, crash, respawn, rearm, rearm, end |
| 20261228-003631 | 49491 / 49492 | 49491 / 49492 | true | disarm | 4 / 4 | start, 4× crash/respawn/rearm, end |
| 20261228-003743 | 18304 / 18305 | 18304 / 18305 | true | disarm | 3 / 3 | start, 3× crash/respawn/rearm, end |
| 20261228-003817 | 54494 / 54495 | 54494 / 54495 | true | disarm | 3 / 3 | start, 3× crash/respawn/rearm, rearm, end |
| 20261228-003916 | 37610 / 37611 | 37610 / 37611 | true | exit_flight | 7 / 7 | start, 7× crash/respawn/rearm, pause, end |
| 20261228-003958 | 84988 / 84989 | 84988 / 84989 | true | disarm | 5 / 5 | start, 5× crash/respawn/rearm, 2× rearm, end |
| 20261228-004130 | 67086 / 67087 | 67086 / 67087 | true | disarm | 8 / 8 | start, 8× crash/respawn/rearm, 3× rearm, end |
| 20261228-004243 | 22992 / 22993 | 22992 / 22993 | true | exit_flight | 2 / 2 | start, 2× crash/respawn/rearm, pause, end |
| 20261228-004311 | 59018 / 59019 | 59018 / 59019 | true | exit_flight | 8 / 8 | start, 8× crash/respawn/rearm, 2× rearm, pause, end |

Нормализованные гистограммы статуса CR: только `0x00/0x01/0x80/0x81`, ARMED-бит совпадает
с колонкой `armed` во всех строках, literal `0x95` у CR = 0, overflow=bit `0x80` = literal
`0x80`+`0x81`; у источника допустимы `0x01/0x00/0x80` (и `0x81` для `003743`), legacy-база
`0x15`/`0x95` не требуется.

## 4. Паритет BF↔CR (фактические метрики)

Команда: `python scripts\compare_replay_logs.py --source-dir ...\betaflight\output\logs
--cr-dir ...\replay_cr_t212e --out ...\replay_cr_t212e\compare.json`.

| Сессия | crash BF→CR | 1-й crash BF→CR, мс | overflow BF→CR | runs BF→CR | low_peak BF→CR | пик BF→CR, dps | pre RMS, dps | full RMS, dps | status_ok |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 20261228-003541 | 1→2 | 13779→6192 | 349→1757 | 1→4 | 0→0 | 2291.8→2291.8 | 6.10 | 384.18 | true |
| 20261228-003631 | 0→4 | —→4842 | 0→646 | 0→5 | 0→0 | 706.3→2291.8 | 15.08 | 266.05 | true |
| 20261228-003743 | 0→3 | —→8011 | 129→460 | 1→3 | 0→0 | 2290.9→2291.8 | 14.07 | 283.14 | true |
| 20261228-003817 | 1→3 | 29118→9148 | 348→694 | 1→3 | 0→0 | 2240.8→2291.8 | 19.50 | 272.72 | true |
| 20261228-003916 | 1→7 | 35282→5317 | 348→1118 | 1→4 | 0→0 | 2291.8→2291.8 | 23.67 | 367.66 | true |
| 20261228-003958 | 3→5 | 6314→4545 | 59→697 | 1→2 | 0→0 | 2291.8→2291.8 | 26.41 | 249.21 | true |
| 20261228-004130 | 3→8 | 25282→7577 | 698→1206 | 2→7 | 0→0 | 2291.8→2291.8 | 26.45 | 324.38 | true |
| 20261228-004243 | 1→2 | 20868→9163 | 348→349 | 1→1 | 0→0 | 2291.8→2291.8 | 14.54 | 339.43 | true |
| 20261228-004311 | 4→8 | 8965→4771 | 753→761 | 4→4 | 0→0 | 2291.8→2291.8 | 17.89 | 311.05 | true |

## 5. Проверки

| Проверка | Результат |
|---|---|
| `test_app_flight_replay.exe` (cleanroom) | PASS (113 проверок, 0 падений) |
| `test_app_flight_replay.exe` (betaflight) | PASS (113 проверок, 0 падений) |
| `test_compare_replay_logs.py --script scripts/compare_replay_logs.py` | PASS (41 проверка) |
| `test_flight_replay_e2e.py --fc-backend cleanroom` | PASS (258 проверок) |
| `test_app_flight_log.exe` (cleanroom/betaflight) | PASS (11638 проверок, 0 падений) |
| `ctest -R "app_flight_replay_unit\|replay_log_compare_selftest\|flight_replay_e2e\|flight_log_e2e\|app_flight_log_unit"` cleanroom | 5/5 PASS |
| `ctest -R "app_flight_replay_unit\|replay_log_compare_selftest\|flight_log_e2e\|app_flight_log_unit"` betaflight | 4/4 PASS |
| Сборка cleanroom и betaflight (`build/windows-clangcl-cleanroom`, `build/windows-clangcl`) | успешно (ninja no work после инкрементальной сборки) |
| `check_deps.py` | OK (14 модулей, граф ацикличен) |
| `check_flags.py` cleanroom / betaflight | OK (32 / 142 файла, clang-cl) |
| `check_symbols.py` cleanroom / betaflight | OK (9 / 10 библиотек, платформа windows) |
| `check_mojibake.py` | OK (821 файл, бинарных пропущено 140) |
| `py_compile` изменённых Python-скриптов | OK |
| `git diff --check` | OK |

## 6. Ограничения и остатки

- Исправлен replay/логирование и контракт статусов: 9/9 replay проходят полный source-span,
  CR-логи закрываются `closed=true` с длительностью/строками источника; это не маскирует
  физические расхождения.
- **CR по-прежнему чаще и раньше падает**, чем BF на этих 9 логах (см. таблицу §4: например
  `003631` 0→4, `004130` 3→8, `004311` 4→8), overflow-сэмплов больше, full-session RMS
  траектории 249–384 dps; pre-crash RMS 6.10–26.45 dps. Это отдельный остаток паритета
  физики/FC (PID/траектория/крэши), не маскируется в тестах/компараторе и требует отдельной
  задачи; сравнительные метрики зафиксированы в `compare.json`.
- Сравнение статусов ведётся по нормализованному контракту `x & 0x81`, а не по literal
  значению: `capability`-биты BF (`0x04/0x10`) и CR (`0x00`) намеренно игнорируются,
  overflow при этом не маскируется (`0x80/0x81` отличаются от `0x00/0x01`).
- Проверялись только Windows x64 cleanroom/betaflight сборки; x86/WASM/ARM64 и GUI/Configurator
  в этой сессии не пересобирались/не проверялись.

## 7. Артефакты

- `output/build/261228-023507-main/windows-x64/replay_cr_t212e/manifest.json` (`all_ok=true`);
- `output/build/261228-023507-main/windows-x64/replay_cr_t212e/compare.json`;
- 9 CR-сессий в `output/build/261228-023507-main/windows-x64/replay_cr_t212e/<session>/`.
