# T-200 — автоматический replay существующих ручных BF-логов в cleanroom

**Дата:** 2026-12-27  
**Задача:** T-200 («взять существующие логи bf и воспроизвести их в cr», указание PO)  
**Ветка:** `task/T-200-bf-log-replay-cr`, база `main` (`9a568b8`)  
**Сборка:** `build/windows-clangcl-cleanroom/mt_app.exe` (x64, clang-cl 20.1.8 + lld-link через `vcvars64.bat`);  
BF-сборка для общих целей: `build/windows-clangcl/mt_app.exe`. В `meta.json` CR-логов `git_commit=9a568b81cf30` — бинарь собран из рабочего дерева ветки T-200 до коммита (все изменения T-200 в сборке).  
**Статус:** выполнено; все 9 существующих BF-логов реально воспроизведены в CR, `all_ok=true`; публичные заголовки `include/mt_api/` и golden-реплеи не менялись.

## 1. Архитектура replay

Добавлен приватный модуль `src/app/app_flight_replay.{h,c}` (только C17/stdlib, без публичного ABI):

- **Источник** — путь к `flight.csv` или к каталогу сессии; при каталоге читается `flight.csv` и (если есть) `meta.json`. Исходные файлы открываются только на чтение; SHA-256 `flight.csv` и `meta.json` считается до/после и фиксируется в маркерах.
- **Парсер CSV** читает `#`-комментарии (в т.ч. `event=pause`, `event=end reason=...`, `preset/level/seed/sample_rate_hz/backend/git_commit`), заголовок колонок по именам (`t_ms,rc_a,rc_e,rc_t,rc_r,armed`; остальные колонки, включая гироскоп/моторы, игнорируются) и строки RC с проверкой монотонности `t_ms`; значения RC клампятся в 1000..2000 мкс (все 9 логов уже в этом диапазоне — значения не изменяются). Метаданные `meta.json` (простым JSON-сканером) имеют приоритет над CSV-комментариями.
- **Таймлайн в CR** (`mt_app.c: app_replay_fill_rc`, ветка в `sim_step_tick`): до ARM (`MT_APP_SCEN_ARM_TICKS = 5200` тиков, 0.65 с) — нейтраль/DISARM; с тика ARM подаются записанные AETR на 8 кГц (`t_rel_ms = (fc_tick - arm)/8`), 1 мс лога = 8 тиков FC; после строки `t_ms = duration_ms` на следующем тике AUX1=1000 (DISARM). Это даёт точное совпадение `duration_ms` и числа строк (`duration_ms + 1`) без лишней строки/зависания длинного лога. Гироскоп/моторы/статус BF как входы **не подаются** — физика и контроллер CR считают сами.
- **Завершение**: на падении `FC_STATUS_ARMED` лог закрывается с `end_reason` источника (для 022337 — `exit_flight`); если в CSV источника был `event=pause`, перед `end` зеркалируется `# event=pause`; затем приложение штатно выходит из цикла (`quit_requested`).
- **Авто-параметры**: preset/level из `meta.json` (или CSV) сопоставляются с data-dir CR (`.../betaflight/presets/X` → `presets/X`, `.../betaflight/levels/bando/bando.mtlvl` → `levels/bando/bando.mtlvl`; fallback по basename). Если ресурс не найден — `MT-E-REPLAY`, код возврата 3, без запуска полёта. Явные `--preset`/`--level` переопределяют источник; seed из meta источника применяется к `desc.master_seed` (явного `--seed` в приложении нет).
- **Лог CR**: при replay без `--flight-log` включается автоматически в отдельный root `output/replay_logs`; при `--flight-log=<root>` пишется в `<root>/<timestamp>/` (не смешивается с ручными `cleanroom/output/logs`). `--no-flight-log` по-прежнему сильнее.

## 2. CLI и скрипт

