# T-202 (F-2): выравнивание переходного процесса питания/моторов 7 Racing на respawn

Дата: 2026-12-27. Ветка: `fix/T-202-respawn-powertrain-parity` (от `main` 473123a,
включает T-200 replay и T-201 respawn reset).

## 1. Диагноз

### 1.1. Воспроизведение

Исходное расхождение T-194 F-2 (пиковые/переходные значения на respawn-переходах 7 Racing):

| Сегмент | CR, ibat_max / cell_min | BF, ibat_max / cell_min |
|---|---:|---:|
| `acro_7` | 287.5 А / 3.706 В·яч | 414.7 А / 3.518 В·яч |
| `axes_7` | 407.5 А / 3.512 В·яч | 264.8 А / 3.724 В·яч |

Свежее воспроизведение на `main` (T-201 уже применён), `mt_app --start-flight --autotest
--scenario autotest-acro --frames 3000` / `autotest-axes --frames 1900`, пресет
`drone_7_racing.json`, уровень `bando.mtlvl`, throttle-us 1380, логи в
`output/build/261227-t202-main/`:

| Сегмент | CR | BF |
|---|---:|---:|
| `acro_7` | 264.9 А / 3.500 В·яч (min vbat 21.00 В) | 414.7 А / 3.518 В·яч (min vbat 21.11 В) |
| `axes_7` | 233.0 А / 3.738 В·яч (min vbat 22.43 В) | 277.7 А / 3.724 В·яч (min vbat 22.34 В) |

### 1.2. Причины

1. **Неполный сброс переходного состояния PID/фильтров на respawn.**
   После T-201 BF host-HAL (`bf_host_on_respawn`) и cleanroom (`fc_on_respawn`),
   синхронно сбрасывали только I-term PID и ориентацию AHRS. При телепорте тела
   гироскоп получает скачок; накопленные P/I/D/F/Sum, предыдущий гироскоп D-терма,
   `previousPidSetpoint` и состояния фильтров гироскопа/D-терма/d_min/iterm relax/
   pterm-yaw не обнулялись. Это давало D/P-выброс моторных команд на первом тике
   после respawn, разный в CR и BF из-за остаточных числовых различий.

2. **Устаревшее переходное состояние powertrain.**
   Даже после синхронного сброса PID/фильтров (`fix2`) переходный процесс оставался
   разным: `cp_world`/`pt_world` сохраняли состояние моторов и ESC от момента до
   крэша (обороты/ток/угол моторов, FSM/скважность/демодуляция/таймеры ESC).
   Поскольку траектории CR и BF перед крэшем немного расходятся, устаревшее состояние
   различалось. На `acro_7` после `fix2` оставалось BF 414.3 А / 21.11 В против
   CR 326.7 А / 21.10 В. Полный `pt_reset()` не подходит: он сбросил бы SoC/заряд АКБ
   и разоружил ESC.

3. **Побочный эффект сброса throttle/anti-gravity LPF.**
   Попытка сбросить `throttle_lpf` и anti-gravity LPF на respawn давала ложный
   throttle-boost (~0.9) на первом тике. Эти фильтры оставлены с сохранением состояния
   (как до T-202); сбрасывается только переходное состояние контура, зависящее от
   гироскопа/PID.

## 2. Исправление

Production-код (CR и BF используют общую физику; BF изменён только необходимым
host-HAL патчем для синхронной семантики respawn; golden не менялись):

- `src/fc_sitl/patches/0039-host-hal-respawn-transient-reset.patch`:
  - `flight/pid.c`, `flight/pid.h`: добавлена `pidResetRespawnTransient()` —
    обнуляет P/I/D/F/Sum, `previousGyroRateDterm`, `previousRawGyroRateDterm`,
    `previousPidSetpoint`; переинициализирует фильтры через `pidInitFilters()`
    с сохранением/восстановлением `throttleLpf`, `antiGravityLpf`,
    `airmodeThrottleLpf1/2`; статики вынесены на уровень файла;
  - `target/SITL/fc_host.c`: `bf_host_on_respawn()` вызывает
    `imuSetAttitudeQuat()` + `pidResetRespawnTransient()` + `gyroInitFilters()`.
- `src/fc_sitl/fc_parity.c/.h`: добавлена `fc_parity_ctrl_reset_respawn()` —
  сбрасывает I-term, `prev_pid_setpoint`, `pid_sum`, gyro LPF1/2 и `gyro_out`,
  `prev_gyro_d`, D LPF1/2 и `d_out`, `iterm_lpf`, d_min range/lowpass и
  `d_min_percent`, `pterm_yaw_lpf`; `throttle_lpf` и anti-gravity LPF сохраняются.
