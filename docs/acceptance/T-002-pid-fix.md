# T-002-pid-fix — внедрение кандидатов T-008 в полётные профили и возврат порога 5R yaw (A-001)

**Дата:** 2027-01-02  
**Задача:** T-002-pid-fix (локальный ID ветки `pid-fix`), ветка `task/T-002-pid-fix-profiles`, worktree `C:\Temp\fpv-wt-pid-T002`  
**База:** `pid-fix` = `2a3fc81` (worktree создан от `e8c706c`; docs-коммит `2a3fc81` подтянут fast-forward), PR в `pid-fix`  
**Модель/класс:** DeepSeek v4.1 Flash, T2, reasoning high

**Итог:** принятые кандидаты T-008 внедрены в `fc_parity.c`, `fc_parity_bf_defaults.h` и `presets/control/drone_*.json` для 3", 5F, 5R и 7LR; 7R оставлен baseline без изменений. Порог `r5_step_yaw_0.4` в `test_flight_control_parity` возвращён с 650 мс к 560 мс и реально проходит: settle 544.1 мс (5R yaw P 56→60, I 14→16). Дополнительно выявлено и исправлено расхождение с принятым 5F-кандидатом по yaw I (14→16) из-за e2e-гейта `flight_control_e2e` (`post_max < 0.25`). Golden `hover_bf`, replay и MSP-фикстура перегенерированы по ADR-040; полные доступные гейты зелёные (99/99 `ctest -LE slow`, 3/3 `ctest -L slow`, check-скрипты OK).

**Ограничения:** полного PASS T-008 с нулём hard-fail нет (унаследованные baseline `H2_iterm_near_limit` и `H3_pidsum_near_limit`); пороги не ослаблялись. 7R — допустимого кандидата нет (84 конфигурации / 226 прогонов pass 4–6; блокеры H1/H2/H3/H8/H9), baseline сохранён. Сырые SITL-логи и build-каталоги не коммитятся; `include/mt_api/*`, `research/`, `levels/`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, `main`/`pid-fix`, `presets/drone_*.json` не менялись.

---

## 1. Baseline → применённые значения

Значения сверены с `presets/control/drone_*.json`, `src/fc_sitl/fc_parity.c` и `src/fc_sitl/bf_host/fc_parity_bf_defaults.h` (и с `docs/acceptance/T-008-pid-fix/candidates/*.json`).

| Дрон | Параметр | Baseline | T-008 candidate | Применено | Примечание |
|---|---|---:|---:|---:|---|
| drone_3_cinewhoop | `tpa_rate_pct` | 28 | 30 | **30** | `tpa_up2_dterm_down7p5` |
| drone_3_cinewhoop | `dterm_lpf_max_hz` | 150 | 139 | **139** | `dterm_lpf1_max_hz` |
| drone_5_freestyle | `pid_i[0]` | 66 | 56 | **56** | `i_down15_tpa_up1` |
| drone_5_freestyle | `pid_i[1]` | 70 | 60 | **60** | |
| drone_5_freestyle | `pid_i[2]` | 16 | 14 | **16** | отклонение: yaw I оставлен 16 из-за e2e-гейта (см. §3) |
| drone_5_freestyle | `tpa_rate_pct` | 24 | 25 | **25** | |
| drone_5_racing | `tpa_rate_pct` | 22 | 24 | **24** | `tpa_up2_dterm_down10` |
| drone_5_racing | `dterm_lpf_max_hz` | 150 | 135 | **135** | |
| drone_5_racing | `pid_p[2]` (yaw) | 56 | 56 | **60** | A-001: 5R yaw-тюн (см. §2) |
| drone_5_racing | `pid_i[2]` (yaw) | 14 | 14 | **16** | A-001: 5R yaw-тюн (см. §2) |
| drone_7_longrange | `pid_i[0]` | 90 | 89 | **89** | `i_down1` |
| drone_7_longrange | `pid_i[1]` | 95 | 94 | **94** | |
| drone_7_longrange | `pid_i[2]` | 18 | 17 | **17** | |
| drone_7_racing | все поля | baseline | baseline | **без изменений** | T-008: допустимого кандидата нет; `status: unconfirmed/no acceptable` |

