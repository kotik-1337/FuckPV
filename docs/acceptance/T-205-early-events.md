# T-205 — Fix F-5 (MINOR T-194): буферизация событий crash/respawn в первые <3 с полёта

**Дата:** 2026-12-27

**Задача:** T-205 («Fix F-5 (MINOR T-194): потеря событий crash/respawn в первые <3 с», запрос PO 2026-12-27)

**Ветка:** `fix/T-205-early-events`, база `main` (`0d82c4e`, включает T-200…T-204)

**Статус:** выполнено; production-код `app_flight_log` и `mt_app` исправлен, добавлены unit/e2e регрессии, гейты зелёные.
`docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md` и пользовательские файлы не изменялись.

## 1. Диагноз (F-5)

В T-194 `acro_7racing_bando` в логах был `respawn count=1`, но отсутствовал `crash count=1`: крэш
происходил в первые <3 с полёта, до материализации сессии лога (`min_flight_ms=3000`, T-182).

Причина в `src/app/app_flight_log.c`:
- до достижения порога 3 с `fl->flight_saved == 0`, сессия/CSV ещё не созданы (`fp == NULL`,
  `segment_open == 0`); строки копятся в `pending`, но `app_flight_log_event()` проверял
  `if (!fl || !fl->fp || !fl->segment_open || ...) return;` и молча терял событие;
- в `mt_app.c` события `crash`/`respawn` пишутся в тике до сэмплирования (`app_flight_log_on_tick`):
  `crash` на t≈2663 мс попадал до материализации и терялся, а `respawn` на t≈3010 мс — уже после
  материализации (строка 3000 мс), поэтому оставался в CSV; отсюда `respawn count=1` без `crash count=1`;
- сброс счётчиков T-192 на rising edge ARM работал корректно (`crash_count=1`, `respawn_count=1`
  в каждом полёте), терялась именно запись события, а не нумерация;
- T-200 replay-маркеры к этому не относятся: сессия/replay-заголовок создаются штатно при
  материализации; событие терялось одинаково для обычного и replay-полёта.

Воспроизведение на HEAD `0d82c4e` (изолированный C-прогон `app_flight_log` и логи T-194):
- в T-194 `acro_7racing_bando` (cleanroom и betaflight) первая пара событий начинается с
  `# event=respawn count=1` при отсутствии `# event=crash count=1`;
- вызов `app_flight_log_event("crash","count=1")` до `t_ms=3000` с последующим продолжением полёта
  до 3500 мс materialized CSV не содержит строки `crash` (событие отбрасывалось при `fp==NULL`).

## 2. Исправление

### 2.1 `src/app/app_flight_log.h` / `src/app/app_flight_log.c`

- Добавлен pending-буфер событий `app_flight_log_pending_event` (`after_row`, `name[32]`,
  `detail[128]`): событие запоминает число уже накопленных pending-строк на момент вызова.
- `app_flight_log_event()`:
  - при `flight_open && !flight_saved` (до материализации) кладёт событие в pending-буфер;
  - после материализации пишет строку события напрямую в открытый CSV, как раньше;
  - вне полёта/без CSV сохраняет прежнее поведение (не пишет);
  - работает для любых событий (`crash`, `respawn`, `restart`, `pause` и т.д.).
- `fl_materialize()` при создании CSV выводит pending-события в исходном порядке: перед строкой
  с индексом `i` пишет события с `after_row <= i`, оставшиеся — после последней pending-строки.
  Так событие остаётся между строками, актуальными на его момент (например, `crash` после t=2662
  перед t=2663), а не переносится в конец 3-секундного окна.
- `fl_pending_free()` освобождает и строки, и события; сброс выполняется при материализации,
  `flight_end` (короткий полёт), `flight_restart`, `flight_discard` и `close`; `flight_begin`
  обнуляет `pending_event_count`.
- Поведение отбрасывания полётов <`min_flight_ms` сохранено: события короткого полёта просто
  освобождаются вместе с pending-строками, папка/meta/CSV не создаются.
- Дубли не возникают: после материализации буфер очищается, а `flight_saved=1` переводит
  последующие события в прямую запись; при `flight_saved=1` pending-ветка недостижима.

### 2.2 `src/app/mt_app.c`

