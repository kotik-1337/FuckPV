# T-224 — прогон 5 существующих пресетов через универсальный алгоритм PID-тюнинга (T-251/T-223)

**Дата:** 2026-12-31
**Ветка:** `task/T-224-pid-tune`, база `main` `8415f69`
**Зона:** PID tuning / Dev-C / Dev-I / QA
**Статус:** выполнено в объёме имеющихся данных; **изменения PID/FF/фильтров/TPA/AG не подтверждены данными**
(вердикты `physically_limited` / `inconclusive` / `blocked`, ни один кейс не `PASS`; поиск не принял ни одного
изменения параметров). Профили и golden/MSP-фикстуры не менялись.

## 1. Краткий вывод

- Через `tools/pid_tune.py descriptor-from-preset` получены дескрипторы всех 5 пресетов: **уровень L2**,
  `plant` валиден. У 3" (`drone_3_cinewhoop`) автоматический флаг `frame_type:cinewhoop` → консервативный
  режим; у остальных `auto_flags=[]`.
- В основном workspace (read-only) найдены **11 BF 4.5.1 сессий** T-212 round5
  (`output/build/261228-192507-main/windows-x64/betaflight/output/logs`, commit `23e171907fda`):
  3" — 4, 5R — 4, 5F — 1, 7LR — 1, 7R — 1. Логи **не коммитились**; для запуска скопированы во временный
  каталог. Это ровно набор, зафиксированный в T-251 §6.3; других сырых BF-логов в репозитории нет.
- Прогон `analyze` (baseline + полный coordinate descent, seed `20261231`, `pid_algorithm_v2` /
  `pid_detectors_v2.1` / `pid_plant_v2.1` / `pid_offline_model_v2.1`) дал:

| Пресет | Сессий (valid / roles) | Вердикт (baseline / full) | P0…P5 | Поиск (evals / accepted / Δ) |
|---|---|---|---|---|
| 3" cinewhoop | 4 (train 1, val 1, holdout 2) | `physically_limited` / `physically_limited` | P0 ✓ P1 ✓ P2 ✗ P3 ✗ P4 ✗ P5 ✓ | 36 / 0 / `{}` |
| 5F freestyle | 1 (роли не назначены) | `blocked` / `blocked` | P0 ✗ P1 ✓ P2 ✗ P3 ✗ P4 ✗ P5 ✗ | 32* / 0 / `{}` |
| 5R racing | 4 (train 1, val 1, holdout 2) | `inconclusive` / `inconclusive` | P0 ✓ P1 ✓ P2 ✗ P3 ✗ P4 ✗ P5 ✗ | 0 / 0 / `{}` |
| 7LR longrange | 1 (роли не назначены) | `blocked` / `blocked` | P0 ✗ P1 ✓ P2 ✗ P3 ✗ P4 ✗ P5 ✗ | 32* / 0 / `{}` |
| 7R racing | 1 (роли не назначены) | `blocked` / `blocked` | P0 ✗ P1 ✓ P2 ✗ P3 ✗ P4 ✗ P5 ✗ | 32* / 0 / `{}` |

\* Для 5F/7LR/7R при одной сессии нет validation-роли, поэтому `_make_scenario` подставляет синтетический
протокол; 32 оценки поиска сделаны на **синтетическом сценарии**, а не на логах, и не являются приёмкой.

- **Ни один пресет не получил PASS**, ни один поиск не принял ни одного шага (`accepted_steps=[]`,
  `delta_parameters={}`). Поэтому **значения PID/FF/фильтров/TPA/AG не изменялись**: в текущей архитектуре
  профиль класса живёт в `src/fc_sitl/fc_parity.c` и зеркале `src/fc_sitl/bf_host/fc_parity_bf_defaults.h`
  (ADR-040, round4); `presets/drone_*.json` — платформенные `pt_drone`-пресеты и PID не содержат.
  `include/mt_api/*`, `research/`, `levels/`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, golden,
  MSP-фикстура, тесты и пользовательские JSON не менялись.
- **Хранилище T-218/T-219 (ADR-046) не реализовано** (`planned`): дескрипторы и baseline-профили положены
  в `docs/acceptance/T-224-pid-tuning/` как временные артефакты до T-218/T-219; это явная зависимость
  интеграционной части T-219/ADR-040.

## 2. Входы и воспроизводимость