```powershell
# один источник (каталог сессии или flight.csv)
mt_app.exe --headless --no-save --replay-log <session-dir|flight.csv> `
           --flight-log=<replay-root> [--preset <...>] [--level <...>] [--autotest]

# пакетный прогон 9 BF-логов
python scripts\replay_bf_log_in_cr.py `
  --cr-bin "build\windows-clangcl-cleanroom\mt_app.exe" `
  --out "output\build\261227-090551-main\windows-x64\replay_cr" `
  --source-dir "output\build\261227-090551-main\windows-x64\betaflight\output\logs"
```

`scripts/replay_bf_log_in_cr.py` (stdlib): принимает `--source-dir`/позиционные источники, `--cr-bin`, `--out`, опционально `--preset/--level/--autotest/--timeout`; запускает CR headless, проверяет новый CR-лог (маркеры, hash, closed, duration/rows/RC, события), сверяет неизменность исходных файлов, пишет `manifest.json`. Код возврата: 0 — все ok, 1 — ошибки проверок/прогонов, 2 — неверные аргументы/нет бинаря/источников.

## 3. Формат маркеров replay

CSV-комментарии в заголовке CR-лога:

```
# replay=true
# replay_of=<каталог исходной сессии>
# replay_session=<session_local источника>
# replay_backend=<backend источника>
# replay_source_git_commit=<git_commit источника>
# replay_source_sha256=<SHA-256 flight.csv источника>
# replay_source_meta_sha256=<SHA-256 meta.json источника>
# replay_source_preset=<preset источника>
# replay_source_level=<level источника>
# replay_end_reason=<end_reason источника>
# replay_duration_ms=<duration_ms источника>
# replay_source_autotest=<0|1>
```

`meta.json` CR-лога дополнительно содержит `"replay": true` и одноимённые поля `replay_of`, `replay_session`, `replay_backend`, `replay_source_git_commit`, `replay_source_sha256`, `replay_source_meta_sha256`, `replay_source_preset`, `replay_source_level`, `replay_end_reason`, `replay_duration_ms`, `replay_source_autotest`. CR-лог не считается autotest (`"autotest": false`, `# autotest=1` отсутствует), пока не передан `--autotest`; тогда `autotest=true` и `# autotest=1` появляются вместе с `replay=true`.

## 4. Изменённые файлы

- `src/app/app_flight_replay.h`, `src/app/app_flight_replay.c` — новый модуль разбора/timeline/SHA-256/резолва путей.
- `src/app/app_flight_log.h`, `src/app/app_flight_log.c` — additive replay-поля info/meta/CSV.
- `src/app/mt_app.c` — CLI `--replay-log`, загрузка источника/авто preset/level/seed, подача RC по таймлайну, завершение, replay-root по умолчанию, освобождение памяти.
- `CMakeLists.txt` — источник `app_flight_replay.c` в `mt_app`; unit `test_app_flight_replay`; e2e `flight_replay_e2e` (только cleanroom).
- `scripts/replay_bf_log_in_cr.py` — пакетный runner.
- `tests/unit/test_app_flight_replay.c`, `tests/tooling/test_flight_replay_e2e.py` — тесты.
- `docs/acceptance/T-200-bf-log-replay-cr.md` — этот отчёт.

Не менялись: `include/mt_api/`, `research/`, golden, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, пользовательские `input_profile_custom.json` / `settings_*.json`, ручные логи `cleanroom/output/logs`.

## 5. Тесты и проверки

```powershell
# Сборка (vcvars64.bat + LLVM 20.1.8 в PATH)
cmake --build build\windows-clangcl-cleanroom --parallel 6
cmake --build build\windows-clangcl --target mt_app test_app_flight_log test_app_flight_replay --parallel 6

# Unit/e2e
build\windows-clangcl-cleanroom\test_app_flight_replay.exe   # PASS (65 проверок, 0 падений)
build\windows-clangcl-cleanroom\test_app_flight_log.exe      # PASS (6110 проверок, 0 падений)
python tests\tooling\test_flight_replay_e2e.py --app build\windows-clangcl-cleanroom\mt_app.exe `
  --workdir build\windows-clangcl-cleanroom\flight_replay_e2e_work --fc-backend cleanroom