- Добавлен детерминированный сценарий `flight-log-early-crash` (два полёта в одном процессе:
  импульс газа на ~1.0 с, `crash`/`respawn` в первые <3 с, полёт длится 4.5 с, затем DISARM;
  второй полёт повторяет тот же профиль). Нужен для e2e-регрессии F-5; существующие сценарии
  `flight-log-cycle-crash`, `flight-log-short`, `flight-log-cycle` не изменены.

### 2.3 Что не менялось

- Счётчики `crash_count`/`respawn_count` и их сброс на ARM (T-192) — без изменений; события
  по-прежнему нумеруются `count=1` в каждом полёте.
- Replay-маркеры T-200 (`app_flight_log_fill_replay_info`, CSV/meta-заголовки) и `app_flight_replay.*`
  не изменялись; `flight_replay_e2e` проходит.
- Формат CSV/meta, порог `min_flight_ms=3000`, лимит строк, golden/пресеты/`include/mt_api/` —
  без изменений.

## 3. Тесты

### 3.1 Unit (`tests/unit/test_app_flight_log.c`)

Добавлены проверки 12–14:
- **12 (ранние события в длинном полёте):** `crash count=1` на t≈1000, `respawn count=1` на
  t≈1500, `restart` на t≈1800 до порога 3000 мс; до порога сессия не создана; на 3000 мс CSV
  материализуется, все три события присутствуют ровно по одному разу, порядок `crash → respawn →
  restart`, события стоят после строк t=999/1499/1799 (не в хвосте), первые 3001 строка сохранены.
- **13 (короткий полёт <3 с):** ранние `crash`/`respawn` в полёте 2499 мс → `flight_end` не
  сохраняет полёт, сессия/папка не созданы, pending-буфер строк и событий освобождён.
- **14 (несколько полётов):** два последовательных длинных полёта с ранними событиями → разные
  папки, в каждом CSV ровно по одной паре `crash count=1`/`respawn count=1`, нет `count=2`.

Результат: `test_app_flight_log: PASS (11638 проверок, 0 падений)` — cleanroom и betaflight.

### 3.2 E2E (`tests/tooling/test_flight_log_e2e.py`)

Добавлена проверка **11c** (сценарий `flight-log-early-crash`, 720 кадров):
- `mt_app: CRASH count=1` ×2 и `RESPAWN count=1` ×2, нет `count=2`, `flog_started=2 flog_saved=2`;
- 2 сессии, в каждом CSV `event=crash count=1` и `event=respawn count=1` ровно по одному разу;
- времена событий (по последней строке данных до комментария) `< 3000` мс, `crash` раньше
  `respawn` (cleanroom: ~2121/2471 и ~2105/2455 мс; betaflight: ~2113/2463 и ~2097/2447 мс);
- шаг `t_ms=1`, первая строка ARM/`t_ms=0`, `rows = duration_ms+1`, `meta closed`, `segments=1`,
  `end_reason=disarm`, `.bbl` только в betaflight.

Существующие e2e-проверки (короткий полёт <3 с — п. 10, два полёта с крэшем после 3 с — п. 11b,
replay — `flight_replay_e2e`) сохранены и проходят.

### 3.3 Проверка `acro_7racing_bando`

Дополнительно прогнан `autotest-acro` с `preset=drone_7_racing.json`, `level=bando/bando.mtlvl`
(headless, 3000 кадров) на cleanroom и betaflight: в обоих логах присутствуют все пары
`event=crash count=N` / `event=respawn count=N` начиная с `count=1` (на текущем коде с T-201…T-204
первый крэш пришёлся на t≈3265/3265 мс, respawn ≈3615 мс — уже после порога; буферизация <3 с
дополнительно доказана детерминированным `flight-log-early-crash` и unit-тестом 12).

## 4. Команды и результаты

Сборки (clang-cl, Windows; build-кэши cleanroom/betaflight переконфигурированы с
`-DPython3_EXECUTABLE=C:\Python312\python.exe`, т.к. в старом кэше был отсутствующий путь miniconda;
исходники репозитория это не меняет):

```powershell
cmake --build build\windows-clangcl-cleanroom --config Debug --target test_app_flight_log mt_app
cmake --build build\windows-clangcl --config Debug --target test_app_flight_log mt_app
```

