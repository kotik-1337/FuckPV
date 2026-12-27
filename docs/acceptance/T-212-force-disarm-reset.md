# T-212 — Force disarm и полный сброс состояний при crash/respawn/restart

Ветка: `task/T-212-force-disarm-reset`; база: `main` `2bd0cd9`.

## Цель

Устранить сохранение ARM и переходного состояния FC после физического crash/respawn и
restart: немедленный force disarm (моторы/DShot 0, `arm_lock` до явного AUX low→high),
полный согласованный сброс PID/фильтров/RC/FF/throttle/AG/TPA/overflow/AHRS/IMU-состояния
в cleanroom (CR) и Betaflight host-HAL (BF), закрыть поведение приложения (события,
flight-log, replay, сценарии) и обновить тесты/компаратор.

Публичный ABI `include/mt_api/fc_sitl.h` не изменялся: добавлен приватный хук
`fc_force_disarm(struct fc_ctx *)` в `src/fc_sitl/bf_host/fc_sitl_ext.h`.

## Что сделано

### Приватный контракт и фасад

- `src/fc_sitl/bf_host/fc_sitl_ext.h` — объявлен `fc_force_disarm()`; обновлена семантика
  `fc_on_respawn()` (force disarm + полный сброс, MSP не рвётся).
- `src/stubs/fc_stub.c` — stub-реализация хука.
- `src/fc_sitl/fc_cleanroom.c` — `fc_force_disarm_state()`: `armed=0`, `was_armed=0`,
  `arm_lock=1`, снятие `FC_STATUS_ARMED`, моторы/DShot/RPM 0, `gyro_overflow=0`/
  таймер и сброс калибровки/контура; `fc_force_disarm()` и `fc_on_respawn()` используют
  общий helper; resync тика и новый ARM (rising edge AUX) также сбрасывают полное
  переходное состояние.
- `src/fc_sitl/fc_parity.h/.c` — `fc_parity_ctrl_reset_force_disarm()`: PID P/I/D/F/Sum,
  prev setpoint/gyro, фильтры gyro/dterm/notch/d_min/iterm-relax/pterm-yaw, RC-smoothing
  (PT3 setpoint/FF, rx_data, rc_command, cutoff/seed), feedforward prev-состояние,
  setpoint/rates, throttle/boost/AG/TPA, микшер; профиль/коэффициенты сохраняются.
  T-202-семантика `fc_parity_ctrl_reset_respawn()` сохранена для совместимости API.
- `src/fc_sitl/fc_betaflight.c` — `fc_force_disarm()`, `fc_on_respawn()` и resync тика
  используют `bf_force_disarm_state()`: host force disarm + `arm_lock=1`, armed/
  was_armed 0, статус без ARMED, hs/моторы 0; MSP-мост не разрывается.

### Betaflight host-HAL (патч 0040)