**7R:** явно зафиксировано в overrides `FC_DRONE_CLASS_7IN_RACING` `p.pid_i[2] = 18.0f`, чтобы 7R не унаследовал 7LR `i_down1` (yaw I 17→18 не применять). Итог 7R: P 47/49/78, I 78/82/18, D 56/60/54, D_MIN 42/46/0, FF 108/112/136, TPA 20%, yaw LPF 170, фильтры 200/400/400 и 70/140/140 — как в baseline. В `presets/control/drone_7_racing.json` изменений нет.

## 2. A-001: возврат порога 560 мс и 5R yaw

### 2.1 Что было

До изменений (baseline `round4`, 5R: P56/I14/D58/FF116, yaw LPF 160):
`r5_step_yaw_0.4` — want +2.2480, mean +2.2743, rms 0.0360, overshoot 18.5%, post 0.7625, **settle 592.6 мс** (T-004; локальный прогон 592.6 мс). После внедрения только T-008-дельт 5R (TPA 22→24, dterm LPF 150→135) settle остался 592.5 мс (ov 18.5%, rms 0.0361, post 0.7623) — одних дельт T-008 недостаточно.

В `tests/unit/test_flight_control_parity.c` порог `r5_step_yaw_0.4` возвращён к `<= 560.0f`; подбор yaw-параметров 5R выполнялся по реальному BF SITL-прогону теста (`test_flight_control_parity.exe --filter r5_step_yaw_0.4`, затем `--filter r5_` и полный прогон).

### 2.2 Подбор 5R yaw (baseline 5R: P56/I14/D58/FF116; после T-008: TPA 24, dterm 135)

| Вариант 5R yaw | settle, мс | overshoot, % | rms | post | r5_yaw_high_1.0 settle, мс | Вывод |
|---|---:|---:|---:|---:|---:|---|
| baseline (P56 I14) | 592.5 | 18.5 | 0.0361 | 0.7623 | 734.3 | FAIL (>560) |
| I15 | 568.2 | 20.5 | 0.0329 | 0.7478 | — | FAIL (>560) |
| I16 | 546.8 | 22.5 | 0.0296 | 0.7342 | 864.0 | PASS; малый запас, high-yaw settle вырос |
| I17 | 528.8 | 24.5 | 0.0258 | 0.7220 | 883.1 | PASS; overshoot близок к 26%, high-yaw settle вырос |
| D62/D66/D70 | 599.5/605.9/611.8 | 18.3/18.1/18.0 | 0.0384/0.0408/0.0434 | — | — | ухудшение settle |
| P60 (I14) | 591.8 | 16.9 | 0.0297 | 0.7010 | — | недостаточно |
| I16 + P60 | **544.1** | **20.7** | **0.0234** | **0.6695** | **685.8** | выбран |
| I17 + P60 | 524.6 | 22.5 | 0.0199 | 0.6567 | 643.0 | PASS, но больше отклонение |
| FF112/FF120/FF124/FF128 | 592–592 | ~18.4–18.5 | — | — | — | нет значимого эффекта |
| yaw LPF 120/140/180/200 | 592.5 | 18.5 | — | — | — | эффекта в BF-прогоне не дал |

**Принято:** 5R yaw **P 56→60, I 14→16** (D58/FF116/`yaw_lpf_hz` 160 без изменений). Обоснование: минимальная пара yaw-параметров, которая одновременно (а) укладывает `r5_step_yaw_0.4` в возвращённый порог 560 мс с запасом 15.9 мс, (б) снижает overshoot до 20.7% (лимит 26%) и rms до 0.0234 (было 0.0361), (в) улучшает `r5_yaw_high_1.0` settle до 685.8 мс (было 734.3 мс) при сохранении слежения/устойчивости. Все 9 кейсов `r5_*` — 70 проверок, 0 fail; полный `flight_control_parity` — 105 кейсов / 492 проверки, 0 fail.