# flight_replay_e2e: PASS (cleanroom, 164 проверок)
build\windows-clangcl\test_app_flight_replay.exe             # PASS (65 проверок) — общий unit в BF-сборке
build\windows-clangcl\test_app_flight_log.exe                # PASS (6110 проверок)

ctest --test-dir build\windows-clangcl-cleanroom `
  -R "app_flight_replay_unit|app_flight_log_unit|flight_log_e2e|flight_replay_e2e" --output-on-failure
# 4/4 passed; ранее расширенный набор (вкл. mt_app_e2e, mt_app_smoke, fc_parity_unit,
# flight_control_e2e, flight_log_compare_selftest, portable_dist_test) — 10/10 passed.

# Parity-компаратор CR↔BF
python tests\tooling\compare_flight_parity.py --fast --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe
# cases=31 checks_passed=360 LevelA_fails=0 LevelB_fails=0
python tests\tooling\compare_flight_parity.py --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe
# cases=90 checks_passed=1059 LevelA_fails=0 LevelB_fails=0

# Гейты
python scripts\check_deps.py --root . --modules modules.json     # OK (14 модулей)
python scripts\check_flags.py --compile-commands build\windows-clangcl-cleanroom\compile_commands.json  # OK (32)
python scripts\check_symbols.py --build-dir build\windows-clangcl-cleanroom --platform windows          # OK (9 библиотек, 77801 инструкций)
python scripts\check_mojibake.py                                  # OK (787 файлов)
python -m py_compile scripts\replay_bf_log_in_cr.py tests\tooling\test_flight_replay_e2e.py
git diff --check                                                  # чисто
```

**Исправленная ошибка сборки BF:** первая попытка BF-сборки дала `lld-link: duplicate symbol: tolower` (`fc_sitl_bf.lib(string_light.c.obj)` vs `ucrt.lib`) из-за `ctype.h/tolower` в `app_flight_replay.c`; заменено на локальный ASCII-lower, BF-сборка и unit-тест проходят. E2E replay регистрируется только для cleanroom: в BF-сборке собственный ARM/RC-тракт BF смещает таймлайн (см. ограничения).

### 5.1 Пакетный прогон 9 BF-логов

```powershell
python scripts\replay_bf_log_in_cr.py `
  --cr-bin "build\windows-clangcl-cleanroom\mt_app.exe" `
  --out "output\build\261227-090551-main\windows-x64\replay_cr" `
  --source-dir "output\build\261227-090551-main\windows-x64\betaflight\output\logs"