Новый патч `src/fc_sitl/patches/0040-host-hal-force-disarm-reset.patch`
(подключается автоматически glob'ом `prepare_betaflight.cmake`):

- `fc_host.c` — `bf_host_force_disarm()`: `disarm(DISARM_REASON_SWITCH)` при ARMED,
  `setArmingDisabled(ARMING_DISABLED_NOT_DISARMED)` до BOXARM low, `pidResetForceDisarm()`,
  `gyroResetState()`, `gyroInitFilters()`, `imuResetAttitudeState()`,
  `rcSmoothingReset()`, `resetYawAxis()`, обнуление host motor PWM/float/motor[];
  `bf_host_on_respawn()` = force disarm.
- `flight/pid.c/.h` — `pidResetForceDisarm()`: сброс pidData P/I/D/F/Sum,
  prevPidSetpoint, previousGyroRateDterm/Raw, `isTpaLowFaded`, `previousThrottle`,
  `previousSetpoint`, throttle/AG/airmode LPF; коэффициенты профиля сохраняются.
- `sensors/gyro.c/.h` — `gyroResetState()`: `overflowDetected/overflowTimeUs`,
  `yawSpinDetected/yawSpinTimeUs`, `gyro.sampleSum/sampleCount/gyroADCf`,
  `gyroFilteredDownsampled`; калибровка (gyroZero) сохраняется.
- `flight/imu.c/.h` — `imuResetAttitudeState()`: кватернион/rMat/углы через
  `imuSetAttitudeQuat`, Mahony integral `integralFBx/y/z`, headfree/offset.
- `fc/rc.c/.h` — `rcSmoothingReset()`: rcSmoothingData/PT3-состояния, авто-кадастр,
  SITL-посев, rawSetpoint/setpointRate/rcDeflection, feedforward prev/буферы.

Примечание: `disarm()` в BF штатно вызывает `blackboxFinish()`, т.е. force disarm
закрывает текущий `.bbl`; при новом ARM BF начинает новый лог. MSP/NVM/OSD не
затрагиваются.

### Приложение

- `src/app/mt_app.c`:
  - на фронте `CP_STATE_FLAG_CRASHED` — `fc_force_disarm()` (событие/лог
    `FORCE_DISARM reason=crash`), на `CP_STATE_FLAG_RESPAWNED` — `fc_on_respawn()`
    (идемпотентно) + окно синтеза AUX low для сценариев/replay;
  - `app_reset_flight()` и повторный scene commit после `fc_reset` — force disarm
    (первичный `fc_create` стартует без lock), сброс replay-маркеров
    (`replay_done/arm_tick/battery_applied`) и повторное применение АКБ replay;
  - flight-log: системный force disarm на crash/respawn не завершает полёт
    (`event=rearm` при AUX low→high, счётчики crash/respawn не сбрасываются,
    CSV-строки продолжаются с `armed=0`, t_ms без разрыва);
  - сценарии (`flight-log-cycle-crash/early-crash`, autotest, stage4) удерживают
    AUX low после crash/respawn и затем AUX high (явный re-arm); для cycle-crash
    hold увеличен до 5.0 с, чтобы успеть crash→respawn→re-arm;
  - replay: при crash/respawn синтезируется AUX low→high; при исчерпании source-span
    явное завершение `REPLAY_END`/`exit_flight`, даже если FC остался force-disarmed.

### Тесты и компаратор

- `tests/unit/test_fc_sitl.c` — `test_respawn_reset`: проверки force disarm, моторы/DShot 0,
  `arm_lock` блокирует AUX high, AUX low→high re-arm, сброс overflow latch, идемпотентность
  `fc_force_disarm`.
- `tests/unit/test_fc_sitl_bf_msp.c` — respawn/force_disarm через MSP-мост: ATTITUDE
  по-прежнему ровный и мост жив; disarmed/моторы 0/arm_lock; re-arm с низким газом (BF
  mincheck).
- `tests/unit/test_flight_control_parity.c` — `sim_respawn` и `overflow_boundary_t204`
  обновлены под явный AUX low→high re-arm; kind 9 метрики: `resp_disarmed_ticks`,
  `resp_rearm_ticks`, `resp_motor_zero_max`, окно T-202 после нового ARM.
- `tests/tooling/compare_flight_parity.py` — kind 9: проверки disarmed после respawn,
  rearm delay (допуск 64 тика на RX-кадр BF), motors/DShot 0 while disarmed; hover
  throttle для kind 9 допуск 12 мкс (latency RX-кадра BF при re-arm).
- `tests/tooling/test_flight_log_e2e.py` — t209-селекторы учитывают armed/re-arm
  установление; 7racing-cut — 3000 кадров до устойчивой отсечки; cycle/early-crash
  проверяют непрерывность t_ms и события.
- `tests/tooling/test_flight_replay_e2e.py` — контракт статуса допускает `0x80`
  (disarmed+overflow latch во время crash), `0x81`, `0x01`, `0x00`.

## Проверки (локально, Windows x64, clang-cl 23.1.3)

- Cleanroom (`build/windows-clangcl-cleanroom`):
  - `test_fc_sitl.exe` → PASS (409 checks, 0 fails)
  - `test_flight_control_parity.exe` (full) → PASS (105 cases, 388 checks, 0 fails)
  - `test_flight_control_e2e.exe` → PASS (226 checks, 0 fails)
  - `ctest -R "flight_log_e2e|flight_replay_e2e"` → PASS (2/2)
  - `ctest -R "fc_sitl_unit|fc_parity_unit|flight_control_e2e|app_flight_log_unit|app_flight_replay_unit|flight_control_parity_compare_selftest|det_hover_fc"` → PASS
- Betaflight (`build/windows-clangcl`, патч 0040 применён prepare_betaflight):
  - `test_fc_sitl_bf_smoke.exe` → PASS (ctest)
  - `test_fc_sitl_bf_msp.exe` → PASS (231 checks, 0 fails)
  - `test_flight_control_parity.exe` (full) → PASS (105 cases, 492 checks, 0 fails)
  - `test_flight_control_e2e.exe` → PASS (226 checks, 0 fails)
  - `det_hover_bf` → PASS; `det_hover_fc` → PASS (golden `hover_fc/hover_bf` не менялись)
- Parity comparator CR↔BF:
  - full: `cases=105 checks_passed=1402 n/a=0 LevelA_fails=0 LevelB_fails=0`
  - fast: `cases=37 checks_passed=515 n/a=0 LevelA_fails=0 LevelB_fails=0`
- `git diff --check` → OK
- `python scripts/check_mojibake.py` → OK (818 файлов, бинарных пропущено: 140)

## Ограничения и открытые вопросы

- Проверка реального GUI/Betaflight Configurator на Windows не выполнялась (MSP-путь
  покрыт юнит/e2e тестами `test_fc_sitl_bf_msp`).
- Собраны и проверены только Windows x64 cleanroom/betaflight; x86/WASM/ARM64 не
  пересобирались в этой сессии.
- Политика калибровки: CR по T-126 перекалибровывается на новом ARM после force disarm;
  BF сохраняет gyroZero (калибровка сенсора). Это отражено как принятая асимметрия,
  паритет контура проверен comparator'ом.
- `pt_respawn_reset` (powertrain/ESC armed flag) не менялся: FC выдаёт DShot 0/disarmed,
  физический ESC-флаг и АКБ/SoC/отсечка сохраняются на respawn (T-202/ADR-043).
- Golden/replay fixtures не перегенерировались: `hover_fc/hover_bf` детерминизм прошёл
  без изменений; в replay-логах появились `armed=0`/rearm и события force disarm, тесты
  обновлены под новую семантику.