Итоговые метрики (полный прогон, `betaflight`):
- `r5_step_yaw_0.4`: want +2.2480, mean +2.2627, rms 0.0234, overshoot 20.7%, rise 103.38 мс, post 0.6695, **settle 544.1 мс**, OK.
- `r5_yaw_high_1.0`: want +12.2173, mean +12.5497, rms 0.4488, overshoot 9.6%, post 6.6515, **settle 685.8 мс**, OK.

## 3. Отклонение 5F: yaw I 16 вместо 14 (e2e-гейт)

При применении T-008 5F `pid_i` [66,70,16]→[56,60,14] и TPA 24→25 тест `flight_control_e2e` (226 проверок, default 5in) дал 2 FAIL на yaw ±1.00:
`post_max = 0.3006` при пороге `< 0.25` (baseline проходил; при yaw I=14 остаточное покачивание после release растёт).
Перебор (только yaw I=14, чистовой прогон `test_flight_control_e2e`): D50/52/58/62 — post 0.2914–0.3196; P60/62/64 — 0.2977–0.2995; FF112/128 — 0.3005–0.3007; yaw LPF 120/140/180/200 — 0.2980–0.3022; все остаются > 0.25. При yaw I=16 (roll/pitch I 56/60, TPA 25) `post_max=0.2357 < 0.25`, 226/0 PASS; при I=18 — 0.1545, но это большее отклонение от T-008.

**Принято:** 5F `pid_i = [56, 60, 16]` (roll/pitch −15% по T-008; yaw I сохранён 16), `tpa_rate_pct = 25`. Это единственное отличие от T-008 candidate `[56,60,14]`; T-008 SITL-оценка для 5F была получена на `[56,60,14]`, поэтому в отчёте зафиксировано как отклонение, а не как скрытая подмена. Итог: `flight_control_e2e` 226/0.

## 4. Изменённые файлы и зеркала

**Профили (синхронизированы поле-в-поле):**
- `src/fc_sitl/fc_parity.c` — default 5in (5F), 3in, 5inR, 7in (7LR) + явный yaw I 18 в 7inR override.
- `src/fc_sitl/bf_host/fc_parity_bf_defaults.h` — те же значения для Betaflight-бэкенда (включая приватные override 5R/7R).
- `presets/control/drone_3_cinewhoop.json` — `tpa_rate_pct` 30, `dterm_lpf_max_hz` 139.
- `presets/control/drone_5_freestyle.json` — `pid.i` [56,60,16], `tpa_rate_pct` 25.
- `presets/control/drone_5_racing.json` — `pid.p` [34,36,60], `pid.i` [62,66,16], `tpa_rate_pct` 24, `dterm_lpf_max_hz` 135.
- `presets/control/drone_7_longrange.json` — `pid.i` [89,94,17].
- `presets/control/drone_7_racing.json` — без изменений.
- Embedded-копия `drone_control_shipped_data.c/.h` генерируется CMake из `presets/control/*.json` в build-каталог и не коммитится; `presets/drone_*.json` (дескрипторы платформы) не менялись.

**Тесты:**
- `tests/unit/test_fc_parity.c` — ожидания T-008 + A-001 (5F, 3in, 5R, 7LR, 7R; синхронизация CR↔BF); `3in` legacy tune x0.5 dterm max 139→69.5.
- `tests/unit/test_fc_sitl_bf_smoke.c` — PG round-trip новых значений (включая 7in I 89/94/17 и 7inR/5inR).
- `tests/unit/test_flight_control_e2e.c` — ожидания 5in/3in/7in и различие классов (3in/5in по I roll).
- `tests/unit/test_flight_control_parity.c` — порог `r5_step_yaw_0.4` возвращён к 560 мс (`T-002 r5 yaw settle <= 560 ms`).
- `tests/tooling/test_mt_app.py` — ожидаемый `bf_pid` 5F: `36/56/50` (было `36/66/50`).

## 5. Golden / replay / MSP-фикстуры (ADR-040)