- `src/fc_sitl/fc_cleanroom.c`: `fc_on_respawn()` вызывает
  `fc_parity_ctrl_reset_respawn()`.
- `src/fc_sitl/fc_betaflight.c`, `src/fc_sitl/bf_host/fc_sitl_ext.h`: обновлены
  комментарии семантики respawn.
- `include/mt_api/core_powertrain.h`: append-only объявление
  `void pt_respawn_reset(pt_world* w);` (ADR-043).
- `src/core/powertrain/pt_world.c`: реализация `pt_respawn_reset()` — обнуляет
  переходное состояние моторов (omega/current/theta/потери/ЭДС) и ESC
  (FSM → IDLE/DISARMED с сохранением `armed`, `reverse`, температур, счётчиков и
  `frames_ok/crc_errors/desync_count`; duty/dither/demag/таймеры/телеметрия → 0),
  сохраняет АКБ (SoC/RC-ветви/энергию/температуру), выставляет `ibat_a` на ток
  холостого хода и пересчитывает `PT_OUT_FLAG_ARMED`.
- `src/core/physics/cp_world.c`: в тике `CP_STATE_FLAG_RESPAWNED` после `cb_step`
  вызывается `pt_respawn_reset()` и состояние пересчитывается; одинаково для CR и BF.
- `docs/adr/ADR-043-powertrain-respawn-reset.md`, `docs/adr/README.md`: ADR на
  append-only расширение API.

## 3. Тесты

- `tests/unit/test_core_powertrain.c`: `test_respawn_reset()` — проверка нулевых
  rpm/erpm/duty/thrust/current, ESC IDLE, сохранения ARMED/SOC/vbat, повторной
  раскрутки моторов и безопасности `pt_respawn_reset(NULL)`. Результат:
  `checks=146 fails=0` (CR и BF).
- `tests/unit/test_fc_sitl.c`: `test_respawn_reset()` расширен T-202 — после
  гироскопа 3/-5/2 и второго respawn нет D/P-выброса моторов. Результат:
  `checks=381 fails=0` (CR), `checks=212 fails=0` (BF MSP).
- `tests/unit/test_flight_control_parity.c`: в `fp_metric` добавлены поля
  `resp_ticks/resp_vbat_min/resp_vbat_cell_min/resp_ibat_max/resp_motor_mean/
  resp_motor_spread/resp_motor_max/resp_dshot_max/resp_sat_ticks/resp_overflow_hits`;
  окно `RS_TRANS=480` тиков (60 мс) после каждого `fc_on_respawn()`; новые кейсы
  `r7_respawn5_roll_0.2`, `r7_respawn5_pitch_0.2`, `r7_respawn5_yaw_0.2`; JSON-поля
  и проверка `resp_ticks == RS_NCYC * RS_TRANS`.
- `tests/tooling/compare_flight_parity.py`: для `kind == 9` добавлены проверки окна
  respawn-перехода CR↔BF: `resp_ticks`, `resp_vbat_min ≤ 0.15 В`,
  `resp_vbat_cell_min ≤ 0.025 В`, `resp_ibat_max ≤ max(3.0; 10%)`,
  `resp_motor_mean/spread/max ≤ 0.03`, saturation, `dshot ≤ 64`, overflow ≤ 4;
  в строку вывода добавлены `rvbat`/`ribat`.
- `tests/tooling/test_flight_log_e2e.py`: для 7 Racing steady-окно полного газа
  исключает интервал `crash..respawn+250 мс` (T-202: это переходный процесс
  сброса моторов/ESC, а не установившийся полный газ). Допуски не изменялись;
  `min_cell_all > 3.30` по-прежнему проверяется по всем строкам
  (получено 3.322 В).

## 4. Прогоны и результаты

Фиксирующие логи после последней правки:
`output/build/261227-t202-final/{acro_7,axes_7}/{cleanroom,betaflight}/...`:

| Сегмент | CR | BF |
|---|---:|---:|
| `acro_7` | ibat_max 332.2 А @3027 мс, vbat_min 20.44 В, cell_min 3.407 В | ibat_max 326.7 А @3025 мс, vbat_min 20.39 В, cell_min 3.399 В |
| `axes_7` | ibat_max 328.3 А @16091 мс, vbat_min 21.56 В, cell_min 3.594 В | ibat_max 326.4 А @16038 мс, vbat_min 21.56 В, cell_min 3.594 В |