Тесты:

```powershell
.\build\windows-clangcl-cleanroom\test_app_flight_log.exe
# -> test_app_flight_log: PASS (11638 проверок, 0 падений)
.\build\windows-clangcl\test_app_flight_log.exe
# -> test_app_flight_log: PASS (11638 проверок, 0 падений)

ctest --test-dir build\windows-clangcl-cleanroom -R "app_flight_log_unit|flight_log_e2e|flight_replay_e2e|flight_log_compare" --output-on-failure
# -> 4/4 passed (flight_log_e2e 19.91 s, flight_replay_e2e 3.73 s)
ctest --test-dir build\windows-clangcl -R "app_flight_log_unit|flight_log_e2e|flight_replay_e2e|flight_log_compare" --output-on-failure
# -> 3/3 passed (flight_log_e2e 24.05 s; flight_replay_e2e в betaflight-сборке не зарегистрирован)

cmake --build build\windows-clangcl-cleanroom --config Debug --target test_flight_control_parity
cmake --build build\windows-clangcl --config Debug --target test_flight_control_parity
python tests\tooling\compare_flight_parity.py --fast --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe
# -> Summary: cases=34 checks_passed=433 n/a=0 LevelA_fails=0 LevelB_fails=0
python tests\tooling\compare_flight_parity.py --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe
# -> Summary: cases=96 checks_passed=1231 n/a=0 LevelA_fails=0 LevelB_fails=0
```

Гейты:

```powershell
python -m py_compile tests\tooling\test_flight_log_e2e.py       # -> OK
python scripts\check_mojibake.py                                # -> check_mojibake: OK (800 файлов...)
python scripts\check_deps.py --root . --modules modules.json    # -> check_deps: OK (14 модулей...)
python scripts\check_flags.py --compile-commands build\windows-clangcl-cleanroom\compile_commands.json
# -> check_flags: OK (32 детерминированных файлов, clang-cl: 32)
python scripts\check_flags.py --compile-commands build\windows-clangcl\compile_commands.json
# -> check_flags: OK (142 детерминированных файлов, clang-cl: 142)
python scripts\check_symbols.py --build-dir build\windows-clangcl-cleanroom --platform windows
# -> OK (9 библиотек, 78172 инструкций)
python scripts\check_symbols.py --build-dir build\windows-clangcl --platform windows
# -> OK (10 библиотек, 148587 инструкций)
git diff --check -- <файлы T-205>                               # -> чисто
```

## 5. Файлы T-205

- `src/app/app_flight_log.h` — тип/поля pending-буфера событий.
- `src/app/app_flight_log.c` — буферизация и упорядоченный вывод событий при материализации.
- `src/app/mt_app.c` — детерминированный сценарий `flight-log-early-crash`.
- `tests/unit/test_app_flight_log.c` — unit-регрессии 12–14.
- `tests/tooling/test_flight_log_e2e.py` — e2e-регрессия 11c.
- `docs/acceptance/T-205-early-events.md` — настоящий отчёт (новый).

Не изменялись: `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, пользовательские
`input_profile_custom.json`, `settings_calibration.json`, `settings_ui.json`; `docs/acceptance/T-194-*`,
`T-192`, `T-200`…`T-204`, golden, `research/`, `include/mt_api/`.

## 6. Остатки и риски

- События вне открытого полёта (между полётами/до ARM/после DISARM), как и раньше, в CSV не
  пишутся: буферизация действует только для активного полёта до материализации.
- При исчерпании лимита `max_rows` события, попавшие после лимита до материализации, как и
  строки, не выводятся в закрытый CSV; это согласовано с поведением лимита T-151.
- При ошибке выделения памяти под pending-буфер событий событие пропускается (как и строка
  pending) — без изменения поведения при нормальной памяти.
- В T-194 старые логи `acro_7` (`output/build/.../autotest_logs_long`) не перезаписывались;
  повторная генерация полного набора автотестов и финальная приёмка паритета — в T-196.
- F-1…F-4 (блокеры T-194) остаются отдельными задачами; T-205 закрывает только F-5.

**Коммит/ветка:** `fix/T-205-early-events`, PR в `main` (не слит).