Профиль 5F (default 5in) изменился (I roll/pitch 66/70→56/60, TPA 25; yaw I остался 16), поэтому `hover_bf` и MSP-транскрипт Configurator'а закономерно изменились; остальные golden (`hover`, `step`, `terminal`, `crash`, `free_fall`) не менялись и проходят.

**`tests/replays/hover_bf.mtreplay` + `tests/determinism/golden/hover_bf.hashes`:**
- Причина: изменение профиля 5in (5F) меняет состояние FC с тика 4100; старое первое расхождение ctest было на тике 4100.
- Процедура: две независимые генерации replay — байт-в-байт (SHA-256 `E027B676C4AE7F25B71329A398C64D1F258F7AEFD51BCB16F35A0A24BA99195D`, 38 528 Б, final `0xa5c2d82a9f9f8518`); три replay-прогона — бит-в-бит, SHA-256 golden `4E6C7EFB7EE226681882F6B8CFC08C881CA627C0D08B413CBDE88364C0834F41` (4801 хеш, 123 884 Б LF, `platform=windows-gcc-local`, `replay_crc32=0xe7b28a59`). Финальный хеш: было `0xc7e1ac953d75071a` → стало **`0xa5c2d82a9f9f8518`**.
- Проверка: `python scripts/run_determinism.py --sim <mt_sim> --replay tests/replays/hover_bf.mtreplay --golden tests/determinism/golden/hover_bf.hashes --workdir <tmp> --platform windows-gcc-local --scenario hover_bf` → `determinism hover_bf: OK (4801 hashes)`; ctest `det_hover_bf` PASS.
- Команды генерации: `mt_sim --headless --gen-replay <tmp>/hover_bf_a|b.mtreplay --scenario hover_bf --ticks 480000 --hash-every 100` (×2); `mt_sim --headless --replay <replay> --out <tmp>/hover_bf_h1..3.hashes --platform windows-gcc-local --scenario hover_bf` (×3).

**`tests/fixtures/bf_configurator_e2e_transcript.hex`:**
- Причина: `diff all` содержит изменённые `set i_pitch = 60` (было 70), `set i_roll = 56` (было 66), `set tpa_rate = 25` (было 24). Иных отличий в транскрипте нет (проверено diff после нормализации CRLF).
- Перегенерировано: `test_fc_sitl_bf_msp.exe --emit <tmp>/transcript_emit.hex`; `diff all` 2073 Б, транскрипт 3121 Б; LF-файл 6651 Б, SHA-256 `4C81F8F730482E52B97434A4AC60F5A6310C51E897978E888A10745C9B1EEFAE`; `fc_sitl_bf_msp` 234/0, повторная `--emit`-эмиссия совпадает после нормализации CRLF.

## 6. Проверки (реальные команды и результаты)

Окружение: Windows x64, LLVM/clang-cl 23.1.3 + `lld-link` + Ninja, MSVC vcvars64, headless-сборка вне git: `C:\Users\Kot\AppData\Local\Temp\gigatool\t002-build` (`MT_FC_BACKEND=betaflight`, `MT_HEADLESS=ON`, `MT_ENABLE_SDL=OFF`, `MT_ENABLE_VIEWER=OFF`, `MT_ENABLE_WASM=OFF`, `MT_BUILD_TESTS=ON`, `MT_WERROR=ON`, `CMAKE_C_FLAGS=/D_CRT_SECURE_NO_WARNINGS`, Release `-O2 -DNDEBUG`).

