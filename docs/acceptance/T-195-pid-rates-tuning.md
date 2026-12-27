# T-195 — настройка per-class PID/rates 3"/5"/7" по BF-логам и replay BF→CR

**Дата:** 2026-12-27  
**Задача:** T-195 («Этап 2 / настройка PID/rates 3"/5"/7"», запрос PO 2026-12-26; уточнение 2026-12-27)  
**Ветка:** `task/T-195-per-class-pid-tuning`, база `main` (`4b08272`, включает T-200…T-205).  
**Сборки:** `build/windows-clangcl-cleanroom` (cleanroom, clang-cl 20/23 + lld-link) и
`build/windows-clangcl` (Betaflight 4.5.1 host-HAL); пересобраны после T-201…T-205 и тюнинга.  
**Статус:** тюнинг применён в общем механизме T-191 (CR и BF одинаково), проверен на parity-сценариях
и 9 ручных BF-логах через replay T-200. **Паритет CR↔BF на полёте НЕ заявлен принятым** —
финальная приёмка остаётся за T-194/T-196.

## 1. Исходная оценка (T-191 baseline, текущий код T-201…T-205)

Источник парных ручных траекторий — 9 BF-логов (`output/build/261227-090551-main/windows-x64/
betaflight/output/logs/20261227-*`: 5" Racing `023559`, 5" freestyle `022213`/`023628`,
7" Racing `024036`/`024149`/`024202`, 7" long-range `022337`, 3" cinewhoop `022537`/`022648`).
BF-логи записаны на T-191 baseline (commit `6a7e719`), поэтому в replay CR они являются источником
RC/событий, а не эталоном нового тюнинга; паритет нового профиля проверялся отдельно на обоих
собранных FC-бинарниках (parity-сценарии T-193 + новые `r3_*`/`r7_yaw_high_1.0`).

Базовые метрики (CR parity-сценарии, `test_flight_control_parity`):

| Проблема | Сценарий/лог | Baseline |
|---|---|---|
| 7" yaw медленный/отскок/хвост | `r7_step_yaw_0.4` | mean 1.753 (want 1.829), ov **44.3 %**, settle **1126 мс**, rms 0.1075, post 0.996 |
| 7" yaw на высоком стике | `r7_yaw_high_0.6` | mean 3.606 (want 3.749), ov **36.2 %**, settle **1182 мс**, rms 0.1919 |
| 7" полный стик yaw (T-193) | `r7_yaw_high_1.0` | settle **1622–1624 мс > 1.5 с**; в ручных BF 7" логах хвост yaw после release часто >2.5 с |
| 3" yaw/класс | `r3_step_yaw_0.4` | mean 1.866 (want 1.969), ov **50.3 %**, settle **1162 мс**, rms 0.1354 |
| 3" высокий yaw | `r3_yaw_high_0.8` / `1.0` | settle **1593 мс** / **1687 мс > 1.5 с**, rms 0.671 / 0.660 |
| 3" насыщение | BF 3" логи | 28.9–30.8 % всего, но **80.3–84.5 %** при `rc_t≥1800` против **1.2–2.2 %** при `rc_t<1800` — физический предел тяги (T/W≈5.6), не PID |
| 5" yaw-отскок/дёрганье | `step_yaw_0.4`, `r5_step_yaw_0.4` | ov **34.3 / 36.4 %**, rms 0.0655 / 0.0653, post 0.986; `yaw_high_0.6` settle 1066 мс |
| 5" CR vs BF (matched окно 5 Racing [0,6.98 с)) | replay `023559` | CR yaw corr 0.704 vs BF 0.785; CR roll/pitch slope +6–7 % к BF; насыщение 5.8 % у обоих (на `≥1800` 41.9 % — газ пилота) |
| 3" CR vs BF (matched [0,23.8 с)) | replay `022537` | CR yaw corr 0.591 vs BF 0.662; rms yaw 63.9 vs 54.9; крэши 2 vs 1 |

По 5"/7" Racing насыщение в ручных логах также определяется газом пилота: у 7 Racing всего 9.1–25.9 %,
при `rc_t<1800` — 0.1–1.9 %, при `rc_t≥1800` — 49–65 %. Поэтому тюнинг направлен на yaw-динамику
(медленный yaw, отскок, хвост, дёрганье), а roll/pitch PID, rates, FF, D_MIN, TPA и iterm не менялись:
их step/sine/overflow-метрики и matched-окна replay уже согласованы с BF, а снижение saturation
подгонкой PID скрыло бы физический предел тяги.

## 2. Выбранные профили (было → стало)

Изменения применены **одинаково** в `src/fc_sitl/fc_parity.c` (`fc_parity_default_for_class`) и
`src/fc_sitl/bf_host/fc_parity_bf_defaults.h` (`bf_host_parity_default_for_class`); публичный ABI
`include/mt_api/` не менялся, поля профиля уже существовали (новый ADR не требуется; значения —
развитие ADR-040 в рамках T-191/T-195). `tune` (legacy) применяется тем же общим helper-ом к
выбранному классу; замена класса не оставляет утечек (round-trip тест).

| Класс | Параметр | Было | Стало | Обоснование (числа выше/ниже) |
|---|---|---:|---:|---|
| 5" baseline (freestyle, 5 Racing; default) | yaw P | 45 | **50** | компенсация момента от нового yaw D, сохранение tracking mean (2.126→2.138 из 2.164) |
| 5" | yaw D | 0 | **12** | ov 34.3→30.0 %, rms 0.0655→0.0498 (−24 %), post 0.986→0.917; r5 rms 0.0653→0.0383 (−41 %) |
| 5" | yaw LPF, Гц | 100 | **120** | меньше фазовой задержки P-терма yaw; settle 0.6: 1066→849 мс, `r5_step_yaw_0.4` 684→655 мс |
| 5" | rates / roll-pitch P/I/D/FF / D_MIN / TPA / iterm / gyro/D-term LPF | 7/67/0; 45/47/45, 80/84/20, 40/46/0, 120/125/120; 30/34/0; 65/1350; RP/15; 250/500, 75/150 | **без изменений** | step roll/pitch, sine, respawn и overflow не изменились (идентичные метрики); roll/pitch — канонические BF 4.5.1 |
| 3" cinewhoop | yaw P | 50 | **72** | ov 50.3→37.3 %, settle 0.4 1162→735 мс, rms 0.1354→0.0521; tracking mean 1.866→1.931 (want 1.969) |
| 3" | yaw I | 22 | **24** | устранить статическое отставание yaw без роста rms; high yaw 0.8 settle 1593→1123 мс (<1.5 с) |
| 3" | yaw D | 0 | **30** | демпфирование отскока; rms 3" 0.135→0.052; high yaw 1.0 settle 1687→1213 мс |
| 3" | yaw LPF, Гц | 100 | **150** | быстрее P-ответ yaw; step 0.4 rise 120→110 мс |
| 3" | rates / roll-pitch P/I/D/FF / D_MIN / TPA / iterm / dterm LPF | 7/60/0; 50/52, 82/86, 42/48, 125/130/125; 32/36/0; 60; RP/15; 80/160/160 | **без изменений** | saturation — физический предел тяги при `rc_t≥1800`; roll/pitch step и overflow без ухудшений |
| 7" long-range / Racing | yaw P | 48 | **70** | ov 44.3→28.2 %, settle 0.4 1126→695 мс; mean 1.753→1.813 (want 1.829) |
| 7" | yaw D | 0 | **30** | гашение отскока/хвоста; rms 0.1075→0.0339, post 0.996→0.740; high 0.6 settle 1182→787 мс |
| 7" | yaw LPF, Гц | 100 | **150** | быстрее yaw-ответ при большой инерции; full yaw 1.0 settle **1622→1122 мс ≤1.5 с** |
| 7" | yaw I / yaw FF / rates / roll-pitch PID/FF / D_MIN / TPA / iterm / gyro/D-term LPF | 25 / 130; 7/55/0; 50/52, 90/95, 45/50, 130/135/130; 35/40/0; 60; RP/15; 200/400, 70/140 | **без изменений** | yaw I/FF уже дают tracking mean 0.6–3.6 %; roll/pitch step 0.2 (settle 122 мс) и overflow не затронуты |

`presets/drone_*.json` не менялись: T-191 выбирает класс по диаметру пропеллера пресета, а
per-preset tune-полей в формате пресета нет; единый класс-профиль обеспечивает одинаковый тюнинг
5" freestyle и 5" Racing (и 7" long-range/7" Racing). Изменение 5" baseline меняет golden
`hover_fc`/`hover_bf` и CLI-фикстуру — перегенерировано по штатной процедуре (п. 5).

## 3. Проверка на parity-сценариях T-193/T-194/T-201…T-205

Новые сценарии в `tests/unit/test_flight_control_parity.c` (матрица 96→105 сценариев, fast 34→37):
`r7_yaw_high_1.0` (закрывает T-193-замер полного стика 7") и `r3_step_roll_0.2`,
`r3_step_pitch_0.2`, `r3_step_yaw_0.4`, `r3_yaw_high_0.8`, `r3_yaw_high_1.0`,
`r3_sine_roll_2.0_0.50`, `r3_lowthr_roll_full`, `r3_overflow_spike` (preset `drone_3_cinewhoop.json`).
Допуски компаратора не менялись.

| Сценарий | Метрика | До | После | Комментарий |
|---|---|---:|---:|---|
| `step_yaw_p_0.2` (5") | ov / settle / rms | 34.3 / 482 / 0.0181 | **30.0 / 478 / 0.0129** | yaw-отскок 5" |
| `step_yaw_p_0.4` (5") | ov / settle / rms / post | 34.3 / 825 / 0.0655 / 0.986 | **30.0 / 795 / 0.0498 / 0.917** | дёрганье/хвост 5" |
| `doublet_yaw` (5") | settle / rms / post | 824 / 0.0655 / 0.986 | **797 / 0.0498 / 0.918** | без раскачки |
| `yaw_high_p_0.6` (5") | ov / settle / rms | 31.2 / 1066 / 0.169 | **28.6 / 849 / 0.152** | высокий yaw |
| `yaw_limit_p_0.53` / `yaw_over_p_0.55` | ov / settle | 32.2/856, 31.3/857 | **28.3/842, 27.6/846** | порог 3.6 рад/с |
| `r5_step_yaw_0.4` | ov / settle / rms / post | 36.4 / 684 / 0.0653 / 0.739 | **32.2 / 655 / 0.0383 / 0.659** | 5 Racing |
| `r5_yaw_high_1.0` | rms / settle | 0.550 / 1046 | **0.490 / 1008** | mean 12.029 (want 11.694) |
| `r5_respawn5_yaw_0.2` | rms / mean | 0.0199 / 0.6526 | **0.0114 / 0.6556** | после 5 respawn |
| `r7_step_yaw_0.4` | ov / settle / rms / post | 44.3 / 1126 / 0.1075 / 0.996 | **28.2 / 695 / 0.0339 / 0.740** | 7" медленный yaw/отскок |
| `r7_yaw_high_0.6` | ov / settle / rms / post | 36.2 / 1182 / 0.1919 / 1.795 | **26.9 / 787 / 0.1086 / 1.260** | 7" |
| `r7_yaw_high_1.0` | settle / rms | 1622–1624 / — | **1122 / 0.1505** | mean 9.730 (want 9.599), ov 2.7 %; порог 1500 не менялся |
| `r7_respawn5_yaw_0.2` | rms / mean | 0.0300 / 0.5533 | **0.0082 / 0.5734** | после 5 respawn |
| `r3_step_yaw_0.4` | ov / settle / rms / post | 50.3 / 1162 / 0.1354 / 1.186 | **37.3 / 735 / 0.0521 / 0.890** | 3" |
| `r3_yaw_high_0.8` | settle / rms | **1593 (FAIL) / 0.671** | **1123 / 0.527** | первый прогон был >1.5 с |
| `r3_yaw_high_1.0` | settle / rms | **1687 (FAIL) / 0.660** | **1213 / 0.660** | mean 9.502 (want 10.472) |
| `r3_step_roll/pitch_0.2`, `r3_sine_roll_2.0_0.50`, `r3_lowthr_roll_full`, `r3_overflow_spike` | — | 29.1 %/205 мс; 2.786; 0.465; 507 | **без изменений** | контроль неизменности roll/pitch/lowthr/overflow |
| `step_roll/pitch_p_0.2`, `r5/r7_step_roll_0.2`, `r5/r7_sine_roll`, `overflow_spike` | — | — | **идентично baseline** | не затронуты тюнингом |

Итог компаратора CR↔BF: **fast cases=37 checks=509 n/a=0 LevelA_fails=0 LevelB_fails=0**;
**full cases=105 checks=1387 n/a=0 LevelA_fails=0 LevelB_fails=0**; self-test 23/0.

## 4. Проверка на 9 ручных BF-логах через replay BF→CR (T-200)

`scripts/replay_bf_log_in_cr.py` на пересобранном `mt_app.exe`: **9/9 сессий OK, `all_ok=true`**
(`output/build/261227-090551-main/windows-x64/replay_cr_t195_after/manifest.json`); все CR-логи
closed, RC/t_ms совпадают с BF-источником.

Сравнение в одинаковых окнах «до первого крэша» (BF и CR-before/CR-after):

| Сессия / пресет | Окно, мс | Крэши CR до→после (BF) | Yaw corr BF / CR до / CR после | Yaw slope BF / CR до / CR после | Другие метрики |
|---|---:|---|---|---|---|
| `022537` 3" | 23778 | **2→1 (1)** | 0.662 / 0.591 / **0.680** | 200.6 / 209.6 / **196.8** | rms roll 131.7→120.5 (BF 121.3), pitch 127.4→120.7 (BF 117.2), yaw 63.9→52.6 (BF 54.9); spread 0.193→0.177 (BF 0.162) |
| `022648` 3" | 24835 | 1→1 (0) | 0.817 / 0.830 / **0.837** | 348.0 / 394.0 / 392.6 | rms/spread стабильны (yaw 205.5→203.2) |
| `024036` 7 Racing | 8448 | **12→8 (2)** | 0.869 / 0.855 / **0.883** | 176.5 / 183.8 / 186.1 | roll/pitch/sat без изменений (sat 21.8 %) |
| `024202` 7 Racing | 8743 | **3→1 (1)** | 0.794 / 0.755 / **0.796** | 201.4 / 193.4 / 196.2 | sat 13.7→13.8 % (BF 14.3) |
| `024149` 7 Racing | 5854 | 1→1 (0) | 0.568 / 0.689 / **0.748** | 79.1 / 161.8 / 163.0 | sat 5.0→5.1 % (BF 5.4) |
| `023559` 5 Racing | 6955 | 1→2 (0) | 0.785 / 0.704 / **0.722** | 87.2 / 148.4 / 150.4 | roll/pitch slope 465/295 без изменений; sat 5.8 % как BF |
| `022213` 5 freestyle | 17998 | 3→5 (2) | 0.849 / 0.855 / **0.864** | 270.0 / 278.6 / 278.0 | fixed-окно rms/sat/spread почти идентичны BF |
| `023628` 5 freestyle | 12000 | 2→2 (2+) | 0.809 / 0.812 / **0.828** | 254.1 / 248.7 / 249.4 | стабильно |
| `022337` 7 long-range | 5177 | 17→32 (1) | 0.471 / 0.449 / **0.520** | 42.6 / 94.4 / 93.7 | fixed-окно rms/sat как BF; полный прогон хаотичен (F-1) |

Интерпретация без маскировки: в контролируемых parity-сценариях и в 3"/7 Racing replay
yaw-трекинг/устойчивость улучшились (3" `022537` совпал с BF по числу крэшей, 7 Racing `024202`
3→1 = BF 1, `024036` 12→8). При этом долгосрочное хаотическое расхождение F-1/T-201 сохранено:
в 7 long-range (`022337`) и 5 freestyle `022213` число крэшей даже выросло (17→32, 3→5), а в 5 Racing
`023559` — 1→2; это не устраняется тюнингом и не скрыто допусками. Насыщение/overflow в полных
сессиях после первого крэша определяются последующими падениями/respawn и остаются предметом T-196.

## 5. Изменённые файлы, golden и проверки

- Production: `src/fc_sitl/fc_parity.c`, `src/fc_sitl/bf_host/fc_parity_bf_defaults.h`.
- Тесты: `tests/unit/test_flight_control_parity.c` (`r3_*`, `r7_yaw_high_1.0`, preset 3 в
  `load_racing_preset`/`case_preset_id`/`run`), `tests/unit/test_fc_parity.c`,
  `tests/unit/test_fc_sitl_bf_smoke.c`, `tests/unit/test_flight_control_e2e.c` — обновлены
  ожидания per-class профиля.
- Golden/fixture (штатная процедура):
  - `hover_fc` (cleanroom, 480 000 тиков, `--hash-every 100`, двойная генерация replay байт-в-байт
    и 3 replay байт-в-байт): replay SHA-256 `1625cc676dd42c08788faa4f9d14d05761b8033f66cf2eaea194f5d2e443d371`,
    `replay_crc32=0x520e8509`, 4801 хеш, hashes SHA-256
    `7d40c07f3574ae92b14b6fedb619b87af3a4b2daadbd509ab0b616f307fa2792`, финальный хеш
    **`0x56ac7eec007055d9`** (прежний `0x8f92e73dee28b9e4`, первое расхождение — тик 5300).
  - `hover_bf` (betaflight, 480 000 тиков): replay SHA-256
    `b2a366a68e7063d1a9d544e044aafaf1a6a09f9a77615de48d4937a66e0ae240`,
    `replay_crc32=0xc95832a0`, 4801 хеш, hashes SHA-256
    `b13b85c17f24b706c1067bee1e9bd53cf70438af925f105ca80c8fbf3049f35bd`, финальный хеш
    **`0x913887f9db7a6996`** (прежний `0x4afa0bb431c05c31`, первое расхождение — тик 100).
  - `hover`/`step`/`free_fall`/`terminal`/`crash` не менялись.
  - `tests/fixtures/bf_configurator_e2e_transcript.hex` перегенерирована
    `build\windows-clangcl\test_fc_sitl_bf_msp.exe --emit tests\fixtures\bf_configurator_e2e_transcript.hex`;
    LF SHA-256 `3f1543bdf7318b48e49ce97214888f7cc294333cfcbccca7e1e6358fd5b8ec2a`;
    `test_fc_sitl_bf_msp` 215/0.
  - `docs/perf/mt_sim.md` дополнен секцией T-195.
- Без изменений: `include/mt_api/`, `presets/*.json`, `research/`, `docs/STATUS.md`,
  `docs/ORCHESTRATOR_LOG.md`, пользовательские `input_profile_custom.json`,
  `settings_calibration.json`, `settings_ui.json`.

Команды и результаты:

| Проверка | Команда | Результат |
|---|---|---|
| Сборка CR | `cmake --build build\windows-clangcl-cleanroom --parallel 6` | OK |
| Сборка BF | `cmake --build build\windows-clangcl --parallel 6` | OK |
| Unit parity CR/BF | `build\windows-clangcl-cleanroom\test_fc_parity.exe`, `build\windows-clangcl\test_fc_parity.exe` | `checks=128392 fails=0` оба |
| Flight control e2e CR/BF | `test_flight_control_e2e.exe` | `checks=226 fails=0` оба |
| FC SITL / BF smoke / MSP | `test_fc_sitl.exe`; `test_fc_sitl_bf_smoke.exe`; `test_fc_sitl_bf_msp.exe tests\fixtures\...hex` | 381/0; 234/0; 215/0 |
| Comparator CR↔BF fast | `python tests\tooling\compare_flight_parity.py --fast --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe` | `cases=37 checks_passed=509 n/a=0 LevelA_fails=0 LevelB_fails=0` |
| Comparator CR↔BF full | та же команда без `--fast` | `cases=105 checks_passed=1387 n/a=0 LevelA_fails=0 LevelB_fails=0` |
| Comparator self-test | `python tests\tooling\test_compare_flight_parity.py --script tests\tooling\compare_flight_parity.py` | `checks=23 fails=0` |
| Replay BF→CR | `python scripts\replay_bf_log_in_cr.py --cr-bin build\windows-clangcl-cleanroom\mt_app.exe --out output\build\261227-090551-main\windows-x64\replay_cr_t195_after --source-dir output\build\261227-090551-main\windows-x64\betaflight\output\logs` | 9/9 OK, `MANIFEST ... all_ok=True` |
| ctest cleanroom (релевантный набор) | `ctest --test-dir build\windows-clangcl-cleanroom -R "^(core_powertrain_unit|core_physics_unit|core_physics_refs|fc_sitl_unit|fc_parity_unit|flight_control_parity_fast|flight_control_parity|flight_control_parity_compare_selftest|flight_control_e2e|rc_center_throttle|app_fc_defaults|app_flight_log_unit|flight_log_e2e|flight_replay_e2e|preset_loader|headers_compile|mt_app_smoke)$" --output-on-failure` | 17/17 passed |
| ctest betaflight (релевантный набор) | аналогично для `build\windows-clangcl` + `fc_sitl_bf_smoke|fc_sitl_bf_msp|fc_sitl_bf_imu_noise` | 19/19 passed |
| det_* | `ctest ... -R "^det_"` для CR и BF | 6/6 и 6/6 passed |
| check_deps | `python scripts\check_deps.py --root . --modules modules.json` | OK (14 модулей, граф ацикличен; штатные WARN) |
| check_flags | `python scripts\check_flags.py --compile-commands ...` | OK (32 CR / 142 BF, clang-cl) |
| check_symbols | `python scripts\check_symbols.py --build-dir ... --platform windows` | OK (9 библиотек, 78172 инстр. CR; 10, 148578 BF) |
| py_compile | `python -m py_compile tests\tooling\compare_flight_parity.py tests\tooling\test_compare_flight_parity.py scripts\replay_bf_log_in_cr.py` | OK |
| check_mojibake | `python scripts\check_mojibake.py` | OK |
| diff check | `git diff --check -- <файлы T-195>` | чисто |

## 6. Остаточные ограничения / риски

- **Паритет CR↔BF на полёте не принят** (T-194/T-196): F-1 долгосрочное хаотическое расхождение
  после первого крэша сохраняется; в replay 7 long-range `022337` (17→32 крэша против 1 BF),
  5 freestyle `022213` (3→5 против 2) и 5 Racing `023559` (1→2 против 0) стало хуже, при этом
  3" `022537` (2→1) и 7 Racing `024036`/`024202` (12→8, 3→1) улучшились. Это не маскируется и
  остаётся задачей F-1/T-201 и финальной приёмки T-196.
- Ручные BF-логи записаны на T-191 baseline; новый профиль проверен на парных parity-сценариях CR↔BF
  (оба бинарника пересобраны) и на replay RC-входа, но не на новых ручных полётах BF — для T-196
  нужны свежие парные логи PO.
- 3" высокий yaw 0.8/1.0 всё ещё имеет остаточную rms 0.53/0.66 рад/с при settle <1.5 с
  (порог не ослаблялся); step yaw 0.4 overshoot 37.3 % — можно продолжить отдельным тюнингом,
  но текущие метрики впервые проходят порог 1.5 с для 3" и 7".
- Насыщение моторов в ручных логах 3" (80–85 % при `rc_t≥1800`) и Racing 5"/7" (42–65 %)
  определяется газом пилота/физическим пределом тяги, а не PID; снижение rates/PID ради цифры
  saturation не выполнялось.
- 7" long-range/racing в replay после первого крэша остаётся хаотичным; overflow/насыщение и
  просадка АКБ в длинных сессиях — предмет T-202/T-203/T-204/T-196, не этого тюнинга.
- Изменение 5" baseline (yaw P/D/LPF) изменило golden `hover_fc`/`hover_bf` и CLI-фикстуру;
  они перегенерированы штатно (двойная генерация + 3 replay байт-в-байт), детерминизм 6/6 PASS.

**Коммит/ветка:** `task/T-195-per-class-pid-tuning`, PR в `main` (не слит).
