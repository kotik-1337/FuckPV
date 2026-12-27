# T-193 — Этап 2 / паритет CR↔BF: расширение parity-тестов и CI-гейтов

**Дата:** 2026-12-27  
**Задача:** T-193 («Этап 2 / паритет CR↔BF: расширить parity-тесты и CI-гейты», запрос PO 2026-12-26)  
**Ветка:** `task/T-193-parity-tests-ci`, база `1f44079` (`task/T-160-long-autotests`, после T-188…T-192)  
**Основание:** `docs/acceptance/T-188-parity-audit-matrix.md`, `docs/adr/ADR-040-fc-flight-control-parity-profile.md`,
`docs/acceptance/T-192-powertrain-osd-logs.md`.  
**Статус:** выполнено; production-код `src/`, `include/mt_api/*`, golden-реплеи и профиль управления
ADR-040 не менялись. Изменены только parity-тесты, компаратор, CMake/ctest, CI-workflow и документация.

## 1. Что добавлено в parity-матрицу (`tests/unit/test_flight_control_parity.c`)

Матрица расширена с 58 до **90 сценариев** (fast: 16 → **31**). Оба бэкенда гоняют одни и те же
сценарии и одинаковые RC/sensor-входы; в JSON добавлены `class_id`, `preset_id`, `want2`,
`overflow_hits`, `overflow_clear_ms`, `overflow_spread`, `normal_spread`, `armed_ticks`,
моторные метрики (`motor_mean/min/max/spread/m0..m3/dshot_max`, `motor_sat_ticks`,
`motor_idle_ticks`) и питание (`vbat_min/end`, `ibat_max/end`).

1. **Double-step по всем осям (kind 6, `dstep_{roll,pitch,yaw}_{p,n}`):** две ступеньки одного
   знака 0.2 → 0.4 (0.5 с + 0.5 с), измеряются `mean`/`mean2` обеих ступенек, монотонность |mean2|>|mean|,
   знак, rms второй ступеньки, cross, settle, post-release, угол; сравнение CR↔BF по обеим ступенькам
   (допуск `max(0.02; 2% команды)`).
2. **Полные стики roll/pitch (s=1.0, `sat=2`, `step_{roll,pitch}_{p,n}_1.0`):** знак, ограниченность
   |mean| ≤ 13 рад/с, rms ≤ 0.15·|mean|+0.05, settle ≤ 1500 мс у обоих и |mean CR−BF| ≤ max(0.05; 10%).
   Yaw s=1.0 уже покрыт `yaw_high_*` (T-146), добавлен `r5_yaw_high_1.0`.
3. **Yaw на пределе/выше предела 3.6 рад/с:** `yaw_limit_{p,n}_0.53` (желаемая 3.589 рад/с — полный
   Level A-паритет) и `yaw_over_{p,n}_0.55` (3.840 рад/с — выше порога 3.6, проверяются нормальные рейты,
   ограниченность, устойчивость и settle). Порог `FC_PARITY_YAW_LIMIT_RPS=3.6` остался только
   Level A-порогом; clamp/валидация `rate_limit=1998` dps проверяются в `test_fc_parity`.
4. **Низкий газ + полный стик / airmode-off (kind 7):** `lowthr_{roll_full_1000,pitch_full_1050,yaw_full_1000}`,
   `r5_lowthr_roll_full`, `r7_lowthr_roll_full`. Стенд без физики: ARM при низком газе, затем газ
   1000/1050 мкс и полный стик по оси; проверяются ARMED, наличие микса (spread > 0.001), границы
   `motor_cmd` [0,1], `dshot_max`, и парный CR↔BF допуск `≤0.03` по mean/spread/каждому мотору
   (контракт T-190: int16 PWM ≤1 мкс; динамический допуск 3e-2).
5. **GYRO_OVERFLOW / статус 0x95 (kind 8):** `overflow_spike_fsr`, `r5_overflow_spike`, `r7_overflow_spike`.
   Одинаковый вход гироскопа 1980 dps (>0.98·FSR=1960 dps) на 15 мс с полным roll-стиком; проверяются:
   отсутствие ложного флага в нормальном полёте, установка бита 7 (`FC_STATUS_GYRO_OVERFLOW`),
   удержание latch ~50 мс (окно 40–60 мс, CR/BF расхождение ≤2 мс и ≤4 тика), обнуление PID
   (`overflow_spread ≤ 0.005`), восстановление PID после снятия (`normal_spread > 0.001`).