### 2.1 Дескрипторы (CLI `descriptor-from-preset`)

Команда для каждого пресета:

```bash
python tools/pid_tune.py descriptor-from-preset \
  --preset presets/<drone>.json \
  --out docs/acceptance/T-224-pid-tuning/descriptors/<drone>.json --id <drone>
```

| Пресет | Уровень | auto_flags | SHA-256 дескриптора |
|---|---|---|---|
| `drone_3_cinewhoop` | L2 | `frame_type:cinewhoop` | `405d01bfeeb5ed9994012d2f91148b78a84779933805670add2d3e13965a71d7` |
| `drone_5_freestyle` | L2 | — | `85a92dd13d5fb3f3c40309e318f5272dbef725ac15bf936c4175024c1e0e1ec2` |
| `drone_5_racing` | L2 | — | `dee58f6421b2c215b8ae5ac2cb6a3532d14a8b0bb732af207b3f5ba811b4fd16` |
| `drone_7_longrange` | L2 | — | `13d6f2a986cbeea09ae8682c6b961ce4b05e5e517cde5122a7ee0549cffb26fe` |
| `drone_7_racing` | L2 | — | `35c52eb17e48b230201a5107d05a62756e5e005385d1b86255f87d9536ef6d89` |

### 2.2 Baseline-профили (θ0)

В `docs/acceptance/T-224-pid-tuning/profiles/<preset>.json` зафиксированы профили round4 из текущих
`fc_parity.c` / `fc_parity_bf_defaults.h` (только для воспроизводимости прогона; это не новое хранилище):
3" — P 45/48/74, I 60/64/14, D 64/70/60, FF 82/86/108, D_MIN 54/58/0, TPA 28 %, AG 36/36;
5F — P 36/38/58, I 66/70/16, D 50/56/54, FF 104/108/120, D_MIN 42/46/0, TPA 24 %, AG 60/60;
5R — P 34/36/56, I 62/66/14, D 56/62/58, FF 100/104/116, D_MIN 48/52/0, TPA 22 %, AG 55/55;
7LR — P 50/52/78, I 90/95/18, D 48/52/54, FF 130/135/136, D_MIN 37/42/0, TPA 32 %, AG 65/65;
7R — P 47/49/78, I 78/82/18, D 56/60/54, FF 108/112/136, D_MIN 42/46/0, TPA 20 %, AG 45/45.
Rates/фильтры/relax/sums/D-gain как в `fc_parity.c` (round4). SHA-256 профилей — в `summary.json`.

### 2.3 Доступные логи (read-only, не коммитились)

- Источник: основной workspace `C:\Users\Kot\Documents\MultiTool\FuckPV\output\build\261228-192507-main\windows-x64\betaflight\output\logs`
  (T-212 round5, commit `23e171907fda`, сборка `betaflight/mt_app.exe` `782F8040…`).
- 11 сессий, все `backend=betaflight`, `autotest=false`, `closed=true`, `limit_reached=false`, 1 кГц CSV + BBL
  Data version 2, `flight.bbl` и `flight.csv` присутствуют. Метаданные не содержат `role`, `profile_version`,
  `build_sha256`, `manifest.json` отсутствует; есть `git_commit=23e171907fda`.
- Роли назначены самим пайплайном детерминированно (по алфавиту id), без `meta.role`:

| Пресет | Сессии (роль пайплайна, длительность, SoC) |
|---|---|
| 3" | `123218` train (13,2 с, 0.920; 58 overflow-строк), `123233` validation (49,9 с, 0.544), `124746` holdout (65,6 с, 0.424), `124857` holdout (48,6 с, 0.682) |
| 5F | `123328` (80,0 с, 0.239) — 1 сессия |
| 5R | `123633` train (42,2 с, 0.507), `123716` validation (31,4 с, 0.038), `125202` holdout (34,7 с, 0.716), `125238` holdout (54,7 с, 0.101) |
| 7LR | `123456` (89,7 с, 0.796) — 1 сессия |
| 7R | `123753` (86,6 с, 0.110) — 1 сессия |

Метаданные и SHA-256 файлов сессий зафиксированы в `summary.json` (сами логи в репозиторий не добавлены).
Другие BF/autotest-логи в основном workspace из других сборок/дат (в т.ч. `261228-222628-main`,
`261228-233058-main`, `261229–261230-*`, `parity-t212-autotest-*`) **не смешивались** с baseline: у них
нет подтверждённых ролей/профиля/протокола и они не входят в зафиксированный T-251 набор из 11 сессий.