# MANIFEST ...\replay_cr\manifest.json all_ok=True
```

Итог: 9/9 `OK`, `manifest.json` — `all_ok: true`. Для каждого лога проверено: `closed=true`, `rows_total = duration_ms + 1`, `duration_ms`/`end_reason` совпадают с источником, все строки `t_ms` и `rc_a/rc_e/rc_t/rc_r` совпадают с BF-логом построчно (0 расхождений), `replay=true`, `replay_of`/`replay_session`/`replay_backend`/`replay_source_git_commit`/`replay_source_sha256`/`replay_source_meta_sha256` присутствуют и совпадают с источником, `autotest=false`, `.bbl` в CR нет. Исходные 9 BF-логов (CSV+meta) и 10 ручных CR-логов из `cleanroom/output/logs` побайтово не изменились (сверка SHA-256 до/после).

## 6. Результаты по всем 9 BF-логам

Корень CR-логов: `output/build/261227-090551-main/windows-x64/replay_cr/` (в таблице — относительный путь от него).  
Во всех строках: `replay_of` = `<корень>\betaflight\output\logs\<source session>` (в meta — с прямыми слэшами), `replay_source_sha256` = SHA-256 исходного `flight.csv` (полные значения — в §6.1), `closed=true`, `autotest=false`, preset/level подставлены из meta (CR-пути `build/windows-clangcl-cleanroom/presets|levels/...`), seed `0x0000000000000001`.

| Source session | Preset | duration_ms | CR output (относительно `replay_cr/`) | Rows | closed | replay_of / source sha256 | Замечания |
|---|---|---:|---|---:|---|---|---|
| 20261227-022213 | drone_5_freestyle.json | 76312 | `20261227-022213/20261227-032026` | 76313 | true | 20261227-022213 / `d704ad33…` | disarm; CR crash/respawn 9/9 vs BF 2/2 |
| 20261227-022337 | drone_7_longrange.json | 108502 | `20261227-022337/20261227-032035` | 108503 | true | 20261227-022337 / `0786b181…` | **pause + exit_flight** зеркалированы; CR crash/respawn 6/6 vs BF 1/1 |
| 20261227-022537 | drone_3_cinewhoop.json | 64356 | `20261227-022537/20261227-032046` | 64357 | true | 20261227-022537 / `dfe4aa9d…` | disarm; CR crash/respawn 3/3 vs BF 1/1 |
| 20261227-022648 | drone_3_cinewhoop.json | 79272 | `20261227-022648/20261227-032054` | 79273 | true | 20261227-022648 / `4803c88a…` | disarm; CR crash/respawn 1/1 vs BF 0/0 |
| 20261227-023559 | drone_5_racing.json | 10880 | `20261227-023559/20261227-032102` | 10881 | true | 20261227-023559 / `cf965494…` | disarm; CR crash/respawn 1/1 vs BF 0/0 |
| 20261227-023628 | drone_5_freestyle.json | 61056 | `20261227-023628/20261227-032104` | 61057 | true | 20261227-023628 / `b9e0d5d3…` | disarm; CR crash/respawn 2/2 vs BF 3 crash / 2 respawn |
| 20261227-024036 | drone_7_racing.json | 71396 | `20261227-024036/20261227-032112` | 71397 | true | 20261227-024036 / `ba447efe…` | disarm; CR crash/respawn 13/13 vs BF 2/2 |
| 20261227-024149 | drone_7_racing.json | 7252 | `20261227-024149/20261227-032119` | 7253 | true | 20261227-024149 / `dc265558…` | disarm; CR crash/respawn 1/1 vs BF 0/0 |
| 20261227-024202 | drone_7_racing.json | 19624 | `20261227-024202/20261227-032121` | 19625 | true | 20261227-024202 / `29f44fa6…` | disarm; CR crash/respawn 2/2 vs BF 1/1 |

Примечание по событиям: различия числа `crash`/`respawn` — результат независимого расчёта физики/контроллера CR при одинаковом RC-входе, а не дефект replay; это материал для T-196/T-201..T-205. Полный `manifest.json` с проверками и списками событий — в `output/build/261227-090551-main/windows-x64/replay_cr/manifest.json` (gitignored).

### 6.1 Полные SHA-256 источников

| Source session | SHA-256 `flight.csv` | SHA-256 `meta.json` |
|---|---|---|
| 20261227-022213 | `d704ad330e11f998e18defbe1f8b563066358aae5b23ecf7cdc6f26765e6b7d8` | `42f4852420f5bb8d0671fed5056136f2afe733c11539b0e7719dd13aace03b41` |
| 20261227-022337 | `0786b181c72ce5a4744b251b4e4b0eb9343871f14b37583711713adafda74869` | `5de37aef0bd1fc7294214891a5bad3fec351b7b9813ce325cd2f80ec5f32068a` |
| 20261227-022537 | `dfe4aa9d7c264acbe27d7cc57b207a42bb3dbba2c01541e171f7935a68f3cff7` | `cc303585f80e871ce3fd374b262ddfd711d5e3b8f272c8a708e937e2bec8a4e5` |
| 20261227-022648 | `4803c88a63b682561682875143c4b1f4e21cf5930028a58ee295e0872ea499ab` | `1fcfcc2b1848488bec9672da1aceb0a96596ea5d68b571b0a446e287e497d507` |
| 20261227-023559 | `cf96549432154a6ec39d676183c629fda28f01e70087cddef08b291ce34fbcf5` | `0d87b184aada0c0ff2950fc06692d17934548bf3935e917837b9ea2d24c66ee5` |
| 20261227-023628 | `b9e0d5d37693bf1b4938ba9b548a333757da3e580b898fa3b91c4ab3ac0fc660` | `1dc39239a42f8a3322bb09f95921a4f2e36c9f667e41c67bdd9db13f65a7b2de` |
| 20261227-024036 | `ba447efecb41ec18d0dde9e58c22bdf52041c3aab2659c9f118e6a18979b3de5` | `2d3a24a35d27a58e9a8ff08a915ffc1cfe506b77f1d33b4e5aae545df212bbf4` |
| 20261227-024149 | `dc26555884d30d657edd4895684c41b43ee74ce737ed334e797a87058b43434a` | `0d185e789a4fab4675b4379cc16b203a1d92c6ed3b7a9b54e8f5a5344eab9257` |
| 20261227-024202 | `29f44fa6c3bfd9540e88a86687420e05d446050470c083ef8e9415c2c3a031a0` | `96eeac6ced4b3a5884f290ecbe6986c6fc49f375a3e533ca23b3ca6f07fa6721` |

## 7. Ограничения

- **Только CR** как цель replay: BF-сборка компилируется, общий unit проходит, но e2e replay для BF не регистрируется — ARM/RC-тракт Betaflight смещает вход (в тесте ~+12 мс и сдвиг RC). Задача T-200 — replay в cleanroom.
- Формат ожидает один сегмент `flight.csv` с `t_ms` от ARM (0), колонками `rc_a/rc_e/rc_t/rc_r/armed` и `sample_rate_hz`; мультисегментные `flight_2.csv` и разрывы/мид-флайт DISARM в одном логе не воспроизводятся отдельными сессиями (в 9 логах таких нет).
- У `event=pause` в CSV-комментариях нет времени; он зеркалируется непосредственно перед завершением (в единственном логе с pause — 022337 — pause и был непосредственно перед `exit_flight`).
- Полёты короче `min_flight_ms=3000` отбрасываются существующей логикой T-182 (все 9 длиннее 7,25 с).
- Пакетный runner запускает `--headless --no-save` (детерминированный fixed-dt); интерактивный оконный replay также работает, но при `scenario=none` окно идёт по реальному времени.
- `autotest` источника сохраняется в `replay_source_autotest`, но не переносится в флаг CR: CR-лог становится `autotest=true` только по `--autotest`.

## 8. Рекомендации для T-196 / T-201..T-205

1. Использовать `output/.../replay_cr/<session>/<timestamp>/flight.csv` как единый воспроизводимый CR-набор для паритета с BF (RC/t_ms совпадают точно; сравнивать физику/контроллер, исключая `wall_time/wall_ms` и не подавая гироскоп/моторы BF).
2. В T-196/анализе паритета учитывать `replay_of`, `replay_source_sha256`, `replay_end_reason` и `replay_duration_ms` из meta/CSV, чтобы отличать replay-логи от ручных/автотестовых.
3. После исправлений T-201..T-205 перегенерировать CR-логи тем же `scripts\replay_bf_log_in_cr.py` (манифест `all_ok=true` — обязательный gate) и сравнивать с BF-источниками; расхождения crash/respawn (особенно 024036 13 vs 2, 022213 9 vs 2) — приоритетные кандидаты на разбор паритета.
4. При необходимости расширить `app_flight_replay` на мультисегментные логи и временные метки pause; сейчас формат их не содержит.