6. **5"/7" Racing на общем per-class профиле T-191 (id `r5_*`/`r7_*`):** тест загружает реальные
   `presets/drone_5_racing.json` и `presets/drone_7_racing.json` (`mt_preset_load_file`), класс
   выбирается по геометрии пропеллера → канонический `craft_name` `FuckPV 5in`/`FuckPV 7in`.
   Сценарии:
   - `r5_step_{roll,pitch}_0.2`, `r5_step_yaw_0.4`, `r5_yaw_high_1.0`, `r5_sine_roll_2.0_0.50`,
     `r5_lowthr_roll_full`, `r5_overflow_spike`;
   - `r7_step_{roll,pitch}_0.2`, `r7_step_yaw_0.4`, `r7_yaw_high_0.6`, `r7_sine_roll_2.0_0.50`,
     `r7_lowthr_roll_full`, `r7_overflow_spike`.
   Для Racing-сценариев компаратор дополнительно проверяет парные метрики: `same class/preset`,
   отсутствие overflow 0x95 в нормальном полёте (бит 7 = 0 у обоих), `motor_mean/spread/min/max`
   (≤0.03), per-motor `motor0..3` (≤0.03), `dshot_max` (≤64), паритет насыщения
   `motor_sat_ticks/motor_idle_ticks` (≤max(2; 3% окна·4)+2), `vbat_min/vbat_end` (≤0.15 В),
   `ibat_max/ibat_end` (≤max(3 A; 10%) / max(2 A; 10%)).
   Roll/pitch step для Racing — 0.2 (≤37° за 1 с; 0.4 в Acro при фиксированном газе даёт потерю
   высоты и поздний контакт с землёй); стартовая высота Racing — 40 м, чтобы хвост 3 с не приводил
   к крэшу/overflow. Газ висения по классам: 5" Racing 1242 мкс, 7" Racing 1380 мкс (alt-hold база).
7. **Per-class профиль / tune / замена / round-trip в реальном FC (`test_t193_profile_roundtrip`):**
   на обоих бэкендах проверяется readback реального профиля: 7in/5in/3in соответствуют
   `fc_parity_default_for_class`; Racing-пресеты дают канонический класс и общий профиль класса;
   legacy `cfg.tune` (kp=0.16 → ×2 только `pid_p[0]`, gyro=100 → ×0.5, dterm=50 → ×0.5) одинаково
   применяется CR и BF; замена 7in tuned → 5in baseline → 3in tuned → 5in baseline не оставляет
   утечек предыдущего профиля.

Компаратор (`tests/tooling/compare_flight_parity.py`) обрабатывает kind 6/7/8, sat=2 и Racing-метрики;
существующие допуски Level A/B не ослаблены. Добавлен self-test компаратора
`tests/tooling/test_compare_flight_parity.py` (21 проверка, ctest `flight_control_parity_compare_selftest`).

## 2. CMake / ctest / CI

- `CMakeLists.txt`: `test_flight_control_parity` получает `src/app/mt_preset.c`, `core_powertrain`,
  `MT_PRESETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/presets"`, а в betaflight-сборке — `src/fc_sitl/fc_parity.c`
  (per-class профиль/рейты для теста). Добавлен ctest `flight_control_parity_compare_selftest`
  (labels `fast;parity`, TIMEOUT 60). Существующие `flight_control_parity_fast` (fast;parity) и
  `flight_control_parity_compare_fast` (SKIP_RETURN_CODE 77 без peer) сохранены; новые racing-сценарии
  входят в fast/full. Полная матрица укладывается в TIMEOUT 300 (локально ~15–25 с на бэкенд).
- `.github/workflows/betaflight.yml` (Linux и Windows jobs): добавлен реальный CR↔BF гейт — во втором
  cleanroom-дереве (`build/linux-cr-parity` / `build/win-cr-parity`, `MT_ENABLE_SDL=OFF`,
  `MT_ENABLE_VIEWER=OFF`) собирается только цель `test_flight_control_parity`, затем запускаются
  `compare_flight_parity.py --fast` и полный `compare_flight_parity.py` между BF и CR бинарями.
  Дополнительные бинари/ассеты не требуются; существующие команды сборки/ctest/гейтов не изменены.
  В `ci.yml` (linux-x64, windows-msvc, windows-clangcl-cleanroom, wasm-node) новые тесты входят в
  default `ctest -LE slow`; compare-тесты без peer по-прежнему дают SKIP (77), self-test проходит.

## 3. Локальные проверки (Windows x64, clang-cl, Debug/Release build-деревья)

