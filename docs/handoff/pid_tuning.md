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
  145 проверок — дескрипторы L0/L1/L2, 5 пресетов как тестовые кейсы, garage/unknown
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

Сырых BF-логов в репозитории нет; для каждого из 5 классов (3", 5F, 5R, 7LR, 7R) и для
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

- T-224: прогнать реальные логи 5 классов через `tools/pid_tune.py analyze`, сверить
  модель↔логи и обновить профили в выбранном хранилище + зеркалах BF по ADR-040.
- T-225: полётная приёмка PO на свежих BF-логах, отчёт `docs/acceptance/T-225-pid-final.md`.