## 3. Фактические результаты

Артефакты: `docs/acceptance/T-224-pid-tuning/summary.json` и `reports/<preset>-{baseline,full}.{json,md}`.

### 3.1 3" cinewhoop (`drone_3_cinewhoop`)

- Вердикт: **`physically_limited`**; причины: `descriptor_conflict_unresolved`,
  `hard_constraints_failed`, `j_improvement_insufficient`, `physically_limited`.
- P0 PASS (L2, 4 валидные сессии, роли train/val/holdout); P1 PASS; P5 PASS (возмущения дескриптора
  `mass_plus15`, `resistance_plus50_kv_plus5`, `prop_plus5_c_rate_minus10` не дали hard-fail, J не вырос);
  P2/P3/P4 FAIL.
- Логи baseline (validation): step OS med 0 %, rebound 5,19 %, tracking RMS 1093,57 °/с,
  `top_sat_high_frac` 0,9466, I near limit 0,0, PID-sum near limit 0,01294, Ibat peak 92,92 А,
  sag p99 2,24 В, узкополосный пик PSD (max_peak_ratio 296,6). В holdout — 516 overflow-строк,
  `iterm_near_frac` 0,0148, `pidsum_near_frac` 0,0310.
- Конфликт дескриптора: `descriptor_conflict_sag` — измерено 2,49 В против прогноза 1,59572 В
  (ratio 1,560) → консервативный режим и запрет PASS. Плюс auto-флаг `frame_type:cinewhoop`.
- Hard-fail P2 (offline-модель baseline-профиля на validation-сценарии): `H2_iterm_near_limit`
  (0,1324 > 0,005) и `H3_pidsum_near_limit` (0,03267 > 0,001); на holdout — те же H2/H3.
- Поиск: 36 оценок, **0 принятых шагов**, `delta_parameters={}`, J 7,6 → 7,6.
  `physically_limited` выставлен при `top_sat_high_frac ≥ 0,80`, `authority_ratio=39,09 ≥ 1,0`
  и отсутствии улучшения J; это не PASS.

### 3.2 5R racing (`drone_5_racing`)

- Вердикт: **`inconclusive`**; причины: `descriptor_conflict_unresolved`, `hard_constraints_failed`,
  `holdout_low_sample`, `j_unavailable`, `model_log_mismatch`, `not_evaluated`.
- P0 PASS (L2, 4 сессии), P1 PASS; P2/P3/P4/P5 FAIL.
- Конфликт дескриптора: `descriptor_conflict_sag` — измерено 4,58 В против прогноза 1,15809 В
  (ratio 3,955) → консервативный режим.
- Логи baseline (validation): rebound 7,10 %, tracking RMS 1374,06 °/с, `top_sat_high_frac` 0,7817,
  PID-sum near limit 0,00736, Ibat peak 117,37 А, sag p99 4,58 В; в holdout Ibat peak 129,97 А
  (на пределе 130 А), sag 4,57 В.
- Offline-оценка кандидата недоступна (`H11_candidate_unavailable`): симулятор на validation-сценарии
  разгоняет гироскоп до 2937 °/с, что выше порога аномалии детектора (`0,8 × max_rate = 800 °/с`),
  поэтому все строки отбрасываются и чистых сегментов нет (`j_unavailable`, `evals=0`). На holdout
  hard-fail `H4_current_limit`: 210,03 А > 130 А (модельный пик).
- Поиск: 0 оценок, 0 принятых шагов, `delta_parameters={}`.

### 3.3 5F freestyle (`drone_5_freestyle`), 7LR (`drone_7_longrange`), 7R (`drone_7_racing`)

- У каждого по **1 валидной сессии** (5F `123328`, 7LR `123456`, 7R `123753`), недостаточно для P0:
  `valid_sessions<3`, `missing_role:train/validation/holdout`, `role_metrics_unavailable`;
  вердикт **`blocked`**, `model_log_mismatch: no_validation_metrics`.