| Проверка | Результат |
|---|---|
| CMake configure + build (407 целей) | OK |
| `ctest --test-dir <build> -LE slow -j 4 --output-on-failure` | **99/99 PASS**, `mt_app_gl_smoke` SKIP (246.53 с) |
| `ctest --test-dir <build> -L slow -j 2 --output-on-failure` | **3/3 PASS**: `level_bando_test`, `level_race_ring_test_slow`, `flight_control_parity` (76.94 с) |
| `test_flight_control_parity.exe` (full, прямой прогон) | cases=105, checks=492, fails=0; `r5_step_yaw_0.4` settle 544.1 мс OK |
| `test_flight_control_parity.exe --fast` | cases=37, checks=189, fails=0 |
| `test_fc_parity.exe` (`fc_parity_unit`) | checks=128504, fails=0 |
| `test_fc_sitl_bf_smoke.exe` | checks=236, fails=0 |
| `test_fc_sitl_bf_msp.exe <fixture>` | checks=234, fails=0 |
| `test_fc_sitl_bf_osd_bb.exe` | checks=305, fails=0 |
| `test_flight_control_e2e.exe` | checks=226, fails=0 |
| `test_app_fc_defaults.exe` | checks=39, fails=0 |
| `test_app_drone_control.exe presets` (`app_drone_control_unit`) | PASS checks=149 |
| `det_hover_bf` / `run_determinism.py --scenario hover_bf` | PASS / `OK (4801 hashes)` |
| `python scripts/check_deps.py --root . --modules modules.json` | OK (13 модулей, граф ацикличен; WARN `platform_fs` путь `src/platform/fs` отсутствует — пропущен) |
| `python scripts/check_flags.py --compile-commands <build>/compile_commands.json` | OK (144 детерминированных файла, clang-cl) |
| `python scripts/check_symbols.py --build-dir <build> --platform windows` | OK (10 библиотек, 154365 инструкций) |
| `python scripts/check_mojibake.py --root .` | OK (1070 файлов, 175 бинарных пропущено) |
| `git diff --check` | OK (rc=0) |

Примечание: `check_flags.py` в текущей версии не принимает `--platform` (аргумент `--platform windows` отклонён usage), поэтому использован фактический интерфейс `--compile-commands ...` (144 файла, все clang-cl).

## 7. Ограничения и открытые вопросы

- **T-008 PASS с нулём hard-fail не достигнут:** у baseline остаются унаследованные `H2_iterm_near_limit` (3" axes; 5F axes+acro; 5R axes+acro; 7LR axes+acro; 7R acro clean) и `H3_pidsum_near_limit` (7R clean 1060); пороги и `delta_improve`/`holdout_j_factor` не ослаблялись, `acceptable=True` означает отсутствие новых/выросших hard-fail.
- **5F:** принятое отклонение от T-008 candidate — yaw I 16 вместо 14 (см. §3), вызвано жёстким e2e-гейтом `flight_control_e2e`; roll/pitch I 56/60 и TPA 25 соответствуют T-008. SITL-метрики T-008 для 5F были сняты на `[56,60,14]` — при необходимости повторной оценки SITL учитывать yaw I 16.
- **5R:** A-001 потребовал дополнительного изменения yaw P 56→60 и I 14→16 поверх T-008 TPA/dterm; метрики подтверждены parity-тестом (BF SITL), но SITL-оценка T-008 для 5R была на P56/I14. T-008 hard-fail (H2 axes/acro) остаётся унаследованным.
- **7R:** baseline без изменений; допустимого кандидата в T-008 нет. Явно закреплено `pid_i[2]=18` в 7R override, чтобы не унаследовать 7LR `i_down1`.
- **Golden/фикстуры:** `hover_bf`/MSP-фикстура перегенерированы на Windows (`platform=windows-gcc-local`); кросс-проверка Linux CI — за CI. Сырые SITL-логи и build-каталоги не коммитятся.
- **Гейты:** полный `ctest -LE slow` и `ctest -L slow` пройдены локально; CI в GitHub/Gitverse не запускался (по процессу — после слияния волны/PR).

## 8. Артефакты

- Отчёт: `docs/acceptance/T-002-pid-fix.md`.
- Handoff/perf: `docs/handoff/fc_sitl.md`, `docs/perf/fc_sitl.md` (разделы T-002-pid-fix).
- Golden/fixture: `tests/replays/hover_bf.mtreplay`, `tests/determinism/golden/hover_bf.hashes`, `tests/fixtures/bf_configurator_e2e_transcript.hex`.
- Ветка/PR: `task/T-002-pid-fix-profiles` → PR в `pid-fix` с заголовком `[T-002-pid-fix] ...` (не сливать).