| Проверка | Команда | Результат |
|---|---|---|
| Релевантные ctest CR | `ctest --test-dir build\windows-clangcl-cleanroom -R "^(core_powertrain_unit|core_physics_unit|core_physics_refs|fc_sitl_unit|fc_sitl_bf_msp|flight_control_parity|compare_selftest|flight_log_e2e)$" --output-on-failure` | 6/6 passed (core_powertrain_unit, core_physics_unit, core_physics_refs, fc_sitl_unit, flight_control_parity 20.83 с, flight_log_e2e 15.11 с) |
| Релевантные ctest BF | та же команда для `build\windows-clangcl` | 7/7 passed (+ fc_sitl_bf_msp, flight_log_e2e 18.81 с) |
| CR↔BF comparator | `python tests\tooling\compare_flight_parity.py --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe` | `cases=95 checks_passed=1224 n/a=0 LevelA_fails=0 LevelB_fails=0` |
| comparator self-test | `python tests\tooling\test_compare_flight_parity.py --script tests\tooling\compare_flight_parity.py` | `checks=21 fails=0`, `ALL TESTS PASSED` |
| respawn5 filter | `python tests\tooling\compare_flight_parity.py --filter respawn5 --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe` | 5 cases, 169 checks, 0 fails; `r7_respawn5` mean ±0.5795/0.5808, yaw +0.5533/0.5544, rvbat 25.02/25.02, ribat 6.4/6.5 |
| unit powertrain CR/BF | `build\windows-clangcl-cleanroom\test_core_powertrain.exe`, `build\windows-clangcl\test_core_powertrain.exe` | `checks=146 fails=0` оба |
| unit physics CR | `build\windows-clangcl-cleanroom\test_core_physics.exe` | `checks=89 fails=0` |
| unit FC SITL CR | `build\windows-clangcl-cleanroom\test_fc_sitl.exe` | `checks=381 fails=0` |
| unit FC SITL BF MSP | `build\windows-clangcl\test_fc_sitl_bf_msp.exe` | `checks=212 fails=0` |
| check_deps | `python scripts\check_deps.py` | OK (14 модулей, граф ацикличен; WARN о путях-заглушках audio_synth/platform_fs штатные) |
| check_flags | `python scripts\check_flags.py --compile-commands build\windows-clangcl-cleanroom\compile_commands.json` | OK (32 детерминированных файла, clang-cl: 32) |
| check_symbols | `python scripts\check_symbols.py --build-dir build\windows-clangcl-cleanroom --platform windows` | OK (9 библиотек, 78089 инструкций, 30 объектов) |
| check_mojibake | `python scripts\check_mojibake.py` | OK (794 файла, бинарных пропущено: 140) |

Примечание: при полном параллельном прогоне `ctest --test-dir
build\windows-clangcl-cleanroom -LE "slow|level" -j 4` дополнительно упал
`render_stress_scene_test` (GPU/тайминговый флейк); при одиночном запуске
`ctest --test-dir build\windows-clangcl-cleanroom -R "^render_stress_scene_test$"
--output-on-failure` он прошёл (5.12 с). `flight_log_e2e` после правки окна
проходит в CR и BF.

## 5. Остаточные риски / что не закрыто

- **F-2 (локальный переход на respawn) закрыт**: на `acro_7` и `axes_7` пиковый ток,
  провал напряжения, моторные команды и насыщение в окне respawn совпадают CR↔BF в
  пределах T-193/T-194/T-192; golden-эталоны не менялись.
- **Долгосрочное хаотическое расхождение траекторий остаётся** (то же, что отмечено в
  T-201): в финальных логах `acro_7` число крэшей/respawn отличается (BF 15/16,
  CR 17/18), хотя локальные переходы на respawn согласованы. Это отдельная проблема
  F-1/T-201, не маскируется допусками T-202.
- После respawn под полным газом сброс моторов в 0 об/мин даёт короткий пусковой пик
  тока (в `flight_log_e2e` до 495 А, `cell_v_min` 3.322 В при критическом пороге
  3.30 В). Это физически ожидаемый переход; steady-окно теста корректно исключает
  crash/respawn, но запас до критического порога мал (0.022 В) — учитывать при
  дальнейших изменениях модели АКБ/ESC.
- `ADR-043` (append-only `pt_respawn_reset`) ожидает ревью оркестратора.
