# handoff: pid_tuning — T-223 универсальный offline-пайплайн PID-тюнинга (algorithm v2, T-251)

**Задача:** T-223 — реализация offline-пайплайна/инструмента PID-тюнинга по универсальному
алгоритму T-251 v2 (вход — произвольный `drone_descriptor_v1` + логи/телеметрия BF 4.5.1;
классовые пороги/таблицы для 3"/5F/5R/7LR/7R запрещены как алгоритмические константы).
**Ветка:** `task/T-223-pid-pipeline`, база `main` `69c5631`.
**Зона:** PID tooling / Dev-H / Dev-C / Dev-D / QA.
**Статус:** реализация и тесты готовы; PR открыт (не слит).

## Что сделано

- **Пакет `tools/pid_tuning/` (Python stdlib only, без новых зависимостей/бинарников):**
  - `config.py` — версии алгоритма/детекторов/модели растений/оценщика, единый
    `DEFAULT_CONFIG` (детекторы, constraint-профиль, веса `J`, `x_min`, бюджет поиска,
    `SEARCH_PARAMS` с относительными шагами/границами и BF CLI clamps). Все параметры —
    версионированные параметры алгоритма, без классовых констант.
  - `descriptor.py` — валидация/загрузка `drone_descriptor_v1`, уровни полноты L0/L1/L2,
    авто-флаги `unvalidated_regime` (`frame_type`, `duct`, `motor_count != 4`, неизвестная
    химия, экстремальные prop/cells), мост `presets/drone_*.json` (pt_drone v2) →
    `drone_descriptor_v1`; `class`/`name` — только метки отчёта.
  - `logio.py` — единый загрузчик сессий: BBL через существующий парсер
    `scripts/compare_flight_log_bb.py` (Data version 2, multi-block) + CSV приложения
    (t_ms/RC/gyro rad/s FRD/motors/status/vbat/ibat/soc/events) + meta.json/manifest.json,
    нормализация единиц и ресемплинг BBL-каналов на CSV-сетку; явные warnings о
    недостающих каналах.
  - `metrics.py` — сегментация (armed/clean, окна crash/respawn/restart, overflow status
    `0x80`, аномальные эпизоды, edge-trim), проверка знака gyro↔setpoint; step/release/
    rebound события (overshoot, t90, settle 15%/5%, latency, zero crossings), bootstrap CI
    95% (детерминированный splitmix64); tracking error; насыщение моторов (top/bottom,
    high-throttle); доля near-limit `|I|` и PID-sum (settled-окна вне событий); ток/просадка/
    `cell_v_min`; Welch PSD (Hann, 50% overlap, свой radix-2 FFT), полосы долями Nyquist,
    собственный noise floor, поиск узкополосных пиков; `hf_d2` RMS; `combine_metrics` и
    `metric_summary` (плоские ключи для `J`/ограничений).
  - `plant.py` — физический профиль из дескриптора: масса, TWR/T_max (измеренная тяга,
    модель ct/cp/R/KV или L1 fallback с широким CI), инерция (дескриптор или оценка),
    `alpha_max` roll/pitch/yaw (плечи/момент винтов), лимиты тока (ESC на мотор × N,
    батарея cont/burst, явный override), пакетное сопротивление `(S/P)*r_cell + r_harness`
    (как в `pt_battery.c`), модель просадки, `f_nyq`/`f_loop`; кросс-проверка с логами и
    `descriptor_conflict*` → консервативный режим.
  - `evaluator.py` — детерминированная offline-модель rate-loop по физике дескриптора
    (BF-like P/I/D/FF масштабы, TPA, фильтры PT1, actuator lag, ограничение authority по
    throttle/headroom, 4-motor mixer для насыщения, ток/просадка, шум splitmix64);
    сценарий из сохранённых setpoint/throttle трасс или детерминированный протокол
    `synthetic_protocol`; `EVALUATORS` — точка подключения внешнего оценщика (SITL/re-fly).
  - `pipeline.py` — `run_analysis` (L0→blocked; P0 data/provenance; baseline train/
    validation/holdout; дефициты; порядок семейств от дефицитов; coordinate descent с
    line-search продолжением в границах бюджета ≤40 оценок; hard constraints H1–H12;
    `J` по нормализованным метрикам + λ·отклонение параметров; holdout; обобщение на
    детерминированных возмущениях дескриптора; критерии P0–P5, P6=pending T-224; вердикт
    PASS/inconclusive/blocked/physically_limited; канонический детерминированный JSON с
    `report_sha256`; Markdown-отчёт; `run_ab` для A/B).
  - `synth.py` — детерминированные **синтетические** BF 4.5.1 сессии (meta+BBL+CSV+manifest,
    явно `synthetic=true`), дескрипторы L1/L2/garage и тестовые профили; реальные BF-логи
    не выдумываются и в репозиторий не добавляются.
- **CLI `tools/pid_tune.py`:** `analyze`, `ab`, `metrics`, `descriptor-from-preset`;
  коды возврата 0/1/2/3; поддержка `--input <drone_dir>` или `--descriptor/--sessions/--profile`;
  `--algorithm-version v2` (иное → exit 2).
- **Тест `tests/tooling/test_pid_tuning.py`** (ctest `pid_tuning_test` в `CMakeLists.txt`):
  145 проверок — дескрипторы L0/L1/L2, 5 исходных пресетов как тестовые кейсы (tinywhoop 75 мм,
  T-007-frames-fix, в набор T-223 не входил; всего поставляемых пресетов — 6), garage/unknown
  дескриптор, BBL/CSV/события/overflow/anomaly/sign correction, step/release/PSD/
  saturation/I/PID-sum/ток/просадка, PASS на синтетическом плохом baseline, blocked L0,
  blocked <3 сессий, low_sample, L1 fallback/conservative, конфликт дескриптора,
  отсутствие class-branching (AST-проверка + сравнение отчётов с разными метками class),
  CLI analyze/ab/metrics/descriptor-from-preset, детерминизм JSON при разных
  `PYTHONHASHSEED`.

## Файлы

- `tools/pid_tune.py` (новый)
- `tools/pid_tuning/{__init__,config,descriptor,logio,metrics,plant,evaluator,pipeline,synth}.py` (новые)
- `tests/tooling/test_pid_tuning.py` (новый)
- `CMakeLists.txt` (регистрация ctest `pid_tuning_test`)
- `docs/handoff/pid_tuning.md`, `docs/perf/pid_tuning.md` (новые)

`include/mt_api/*`, `research/`, `levels/`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`,
`presets/*`, пользовательские JSON, полётный код и ABI не менялись; новых зависимостей
и бинарников нет; только BF 4.5.1, без chirp/новых версий BF.

## CLI (примеры)

```bash
python tools/pid_tune.py descriptor-from-preset \
  --preset presets/drone_5_freestyle.json --out descriptor.json --id my_5in

python tools/pid_tune.py metrics --descriptor descriptor.json --sessions sessions/ \
  --profile profile.json --out metrics.json

python tools/pid_tune.py analyze --descriptor descriptor.json --sessions sessions/ \
  --profile profile.json --out report.json --md report.md

python tools/pid_tune.py ab --descriptor descriptor.json --sessions sessions/ \
  --profile-a a.json --profile-b b.json --out ab.json
```

Вход `--input <dir>` ожидает `descriptor.json`, `sessions/<id>/{meta.json,flight.bbl,flight.csv,manifest.json}`,
`profile.json`.

## Фактические результаты проверок (2026-12-31)

- `python tests/tooling/test_pid_tuning.py --repo-root . --tool tools/pid_tune.py --workdir ...`
  → **PASS** (`PID_TUNING_TEST checks=145 fails=0`, exit 0, 49,34 с).
- `python scripts/check_deps.py --root .` → **OK** (13 модулей, граф ацикличен; WARN о
  отсутствующих путях `audio_synth`/`platform_fs` — вне T-223).
- `python scripts/check_flags.py --compile-commands .../build/windows-clangcl/compile_commands.json`
  → **OK** (143 файла, clang-cl).
- `python scripts/check_flags.py --compile-commands .../build/wasm-release/compile_commands.json --wasm`
  → **OK** (142 файла, emcc). Использованы существующие read-only build-артефакты
  основного worktree (C/C++ в T-223 не менялись; свой build в worktree не настроен —
  сабмодули `third_party/SDL`, `third_party/betaflight` не инициализированы).
- `python scripts/check_symbols.py --build-dir .../build/windows-clangcl --platform windows`
  → **OK** (10 библиотек, 152760 инструкций).
- `check_symbols` wasm → **PENDING** (`wasm-objdump` не установлен в среде).
- `python scripts/check_mojibake.py --root .` → **OK** (875 файлов, бинарных пропущено 149).
- `git diff --check` → **PASS** (чисто).
- Полный `ctest` desktop/WASM в этом worktree **не запускался**: нет build-каталога и
  не инициализированы сабмодули (`git submodule status` → `-4efb4a0… third_party/SDL`,
  `-77d01ba… third_party/betaflight`). Новый тест зарегистрирован как `pid_tuning_test`
  в `CMakeLists.txt` (безусловная секция tooling-тестов) и проверен напрямую интерпретатором.

## Ограничения и открытые вопросы

- Встроенный оценщик кандидатов — **детерминированная offline-модель** (rate-loop
  surrogate по дескриптору; versioned gains в `config.evaluator`), а не BF SITL. Он
  подходит для воспроизводимого поиска/ранжирования и PASS-протокола на синтетике; для
  реальных профилей T-224/T-225 нужны свежие BF-логи/ SITL-прогоны. Пайплайн фиксирует
  `evaluation_source` и `model_log_mismatch` (при большом расхождении модель↔логи вердикт
  не PASS, а inconclusive).
- 4-моторный микшер модели используется как прокси насыщения/тока и для не-квадро
  дескрипторов (гараж/hexa): пайплайн корректно помечает `unvalidated_regime` и работает
  консервативно, но физическая модель для произвольного motor_count/duct требует отдельного
  валидированного режима.
- Единицы BBL приняты по проекту/BF: `vbatLatest` 0.01 В, `amperageLatest` 0.01 А,
  `gyroADC` с `gyro_scale`/high_res, `rcCommand` offset µs; `setpoint[0..2]` трактуются как
  °/с без high-res масштабирования — при первом прогоне реальных логов T-224 сверить
  масштаб setpoint/высоты сигнала и при необходимости зафиксировать в детекторах/версии.
- PSD-пики считаются преимущественно по «тихим» окнам (|setpoint| < step_min_dps) с
  fallback на clean-сегменты, чтобы конечные step-переходы не маскировались под
  узкополосные пики; в реальных логах при нехватке тихих окон используется fallback.
- Диапазоны параметров BF CLI в `config.SEARCH_PARAMS` — консервативные документированные
  диапазоны 4.5.1; сверка с `settings.c` submodule не выполнялась (submodule в worktree не
  инициализирован). Хардкод-классовых порогов/таблиц в коде нет (AST-тест).
- T-224/T-225 должны прогнать реальные сессии и подтвердить/уточнить модель; изменение
  профилей `fc_parity.c`/`fc_parity_bf_defaults.h`/golden/фикстур — отдельная задача T-224
  по ADR (в T-223 полётное поведение не менялось).

## Какие реальные логи нужны для T-224/T-225

Сырых BF-логов в репозитории нет; для каждого из 5 классов на дату T-223 (3", 5F, 5R, 7LR, 7R; 6-й пресет — tinywhoop 75 мм — добавлен T-007-frames-fix позже) и для
garage/unseen конфигураций нужны:
1. `descriptor.json` ≥L1 (L2 желательно) для каждой сборки (можно сгенерировать
   `descriptor-from-preset` для пресетов и заполнить фактические поля для garage).
2. ≥3 валидных сессий на дрон (train/validation/holdout; цель 4–5): `flight.bbl`
   BF 4.5.1 (Data version 2), `flight.csv` приложения с `vbat/ibat` и событиями,
   `meta.json` (`backend=betaflight`, `role`, `profile_version`, `git_commit`,
   `build_sha256`, `closed=true`, `limit_reached=false`, `soc_start`), `manifest.json` SHA.
3. Протокол полёта: 5 с прогрев/ховер; 2–3 плавных throttle sweep 1000→1950→1000 за 2 с;
   изолированные roll/pitch/yaw step-pulse на низком/среднем/высоком газе (амплитуда
   150–300 °/с, удержание ~200 мс, возврат); раздельные реверсы roll↔pitch; короткий
   descent 5 с; 10 с агрессивного полёта; disarm. Свежая батарея, SoC ≥0.85 (±0.05).
4. Для T-225: свежие логи PO на кандидате/финальном тюне после T-224 и отдельный набор
   unseen/garage конфигураций для проверки обобщения.

## Следующие шаги

- T-224: прогнать реальные логи 5 классов (на дату T-224; tinywhoop 75 мм — T-007-frames-fix — позже) через `tools/pid_tune.py analyze`, сверить
  модель↔логи и обновить профили в выбранном хранилище + зеркалах BF по ADR-040.
- T-225: полётная приёмка PO на свежих BF-логах, отчёт `docs/acceptance/T-225-pid-final.md`.

## T-224 (2026-12-31) — прогон 5 исходных пресетов через универсальный алгоритм (tinywhoop 75 мм — T-007-frames-fix, в прогон не входил)

**Ветка:** `task/T-224-pid-tune` (база `main` `8415f69`). **Статус:** выполнено по имеющимся данным;
**изменения профилей не подтверждены** (вердикты `physically_limited` / `inconclusive` / `blocked`,
ни один кейс не PASS; `accepted_steps=[]`, `delta_parameters={}`).

- Получены дескрипторы `drone_descriptor_v1` для 5 исходных пресетов (в `presets/` на момент T-224; 6-й — tinywhoop 75 мм — T-007-frames-fix; артефакты — `docs/acceptance/T-224-pid-tuning/descriptors/`: 5 файлов) через
  `python tools/pid_tune.py descriptor-from-preset --preset presets/drone_*.json ...`: все **L2**;
  3" — `auto_flags=["frame_type:cinewhoop"]` (консервативный режим), остальные без флагов.
  Артефакты: `docs/acceptance/T-224-pid-tuning/descriptors/`, baseline-профили round4 —
  `docs/acceptance/T-224-pid-tuning/profiles/`.
- В основном workspace (read-only, не коммитились) найдены 11 BF 4.5.1 сессий T-212 round5
  (`output/build/261228-192507-main/windows-x64/betaflight/output/logs`, commit `23e171907fda`):
  3" — 4, 5R — 4, 5F/7LR/7R — по 1. Прогон `analyze` (baseline и полный coordinate descent,
  seed `20261231`, `pid_algorithm_v2` / `pid_offline_model_v2.1`):
  - 3" — `physically_limited`: P0/P1/P5 PASS, P2/P3/P4 FAIL (H2/H3 offline-модели, конфликт
    `descriptor_sag` 1,56×, `top_sat_high_frac` 0,9466, `authority_ratio` 39,09); поиск 36 оценок, 0 принято;
  - 5R — `inconclusive`: P0 PASS, конфликт `descriptor_sag` 3,95×; offline-оценщик дал
    `no_clean_segments` (симулированный гироскоп 2937 °/с > порога 800 °/с), `H11_candidate_unavailable`,
    0 оценок; holdout H4 210,03 А > 130 А;
  - 5F/7LR/7R — `blocked`: по 1 сессии (`valid_sessions<3`, нет ролей); поиск 32 оценки на
    синтетическом сценарии, 0 принято (не приёмка).
- **Профили не менялись:** `fc_parity.c` / `fc_parity_bf_defaults.h`, `presets/drone_*.json`,
  golden, MSP-фикстура, тесты — без изменений; `include/mt_api/*`, `research/`, `levels/`,
  `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md` не затронуты. Причина: нет PASS по P0–P5,
  нет свежих логов/ SITL на кандидате, нет подтверждённых шагов поиска.
- **Зависимость:** хранилище T-218/T-219 (ADR-046) не реализовано (`planned`); дескрипторы/профили
  в acceptance — временное место до T-218/T-219. Интеграционная часть T-219/ADR-040 остаётся зависимостью.
- **Проверки:** `pid_tuning_test` 145/0; `ctest` headless (`windows-headless-nosdl`, BF 4.5.1):
  11/11 PASS — `fc_parity_unit`, `t212_parity`, `app_fc_defaults`, `flight_control_e2e`,
  `flight_control_parity_fast`, `flight_control_parity`, `fc_sitl_bf_msp`, `powertrain_current_limit_unit`,
  `replay_v1_v2`, `det_hover_bf`, `pid_tuning_test`; `check_deps`/`check_flags`/`check_symbols`/
  `check_mojibake`/`git diff --check` OK; детерминизм JSON при `PYTHONHASHSEED=1/987` совпал
  (`3057d6d3…`).
- **Открыто для T-225/PO:** свежие логи PO по протоколу (≥3 сессии на дрон, train/validation/holdout,
  свежая батарея, полный provenance, `manifest.json`), прогон `analyze` на кандидате и unseen/garage,
  `docs/acceptance/T-225-pid-final.md`. Запрос логов — `docs/acceptance/T-224-pid-tuning/t225-log-request.md`.
  Для 5R нужна доработка/замена offline-оценщика (отдельная задача T-223) или реальный BF SITL/re-fly.

## T-225-pid-fix — новые логи, исправления алгоритма v2.2 и кандидаты (2027-01-01)

**Задача:** T-225-pid-fix (локальный ID ветки `task/T-225-pid-fix-log-tuning`, база `pid-fix` `bc55483`),
worktree `C:\Temp\fpv-wt-pid-T225`. **Зона:** `tools/pid_tuning/*`, `tools/pid_tune.py`,
`tests/tooling/test_pid_tuning.py`, `docs/acceptance/T-225-pid-fix*`, handoff/perf. Полётный C-код,
пресеты, golden/MSP-фикстуры не менялись.

- **Логи:** сборка `270101-112224-main` (`git_commit=01802dea1bbe`): 11 протокольных папок → 15
  сегментов (5 папок с `flight_2.*`), `not_in_protocol` 18 папок → 23 сегмента. Мета без
  `role`/`profile_version`/`build_sha256`/`manifest.json`; baseline θ0 подтверждён BBL-заголовками
  (совпадение с T-224 round4 и текущими `fc_parity.c`/`fc_parity_bf_defaults.h`), `git diff` между
  `01802dea1bbe` и `bc55483` по профилям/пресетам/tooling пуст. Роли: детерминированно по
  длительности armed (validation — самый длинный сегмент, holdout — второй, train — остаток),
  зафиксированы в `docs/acceptance/T-225-pid-fix/log_inventory.json`.
- **Исправленные дефекты (v2.2: detectors/plant/evaluator/logio):**
  - `logio`: setpoint BBL `/10^high_res` и знаки `gyro_sign`; multi-block — общая абсолютная шкала
    времени без двойного сдвига и с сохранением разрывов; выравнивание BBL↔CSV по корреляции
    |gyro| (на реальных логах `bbl_csv_offset_s=0.121`), gap-aware интерполяция (NaN в разрывах,
    строки с NaN setpoint исключаются); моторы BBL `(pwm-1000)/1000` (idle 1070→0.07);
    multi-segment (`<folder>-sN`), `roles.json`/per-segment meta/end_reason, извлечение профиля из
    BBL-заголовка и сверка с θ0.
  - `metrics`/`plant`: просадка АКБ по `OCV(SoC)·S − vbat` с fallback на максимум сессии;
    `r_dynamic_ohm` и cross-check по `ibat_p99`; NaN/пустые PID-строки и PSD quiet-окна;
    `sag_reference` в combine.
  - `evaluator`: микшер BF 4.5.1 с airmode scaling/throttle shift/clamp и проекцией моторов на оси
    (прежний `headroom=2·min(thr,1−thr)` давал нулевой авторитет на 0/100 % газа); субшаги на
    `tick_rate_hz` (8 кГц); лимит тока `i_limit_burst`; windup `iterm_windup_pct`, yaw-I ×2.5,
    TPA по breakpoint/low-rate, anti-gravity (gain/p_gain/cutoff), D_MIN-модуляция.
  - `pipeline`: активное armed-окно сценария (не первые 6 с); дефициты по validation (fallback
    train); authority по p99.5 производной setpoint; `_fails_acceptable` для baseline с уже
    проваленным hard-constraint (без ослабления порогов/PASS); coarse-at-bound + fine поиск в
    бюджете ≤40 (границы от θ0); провенанс/роли в отчёте.
- **Результаты (`docs/acceptance/T-225-pid-fix.md`, `summary.json`, `reports/`, `candidates/`,
  `deltas.md`):** все 5 дронов прогнаны baseline + full; `model_log_mismatch=[]`,
  `profile_header_check.matched=true`, descriptor-конфликтов нет, P0/P1/P5 PASS. Вердикты —
  `inconclusive`: 3" `j_improvement_insufficient` (J 6.90→6.829); 5F `holdout_j_worse`,
  `j_improvement_insufficient` (6.90→6.811); 7LR `hard_constraints_failed` (holdout
  `H9_rebound_growth`), `holdout_j_worse` (7.60→7.412); 5R `holdout_j_worse` (7.60→7.077);
  7R `hard_constraints_failed` (holdout `H8_peak_growth`), `holdout_j_worse`,
  `j_improvement_insufficient` (6.90→6.801). Кандидаты сохранены как unconfirmed;
  интеграция профилей — T-002-pid-fix, подтверждение — re-fly/новые логи.
- **`not_in_protocol`:** 23 сегмента использованы только для диагностики симптомов (высокие
  step OS 27–52 %, rebound 9–35 %, top_sat_high 0.74–0.99, overflow 169–1625 строк на дрон,
  пик 5R 17.6 Гц), в baseline-роли не смешивались (`not_in_protocol.json`).
- **Ток/дизарм (для T-003-pid-fix):** в 38 CSV-сегментах нет строк с `ibat==0` и сессий с
  max current 0; в 22 сегментах после дизарма `ibat` остаётся ненулевым (заморожена), 15 сегментов
  заканчиваются без disarm-строки (`armed=1`).
- **Проверки:** `python tests/tooling/test_pid_tuning.py --repo-root . --tool tools/pid_tune.py
  --workdir <tmp>` — 163/0; `check_mojibake.py` и `git diff --check` OK; детерминизм JSON при
  `PYTHONHASHSEED=1/987` совпал (`7fc780d1…` на `analyze --search none`, 3"); сырые логи не в git.
  C-код не менялся, сборка/ctest не требовались.
- **Открыто:** подтверждение кандидатов re-fly (≥3 сессии на дрон) и T-225-pid-final; калибровка
  offline-модели/мульти-оконная validation для устранения `holdout_j_worse` и hard-fail; полный
  провенанс meta (`role`, `profile_version`, `build_sha256`, `manifest.json`); T-003-pid-fix по
  телеметрии после дизарма.

## T-005-pid-fix (pass 2, 2027-01-01) — модель v2.3, multi-window, калибровка по train

**Ветка:** `task/T-005-pid-fix-tuning-pass2` (worktree `C:\Temp\fpv-wt-pid-T005`, база `pid-fix`
`21e7b51`). **Отчёт:** `docs/acceptance/T-005-pid-fix.md`; артефакты:
`docs/acceptance/T-005-pid-fix/{summary.json,deltas.json,deltas.md,candidates/,reports/}`,
кандидаты также в `docs/acceptance/T-225-pid-fix/candidates_pass2/`.

- **Модель/оценщик v2.3** (`pid_detectors_v2.3`, `pid_plant_v2.3`, `pid_offline_model_v2.3`,
  `pid_logio_v2.2`):
  - `evaluator.py`: калиброванные дефолты (`plant_alpha_scale=0.55`, `rate_damping_s=0.90`,
    `noise_dps=0.07`, `dterm_gain=0.00040`, `feedforward_gain=0.049`); динамические gyro/dterm
    LPF1 + вторые ступени LPF2; BF-формула dynamic cutoff; D_MIN после LPF2; `iterm_relax`
    (RP/RPY/R/P/Y, cutoff, SETPOINT/GYRO); FF-сглаживание по `ff_smooth_pct`; калибруемый
    `current_i_full_a`; `evaluate_profile_multi()` для списка окон с агрегацией `combine_metrics`.
  - `pipeline.py`: детерминированный выбор до 3 непересекающихся активных окон
    (`_pick_scenario_windows`, `scenario_windows=3`), multi-window для поиска, holdout,
    обобщения и A/B (`_eval_profile`); `_calibrate_evaluator` по **train-only** логам
    (current proxy p90 `ibat/mean_motor²`; регрессии `pid_d`/`pid_f`, fallback при недостатке
    возбуждения); `calibration` и `validation_windows` в отчёте; `physically_limited` только без
    hard-fail/mismatch/конфликтов; cfg deepcopy.
  - `config.py`: `scenario_windows=3`, `current_i_full_a=0` (калибруется), `iterm_relax_rate_dps=150`,
    `ff_smooth_tau_s=0.004`.
- **Результаты 5 дронов (pass 2):** все **inconclusive** (P0/P1/P5 PASS, `model_log_mismatch=[]`,
  `profile_header_check.matched=true`): 3" `j_improvement_insufficient` (J 7.60→7.489, −1.46 %,
  holdout J 7.54, val/hold fails нет); 5F `hard_constraints_failed` (holdout `H8_peak_growth`
  43.44→46.79) + `j_improvement_insufficient` (6.90→6.848); 7LR `hard_constraints_failed`
  (holdout `H2_iterm_near_limit` 0.213; offline baseline holdout 0.228) + `j_improvement_insufficient`
  (7.411→7.319); 5R `hard_constraints_failed` (holdout `H8_peak_growth` 229.68→243.90),
  `holdout_j_worse` (7.60→7.92), `j_improvement_insufficient` (6.90→6.763, −1.98 %); 7R
  `hard_constraints_failed` (holdout `H8_peak_growth` 241.97→248.72), `holdout_j_worse`
  (6.90→14.01, артефакт нормировки pidsum), `j_improvement_insufficient` (7.60→7.507).
  Пороги PASS не менялись, holdout в поиске/калибровке не использовался.
- **5R A-001:** `yaw_lpf_hz` baseline/кандидат 160.0 (не меняется); кандидат меняет yaw
  P2 56→64.4, D2 58→49.3, FF2 116→133.4, I2 14→12.6. Порог `r5_step_yaw_0.4` settle вернуть к
  **560 мс** и проверить parity/re-fly в T-002-pid-fix; offline-совместимость не подтверждена.
- **Проверки:** `tests/tooling/test_pid_tuning.py` → **178 checks, 0 fails** (добавлены v2.3
  multi-window/калибровка/iterm_relax тесты; CLI JSON детерминизм при `PYTHONHASHSEED=1/987`
  входит в набор); `scripts/check_mojibake.py --root .` OK; `git diff --check` OK. Сырые логи не
  коммитились; C-код/`fc_parity`/пресеты не менялись.
- **Открыто:** для PASS нужны устранение артефактов offline-модели (ложные PSD-пики/`iterm_near`
  на holdout), робастная оптимизация по окнам/train и/или реальный BF SITL/re-fly; бюджет 40
  оценок исчерпан; 3"/5R близки к порогу 2 %; интеграция кандидатов и A-001 — T-002-pid-fix.

## T-007-pid-fix (pass 3, 2027-01-01) — model v2.4, SITL re-fly

- **Ветка:** `task/T-007-pid-fix-tuning-pass3` (worktree `C:\Temp\fpv-wt-pid-T007`), база `f542a56` (T-005 merged); коммит `c520b4d` — `pid_offline_model_v2.4`, train-калибровка `iterm_scale` (3" 0.080475, 5F 0.095471, 7LR 0.04859, 5R 0.059688, 7R 0.076121), нормировка J при нулевом baseline для `iterm_near_frac`/`pidsum_near_frac` по hard-limit; тесты 182/0.
- **Offline pass 3:** все `inconclusive`/`physically_limited`: 3" J 7.6→7.418 (+2.39 %, P3 PASS) но holdout `H9_tracking_corr` 0.90934→0.892626; 5F J 6.9→6.847 (+0.77 %), holdout `H8_peak_growth` 41.225→41.852, holdout J 6.900→6.914; 7LR J 7.375→7.313 (+0.84 %), constraints/holdout pass, holdout J 7.600→7.198, `physically_limited`; 5R J 6.9→6.886 (+0.20 %), holdout J 7.600→7.665, P5 fail `prop_plus5_c_rate_minus10`; 7R J 7.6→7.571 (+0.38 %), holdout H9 corr/rebound + J 6.900→7.040. Отчёт `docs/acceptance/T-007-pid-fix.md`; артефакты `docs/acceptance/T-007-pid-fix/{summary.json,deltas.json,deltas.md,candidates/,reports/,sitl_results*.json}`.
- **SITL re-fly:** временная копия сборки `01802dea1bbe`, control v1 с integer PID, `mt_app --autotest` axes/acro для baseline/candidate 5 дронов. Кандидаты v2.4 и T-005 **не подтверждены**: 3" профиль отклонён (`d_min > D`); 5F acro J −90 %, 7LR acro J −25.7 %, 5R acro H9 rebound, 7R acro H1/H9 и др. Сырые логи/сборка не в git.
- **Открыто:** не устранены автоколебания offline-модели (ложные PSD-пики, не шум); нужны доработка модели привода/фильтров, робастный поиск, исправление округления control-профиля и повторный SITL до PASS; A-001 (5R 560 мс) — parity в T-002.

## T-008-pid-fix (pass 4, 2027-01-02) — SITL-поиск на race_ring

- **Ветка:** `task/T-008-pid-fix-tuning-pass4` (worktree `C:\Temp\fpv-wt-pid-T008`), PR #304, база `pid-fix` `944a25e`; SITL-оценщик — коммит `aed3a00` (`tools/pid_tuning/sitl_eval.py`, `pid_sitl_eval_v1.0`, `SITL_EVAL_VERSION`, BBL-сверка, clean temp `--data-dir`, `evaluate_candidate`).
- **Сценарии:** `levels/race_ring/race_ring.mtlvl`, `autotest-axes` 1900 / `autotest-acro` 3000; газы 3"=1300, 5F=1240, 5R=1160, 7LR=1200; 7R clean 1020 + holdout axes 1160. Реальные BF SITL-прогоны build `01802dea1bbe`, все BBL matched; сырые логи/build не в git.
- **Допустимые SITL-кандидаты (без новых/выросших hard-fail):** 3" `tpa_up2_dterm_down7p5` (TPA +2, dterm LPF −7.5%) axes J +0.2267%, acro +7.3669%, `acceptable=True` (axes унаследованный H2 улучшен); альтернатива `tpa_up2_dterm_down10` +0.3010%/+0.3857%; 5F `i_down15_tpa_up1` (I −15%, TPA +1) axes +0.0045%, acro +16.8708%, `acceptable=True` (axes H2, acro clean); 5R `tpa_up2_dterm_down10` axes +1.2814%, acro +2.5499%; 7LR `i_down1` (I −1%) axes +4.5477%, acro +13.0834%; 7R допустимого нет (84 конфигурации/226 сценарных прогонов, блокеры H1/H2/H3/H8/H9; holdout-кандидаты без допустимого на clean).
- **Ограничение:** полного PASS с нулём hard-fail нет из-за унаследованных baseline `H2_iterm_near_limit`/`H3`; пороги не ослаблялись, `acceptable=True` — допуск `_fails_acceptable`. Кандидаты — основа для T-002-pid-fix с обязательным сравнением/parity; A-001 (5R 560 мс) проверять в T-002. `src/fc_sitl/fc_parity*`, `presets/*`, golden/MSP, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, `main`/`pid-fix` не менялись.
- **Артефакты:** `docs/acceptance/T-008-pid-fix.md`, `docs/acceptance/T-008-pid-fix/{summary.json,sitl_results.json,deltas.json,deltas.md,candidates/<drone>.json}` (кандидаты — полный flat offline-профиль в формате T-007; 7R — baseline с пометкой `unconfirmed/no acceptable`).
- **Проверки:** `test_pid_tuning.py` 195/0, `check_mojibake.py` OK, `git diff --check` OK.

## T-008-frames-fix (2027-01-02) — control-профиль 3" (yaw I) и проверка 7LR

- **Ветка:** `task/T-008-frames-fix-control-profiles` (база `frames-fix` `6823965`, worktree `C:\Temp\fpv-wt-frames-fix-T008`); зона: `presets/control/drone_3_cinewhoop.json`, `src/fc_sitl/fc_parity.c`, `src/fc_sitl/bf_host/fc_parity_bf_defaults.h`, тесты/фикстуры ADR-040.
- **Диагноз 3":** после T-005 (`presets/drone_3_cinewhoop.json`: Cinelog30 V3, `Izz=7.0e-4` вместо ~1.15e-3, 1404 3850KV/DT76×3/duct) прежний yaw-профиль (P74/I14/D60/FF108, yaw LPF 180, rate 62) стал перекачан по I: `r3_step_yaw_0.4` overshoot 25.4 % при пороге 26 %, `r3_yaw_high_0.8` settle 993.6 мс > 900 мс (FAIL). Свип на SITL/parity: решающий параметр — yaw I (I=8: ov 13.6 %), P/D/FF/yaw LPF и фильтры/TPA/AG дают слабый или противоречивый эффект (D 60→76 улучшает parity, но в SITL acro ухудшает rebound 50.6→56.7 %, отклонено).
- **Изменение 3":** только `pid.i[2]` 14→8 (P 74, D 60, FF 108, D_MIN 0, yaw LPF 180, rate 62, фильтры/TPA/AG без изменений); синхронно `presets/control/drone_3_cinewhoop.json` ↔ `fc_parity.c` ↔ `fc_parity_bf_defaults.h`; ожидания `test_fc_parity`, `test_fc_sitl_bf_smoke`, `test_flight_control_e2e` обновлены (пороги не менялись).
- **Parity (BF full, `test_flight_control_parity`, 105/492/0 fails):**
  - `r3_step_yaw_0.4`: overshoot 25.4→13.6 % (порог 26 %, запас 12.4 п.п.), settle 512.0→470.6 мс (порог 650, запас 179.4 мс), rms 0.0212→0.0095, rise 122.5→135.9 мс, mean 2.0325→2.0321 (want 2.0246).
  - `r3_yaw_high_0.8`: settle 993.6→751.6 мс (порог 900, запас 148.4 мс), rms 0.4264→0.1558, ov 13.3→6.0 %, mean 7.5347→7.3435 (want 7.1209, +3.1 %).
  - `r3_yaw_high_1.0`: settle 1170.4→786.6 мс (порог 1500), rms 0.1604→0.1216, ov 1.7→1.2 %, mean 11.4092→11.5064 (want 10.8210, +6.3 %).
  - roll/pitch шаги без изменений: `r3_step_roll_0.2` ov 23.2 %/settle 169.6 мс, `r3_step_pitch_0.2` ov 0.0 %/settle 165.4 мс.
- **SITL (`mt_app --headless --autotest`, race_ring, 3" gas 1340, axes 1900/acro 3000, BBL matched):** axes J 4.4→4.2193 (+4.11 %), `current_peak_a` 25.95→22.25, `iterm_near_frac` 0.5558→0.5492, `noise_hf_rms_dps` 0.882→0.920 (+0.36 дБ), `overflow_rows` 205→204; acro rebound 50.58→46.70 % (улучшение), J 5.1→5.2861 (−3.65 %, H4: `current_peak_a` 55.93→62.21 A на полном yaw-маневре, noise 0.230→0.261 dps), crashes/respawns одинаковы (1/1). `hf_d2` axes roll/pitch/yaw 2.966/2.006/0.352→3.126/1.994/0.326; PSD-пик roll 226.6→297.9 Гц (ratio 17.8→34.3) — фоновая hover-осцилляция присутствует и при обнулённых PID (zero-all: 229 Гц, roll RMS 1.65 dps), т.е. свойство SITL-фона/траектории, а не yaw-контура; пороги не ослаблялись. Сырые логи вне git.
- **7LR:** оставлен без изменений. После T-005 (AUW 1.095 кг, 2807 1300KV, T/W 2.97/4.70) SITL axes gas 1200: crashes 0, `tracking_rms_dps` 31.04, `noise_hf_rms_dps` 0.529, PSD peak 1.0 (без пиков), `step_os_pct` 0, `rebound_ratio_pct` 0, `top_sat_frac` 0, `iterm_near_frac` 0.3585, `current_peak_a` 59.85; parity `r7_step_yaw_0.4` ov 19.9 %/settle 549.1 мс, `r7_yaw_high_0.6` settle 590.0, `r7_yaw_high_1.0` settle 889.6 — все PASS. Пробный скромный вариант FF 115/120/130 + AG 50 дал рост PSD-пиков (1.0→10.6 axes, 27.2 acro) и rebound (70.6→73.1 %) — отклонён, профиль адекватен.
- **Фикстуры/golden:** не менялись (изменён только класс 3IN; `hover_bf`/MSP-транскрипт используют default 5in); `det_hover_bf` PASS на прежних golden, `fc_sitl_bf_msp` 268/0 без перегенерации.
- **Проверки:** `flight_control_parity` 105/492/0, `flight_control_parity_fast` PASS, `flight_control_e2e` 226/0, `app_drone_control` 149/0, `fc_parity` 128504/0, `fc_sitl_bf_smoke` 236/0, `fc_sitl_bf_msp` 268/0, `test_presets` 425/0; полный `ctest -LE slow -j4` 103/104 (единственный FAIL `flight_log_e2e` 10/9359 — воспроизводится и на baseline HEAD `6823965`, сценарий на 5" default, не связан с правкой); `ctest -L slow` 3/3 PASS; гейты `check_deps` OK (13), `check_flags` OK (144 clang-cl), `check_symbols` OK (10 библиотек), `check_mojibake` OK (1095), `git diff --check` OK.