```powershell
cmake --build build\windows-clangcl-cleanroom --target test_flight_control_parity
cmake --build build\windows-clangcl --target test_flight_control_parity

# fast/full отдельно по бэкендам
.\build\windows-clangcl-cleanroom\test_flight_control_parity.exe --fast   # cases=31 checks=116 fails=0
.\build\windows-clangcl\test_flight_control_parity.exe --fast            # cases=31 checks=146 fails=0
.\build\windows-clangcl-cleanroom\test_flight_control_parity.exe         # cases=90 checks=291 fails=0
.\build\windows-clangcl\test_flight_control_parity.exe                   # cases=90 checks=380 fails=0

# CR<->BF компаратор
python tests\tooling\compare_flight_parity.py --fast --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe
# -> Summary: cases=31 checks_passed=360 n/a=0 LevelA_fails=0 LevelB_fails=0
python tests\tooling\compare_flight_parity.py --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe
# -> Summary: cases=90 checks_passed=1059 n/a=0 LevelA_fails=0 LevelB_fails=0

python tests\tooling\test_compare_flight_parity.py --script tests\tooling\compare_flight_parity.py
# -> == compare_flight_parity selftest checks=21 fails=0 == ALL TESTS PASSED

.\build\windows-clangcl-cleanroom\test_fc_parity.exe     # checks=128391 fails=0
.\build\windows-clangcl\test_fc_parity.exe                # checks=128391 fails=0
.\build\windows-clangcl-cleanroom\test_flight_control_e2e.exe # checks=226 fails=0
.\build\windows-clangcl\test_flight_control_e2e.exe       # checks=226 fails=0
.\build\windows-clangcl\test_fc_sitl_bf_smoke.exe         # checks=234 fails=0

ctest --test-dir build\windows-clangcl-cleanroom -R "fc_parity_unit|flight_control_parity_fast|flight_control_parity_compare_fast|flight_control_parity_compare_selftest|flight_control_e2e|rc_center_throttle|app_fc_defaults" --output-on-failure
# -> 7/7 passed (compare_fast Skipped 77: нет peer; ожидаемо)
ctest --test-dir build\windows-clangcl -R "fc_parity_unit|flight_control_parity_fast|flight_control_parity_compare_fast|flight_control_parity_compare_selftest|flight_control_e2e|rc_center_throttle|app_fc_defaults|fc_sitl_bf_smoke" --output-on-failure
# -> 8/8 passed (compare_fast Skipped 77: нет peer; ожидаемо)

python -m py_compile tests\tooling\compare_flight_parity.py tests\tooling\test_compare_flight_parity.py  # OK
python scripts\check_deps.py --root . --modules modules.json   # OK (14 модулей; 2 штатных WARN audio_synth/platform_fs)
python scripts\check_mojibake.py                               # OK (778 файлов, бинарных пропущено 140)
python scripts\check_flags.py --compile-commands build\windows-clangcl-cleanroom\compile_commands.json # OK (32 файла, clang-cl)
python scripts\check_symbols.py --build-dir build\windows-clangcl-cleanroom --platform windows # OK (9 библиотек, 77801 инстр.)
python scripts\check_flags.py --compile-commands build\windows-clangcl\compile_commands.json # OK (142 файла, clang-cl)
python scripts\check_symbols.py --build-dir build\windows-clangcl --platform windows # OK (10 библиотек, 148148 инстр.)
git diff --check -- <файлы T-193>                              # чисто
```

## 4. Найденные особенности / остатки для T-194

- **Реального дефекта паритета CR↔BF новые сценарии не выявили:** 90/90 сценариев, 1059 проверок,
  Level A/B 0; overflow latch CR 50.0 мс / BF 50.1 мс (расхождение 1–2 тика, PID zero/PID-active
  совпадают); низкий газ/airmode-off — `motor_cmd` и spread совпадают в пределах квантования
  BF int16 PWM; Racing 5"/7" — моторы/газ/vbat/ibat/saturation совпадают в допусках.
- **7" Racing high-yaw 1.0 (9.7 рад/с):** при стике 1.0 у обоих CR/BF settle 1624/1622 мс > 1500 мс
  — абсолютный предел T-133 (1.5 с) для high-yaw рассчитан на 5" профиль; расхождение CR↔BF
  отсутствует (2 мс), причина — инерция/тюн 7" (T-195). В T-193 high-yaw 7" проверяется стиком 0.6
  (4.19 рад/с > порога 3.6) и проходит; полный стик yaw 1.0 покрыт 5" `yaw_high_*` и `r5_yaw_high_1.0`.
  Для T-194/T-195: после тюнинга 7" перепроверить settle на полном стике yaw и при необходимости
  оформить отдельный допустимый порог/сценарий.
- **Racing roll/pitch 0.4** в Acro при фиксированном газе после release держит наклон (потеря
  подъёмной силы) и на 10 м даёт контакт с землёй/overflow в хвосте (не дефект паритета, а геометрия
  сценария); в T-193 Racing step roll/pitch = 0.2 и стартовая высота 40 м. В T-194 для ручных
  полётов 5"/7" Racing проверить 0.4/полные стики на реалистичных профилях высоты/газа.
- **Нормальные Racing-сценарии** дают 0 тиков overflow 0x95; интеграция overflow с реальными логами
  T-194 (Blackbox/CSV) остаётся на повторную приёмку (T-194), как и 3" класс (в T-193 добавлены
  5"/7" Racing per-class/tune round-trip; 3" покрыт unit/e2e/readback T-191).
- **CI:** реальный CR↔BF compare добавлен в `betaflight.yml` (Linux/Windows); локально CI-workflow не
  запускался (по правилу волны — один прогон CI на `main` после слияния). В `ci.yml` peer-бинаря нет,
  поэтому `flight_control_parity_compare_fast` штатно Skipped (77), self-test и parity fast зелёные.
- `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, пользовательские/незакоммиченные файлы и отчёты T-160
  не изменялись; `research/`, `include/mt_api/*` и `src/` не тронуты.