- P0/P2/P3/P4/P5 FAIL, P1 PASS.
- Поиск выполнил по 32 оценки на синтетическом сценарии (validation-роль отсутствует), 0 принятых шагов,
  `delta_parameters={}`; hard-fail `H4_current_limit` в обоих плечах (модельный ток выше лимита
  дескриптора). Эти результаты — диагностика инструмента, не основание для изменения профилей.

## 4. Решение по изменениям профилей

**Значения PID/FF/фильтров/TPA/AG не изменены.** Основания:

1. Нет ни одного `PASS` по P0–P5; у 3" и 5R есть незакрытые конфликты дескриптора по просадке
   (`descriptor_conflict_sag`) и hard-fail H2/H3 (3") / H4 (5R); у 5F/7LR/7R нарушен P0 (1 сессия).
2. Ни один поиск не дал принятого шага (`accepted_steps=[]`, `delta_parameters={}`), то есть сам алгоритм
   не предложил подтверждённого изменения.
3. Нет свежих логов/ SITL-прогонов на кандидате (P0 требует их для приёмки); встроенный оценщик —
   детерминированная offline-модель (`evaluation_source=offline_model:pid_offline_model_v2.1`), а не
   Betaflight SITL/re-fly; для 5R она вообще не даёт чистых сегментов.
4. Логи — набор T-212 round5 (11 сессий), у 5F/7LR/7R по одной; роли/provenance неполные
   (`role`, `profile_version`, `build_sha256`, `manifest.json` отсутствуют).
5. 3" в консервативном режиме (`frame_type:cinewhoop`); в логах 3" сессия `123218` содержит 58
   overflow-строк и назначена пайплайном в train по алфавиту — ручные роли нужны в T-225.

**Архитектура и зависимость T-219/ADR-040.** `presets/drone_*.json` — `pt_drone` (платформа: масса,
моторы, пропы, батарея, ESC); PID/FF/TPA/AG/фильтров в них нет. В текущей архитектуре профиль класса
задаётся в `src/fc_sitl/fc_parity.c` и зеркалируется в `src/fc_sitl/bf_host/fc_parity_bf_defaults.h`
(ADR-040, round4). Модель хранения T-218 и интеграция T-219 (ADR-046) — `planned`; перенос дескрипторов/
профилей в выбранное хранилище и UI/Configurator остаётся зависимостью T-218/T-219. Дескрипторы в
`docs/acceptance/T-224-pid-tuning/descriptors/` — временные артефакты для T-225 до решения T-218.

## 5. Проверки и гейты (фактические прогоны 2026-12-31)

| Проверка | Результат |
|---|---|
| `python tools/pid_tune.py descriptor-from-preset ...` × 5 | PASS, все `level=L2` |
| `analyze` baseline (`--max-evals 0`) × 5 | выполнено; вердикты 3" `physically_limited`, 5R `inconclusive`, 5F/7LR/7R `blocked` |
| `analyze` full (coordinate descent) × 5 | выполнено; 3" 36 оценок / 5R 0 / 5F,7LR,7R по 32 (синт.); везде `accepted_steps=[]`, Δ `{}` |
| Детерминизм: `analyze` 3" `--max-evals 0` дважды, `PYTHONHASHSEED=1` и `987` | SHA-256 JSON совпал: `3057d6d3b10d1bd68a13bea409eba69908765eb86dbb779cfdb8c1fbb7c5b75a` |
| `python tests/tooling/test_pid_tuning.py --repo-root . --tool tools/pid_tune.py --workdir <tmp>` | PASS: `PID_TUNING_TEST checks=145 fails=0` (51,4 с) |
| Сборка `windows-headless-nosdl` (clang-cl 23.1.3 + Betaflight 4.5.1, патч-сет 0001–0043) | OK (171 шаг) |
| `ctest` релевантные 11 тестов: `fc_parity_unit`, `t212_parity`, `app_fc_defaults`, `flight_control_e2e`, `flight_control_parity_fast`, `flight_control_parity`, `fc_sitl_bf_msp`, `powertrain_current_limit_unit`, `replay_v1_v2`, `det_hover_bf`, `pid_tuning_test` | **11/11 PASS** (53,4 с; `flight_control_parity` 30,2 с, `flight_control_parity_fast` 10,3 с, `flight_control_e2e` 2,2 с, `fc_sitl_bf_msp` 0,17 с, `det_hover_bf` 1,97 с, `pid_tuning_test` 51,0 с) |
| `python scripts/check_deps.py --root . --modules modules.json` | OK (13 модулей, граф ацикличен; WARN `audio_synth`/`platform_fs` — существующие) |
| `python scripts/check_flags.py --compile-commands build/windows-headless-nosdl/compile_commands.json` | OK (143 детерминированных файла, clang-cl) |
| `python scripts/check_symbols.py --build-dir build/windows-headless-nosdl --platform windows` | OK (6 библиотек, 110453 инструкции) |
| `python scripts/check_mojibake.py --root .` | OK (888 файлов, 149 бинарных пропущено) |
| `git diff --check` | OK |

Golden `hover_bf`, MSP-фикстура, unit/golden/MSP-тесты **не изменялись** (нет изменений профиля/кода):
`det_hover_bf` и `fc_sitl_bf_msp` прошли на текущих файлах. `include/mt_api/*`, `research/`, `levels/`,
`docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md` не затронуты.

## 6. Ограничения и что остаётся T-225 / PO

- **Блокер T-224 → PASS:** для всех 5 пресетов не хватает данных, требуемых P0–P5:
  5F/7LR/7R — по одной сессии (нужно ≥3, лучше 4–5), у 3"/5R — конфликты дескриптора по просадке и
  hard-fail; нет свежих логов/SITL-прогонов на кандидате. Полный запрос логов — в
  `docs/acceptance/T-224-pid-tuning/t225-log-request.md`.
- **Оценщик:** встроенный offline-оценщик — суррогатная модель по дескриптору
  (`pid_offline_model_v2.1`), не BF SITL; для 5R он даёт `no_clean_segments` из-за пиков гироскопа выше
  800 °/с на агрессивном validation-сценарии. Для принятия коэффициентов нужен реальный прогон
  BF 4.5.1 (SITL/re-fly) или доработка оценщика отдельной задачей T-223 (в T-224 не менялась).
- **Роли/провенанс:** в логах нет `role`, `profile_version`, `build_sha256`, `manifest.json`;
  пайплайн назначил роли по алфавиту (123218 с overflow попал в train). В T-225 метаданные должны быть
  заполнены оператором явно.
- **Дескрипторы:** L2 получены из пресетов; у 3" `frame_type:cinewhoop` автоматически включает
  консервативный режим; конфликт `descriptor_sag` (3" 1,56×, 5R 3,95×) требует калибровки/пробинга
  или консервативного решения PO.
- **T-218/T-219/ADR-046:** хранилище PID/ре rates/фильтров не реализовано; обновление
  `fc_parity.c`/`fc_parity_bf_defaults.h` и golden/фикстур не выполнялось, так как изменения не
  подтверждены и хранилище T-219 остаётся зависимостью. При появлении подтверждённого кандидата
  правка профилей/зеркал/golden/MSP-фикстуры — отдельная задача по ADR-040 после свежих логов T-225.
- **T-225:** провести реальные полёты PO на свежих логах по протоколу (≥3 сессии на дрон,
  train/validation/holdout, свежая батарея SoC ≥0.85, полный провенанс), прогнать `pid_tune.py analyze`
  на новых логах и на unseen/garage-конфигурациях, оформить `docs/acceptance/T-225-pid-final.md`;
  при регрессе — возврат в T-224.

## 7. Артефакты

- `docs/acceptance/T-224-pid-tuning/summary.json` — сводка прогонов, SHA дескрипторов/профилей/логов,
  вердикты, критерии, метрики, поиск, гейты.
- `docs/acceptance/T-224-pid-tuning/descriptors/drone_*.json` — дескрипторы `drone_descriptor_v1` (L2),
  сгенерированы `descriptor-from-preset` (временное место до T-218/T-219).
- `docs/acceptance/T-224-pid-tuning/profiles/drone_*.json` — baseline-профили round4 (θ0) для
  воспроизводимости.
- `docs/acceptance/T-224-pid-tuning/reports/<preset>-{baseline,full}.{json,md}` — полные отчёты
  `pid_algorithm_v2` (JSON + Markdown).
- `docs/acceptance/T-224-pid-tuning/t225-log-request.md` — запрос логов/протокол для T-225.
- `docs/handoff/pid_tuning.md` — обновлён раздел T-224.
- `docs/perf/pid_tuning.md` — добавлены замеры времени прогонов на 11 BF-сессиях.
