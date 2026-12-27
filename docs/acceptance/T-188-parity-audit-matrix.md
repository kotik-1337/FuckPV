# T-188 — Этап 2: аудит и матрица фактического профиля управления CR↔BF

**Дата:** 2026-12-26  
**Задача:** T-188 (Этап 2 приёмки T-160, запрос PO 2026-12-26)  
**Ветка:** `task/T-188-parity-audit-matrix`, база `caf9620` (`task/T-160-long-autotests`), submodule `third_party/betaflight` — `77d01ba3b` (Betaflight 4.5.1)  
**Статус:** аудит выполнен; production-код в T-188 не изменялся (исправления — T-189/T-190/T-191); расширены регрессионные тесты. **T-189:** пункты профиля управления исправлены, см. §8. **T-190:** микшер/airmode-off, RC trim/deadband, DShot/RPM и GYRO_OVERFLOW/0x95 исправлены, см. §9 (матрица обновлена в ветке T-190).
**Связанные отчёты:** `docs/acceptance/T-160-flight-acceptance-stage1.md`, `docs/acceptance/T-160-manual-logs-analysis.md`, `docs/acceptance/T-160-racing-logs-powertrain-analysis.md`, `docs/acceptance/T-160-autotest-long-analysis.md`.

## 1. Источники истины и метод

- **CR parity profile:** `src/fc_sitl/fc_parity.c/.h` (дефолты `fc_parity_default()`), `src/fc_sitl/fc_cleanroom.c` (сборка профиля и шаг контроллера).
- **BF host-HAL / PG:** `src/fc_sitl/fc_betaflight.c`, `src/fc_sitl/bf_host/fc_parity_bf_defaults.h`, `src/fc_sitl/bf_host/bf_host.h`, патчи `src/fc_sitl/patches/0031-fc-parity-profile-pg.patch` (маппинг профиля в PG), `0032-host-hal-parity-airmode-switch.patch`, `0017-host-hal-msp-cli-crsf-dshot.patch`, `0024-fc-rc-smoothing-sitl-seed.patch`, `0007-host-hal-fc-host.patch`.
- **Исходники Betaflight 4.5.1:** `third_party/betaflight/src/main/flight/pid.c/.h`, `pid_init.c`, `mixer.c`, `mixer_init.c`, `fc/rc.c`, `pg/rx.c`, `pg/motor.c`, `sensors/gyro.c/.h`, `sensors/gyro_init.c`, `sensors/gyro_filter_impl.c`, `config/feature.c`, `config/simplified_tuning.c`.
- **Фактические BF-логи:** заголовки `flight.bbl` из `output/cr-bf-2026-12-24/betaflight/output/logs/20261224-172301/flight.bbl` и `output/fucking_logs/betaflight/output/logs/20261226-120049-7r-base-and-freestyle/flight.bbl`; сводки T-160.
- **Проверка «профиль → PG → readback»:** `tests/unit/test_fc_sitl_bf_smoke.c` (Betaflight-сборка), расширен в T-188.

Статусы: **OK** — поведение/значение совпадает (с учётом документированной разницы кодирования enum); **DIFF** — подтверждённое расхождение; **DIFF_MINOR** — подтверждённое, но при текущих rates не влияющее на полёт; **UNKNOWN** — не проверено/зависит от конфигурации и требует отдельной проверки в T-189/T-190.

## 2. Матрица фактического профиля

### 2.1 PID, rates, expo, лимиты, FF, D_MIN, TPA, iterm_relax, anti-gravity, throttle boost

| Параметр | Источник истины BF | Факт CR | Факт BF | Ожидание | Статус | Доказательство | Влияние / задача |
|---|---|---|---|---|---|---|---|
| Rates type | BF `RATES_TYPE_ACTUAL` | `rates_type=0` (ACTUAL) | PG `rates_type=RATES_TYPE_ACTUAL`; BBL `rates_type:3` (BF enum) | ACTUAL у обоих | **OK** | `fc_parity.c:47`, `fc_host` patch 0031:78–80, `test_fc_sitl_bf_smoke.c` readback | — |
| RC rate / rate / expo | BF дефолты `rc_rate=7`, `rate=67`, `expo=0` | `7/67/0` на всех осях | PG `rcRates=7`, `rates=67`, `rcExpo=0`; BBL `rc_rates:7,7,7`, `rates:67,67,67`, `rc_expo:0,0,0` | Совпадает | **OK** | `fc_parity.c:48–53`, patch 0031:84–87, `flight.bbl` | — |
| Rate limit | BF CLI max `1998` dps (`SETPOINT_RATE_LIMIT_MAX`) | Профиль и CR-кламп `1998` dps (T-189; было `2000`) | PG readback `1998` dps; BBL `rate_limits:1998,1998,1998` | Одинаково | **OK (T-189)** | `fc_parity.c:52`, patch 0031:88–89, `third_party/betaflight/src/main/fc/rc.c:161–163`, `test_fc_parity.c`, `test_fc_sitl_bf_smoke.c` | T-189: выровнено на BF cap 1998; валидация 200..1998 |
| PID P | BF 4.5.1 roll/pitch/yaw `45/47/45` | `45/47/45` | PG `45/47/45`; BBL `rollPID:45,80,40`, `pitchPID:47,84,46`, `yawPID:45,20,0` | Совпадает | **OK** | `fc_parity.c:54–56`, `pid.h:62–64`, patch 0031:93–96 | — |
| PID I | BF stock yaw I=`80`; профиль паритета T-146 задаёт yaw I=`20` для обоих FC | `80/84/20` | PG `80/84/20`; BBL `yawPID:45,20,0` | Осознанное общее отклонение от stock BF (T-146), не CR↔BF | **OK (joint T-146)** | `fc_parity.c:57–63`, `fc_parity_bf_defaults.h:35–39`, patch 0031:94 | Не считать расхождением CR↔BF; пересматривать только вместе |
| PID D | BF `40/46/0` | `40/46/0` | PG `40/46/0`; BBL `rollPID/pitchPID/yawPID` | Совпадает | **OK** | `fc_parity.c:64–66`, `pid.h:62–64` | — |
| PID FF | BF `120/125/120` | `120/125/120` | PG `120/125/120`; BBL `ff_weight:120,125,120` | Совпадает | **OK** | `fc_parity.c:67–69`, patch 0031:97 | — |
| Масштабы PID/FF | BF `PTERM=0.032029`, `ITERM=0.244381`, `DTERM=0.000529`, `FEEDFORWARD=0.013754`; yaw I `*2.5` | Те же константы, yaw I `*2.5` | Те же константы | Совпадает | **OK** | `fc_parity.c:12–15,910–913`, `pid.h:44–50`, `pid_init.c:275–284` | — |
| D_MIN / gain / advance | BF `30/34/0`, gain `37`, advance `20` | `30/34/0`, `37`, `20` | PG `30/34/0`, `37`, `20`; BBL `d_min:30,34,0`, `d_max_gain:37`, `d_max_advance:20` | Совпадает | **OK** | `fc_parity.c:70–72,95–96`, `pid.c:187–189`, patch 0031:98–100,128–129 | — |
| D_MIN setpoint factor | BF берёт `getFeedforward(axis)` (сглаженный FF) | Берёт `ff_smoothed[axis]` | То же | Совпадает | **OK** | `fc_parity.c:937`, `pid.c:1010–1015,1038`, `rc.c:94–100` | — |
| `iterm_relax` | BF enum `OFF=0, RP=1, RPY=2, RP_INC=3, RPY_INC=4`; default `RP=1` | ADR enum `0 off, 1 RP, 2 RP_INC, 3 RPY, 4 RPY_INC`; `1` = RP; применяется к roll/pitch | Patch 0031 маппит ADR↔BF биекцией `{0,1,3,2,4}` (включая RPY_INC); PG numeric `1` = BF RP; BBL `iterm_relax:1` | RP у обоих; без потерь | **OK** | `fc_parity.c:73,919–930`, `pid.h:112–119`, patch 0031:101–116,214–216, BBL, `test_fc_parity.c`, `test_fc_sitl_bf_smoke.c` | T-189: расширен RPY_INC=4; INC-семантика приведена к BF |
| `iterm_relax_type` | BF enum `GYRO=0, SETPOINT=1`; default `SETPOINT=1` | `0` = SETPOINT; CR реализует setpoint-фактор | Patch 0031 маппит ADR `0 → PG 1`; BBL numeric `iterm_relax_type:1` = **SETPOINT**; readback возвращает ADR `0` | SETPOINT у обоих | **OK** | `fc_parity.c:74,900–901`, `pid.h:121–125`, patch 0031:101–108,204–206, BBL, `test_fc_sitl_bf_smoke.c` | Подозрение «1 vs 0» — ложное, разница нумерации enum; поведение совпадает |
| `iterm_relax_cutoff` | BF default `15` Hz | `15` Hz | PG `15`; BBL `iterm_relax_cutoff:15` | Совпадает | **OK** | `fc_parity.c:75`, `pid.c:158–160`, patch 0031:108 | — |
| TPA mode | BF enum `TPA_MODE_PD=0, TPA_MODE_D=1`; default `D=1` | `0` = D (CR умножает только D-терм на `tpa_factor`) | Patch 0031 маппит ADR `0 → PG 1`; BBL numeric `tpa_mode:1` = **TPA_MODE_D**; readback возвращает ADR `0` | D-only у обоих | **OK** | `fc_parity.c:76,927–944`, `pid.h:73–75`, `pid.c:221,794–795`, patch 0031:101–109,208, BBL | Подозрение «1 vs 0» — ложное, разница нумерации enum |
| TPA rate / breakpoint / low | BF `65% @1350`, low `20% @1050`, `low_always=0` | `65/1350/20/1050/0` | PG те же; BBL `tpa_rate:65`, `tpa_breakpoint:1350`, `tpa_low_rate:20`, `tpa_low_breakpoint:1050`, `tpa_low_always:0` | Совпадает | **OK** | `fc_parity.c:77–81`, `pid.c:221–229`, `pid_init.c:428–435`, patch 0031:110–114 | — |
| Anti-gravity | BF feature `FEATURE_ANTI_GRAVITY` включён по умолчанию; gain `80`, cutoff `5`, p_gain `100` | Флаг default=on; `80/5/100`, формулы совпадают | Feature default on (`feature.c:35`), PG `80/5/100`; BBL `anti_gravity_gain:80`, `anti_gravity_cutoff_hz:5`, `anti_gravity_p_gain:100` | Включено у обоих | **OK** | `fc_parity.c:82–85,812–828,883`, `feature.c:35`, `pid.c:142,219–220,298–317,844–853`, `pid_init.c:323–324`, patch 0031:115–118, BBL | Readback возвращает флаг `ON`, а не `DEFAULT`; эффективно совпадает |
| Throttle boost | BF `throttleBoost = throttle_boost * 0.1` (5 → **0.5**), cutoff `15` Hz | `throttle_boost_pct=5`, множитель `0.1*pct` (5 → **0.5**; T-189; было `0.01*pct` → 0.05) | PG `throttle_boost=5`, cutoff `15`; в BF множитель `0.5` | Один и тот же коэффициент boost | **OK (T-189)** | `fc_parity.c:111–113,987–992`, `fc_parity_throttle_boost_factor`, `pid_init.c:316–318`, `mixer.c:660–664`, `pid.h:169`, patch 0031:135–139, `test_fc_parity.c` | T-189: точная BF-семантика 0.1*pct; числовой тест pct=0/5/100 |
| Feedforward smooth/jitter/boost/max_rate | BF `25/7/15/90`; smooth factor `1-0.01*25=0.75`, boost factor `0.1*15=1.5`, max rate limit `90` (без /100) | `25/7/15/90`; те же формулы (0.75, 1.5, 90) | PG те же; BBL `feedforward_smooth_factor:25`, `feedforward_jitter_factor:7`, `feedforward_boost:15`, `feedforward_max_rate_limit:90` | Совпадает | **OK** | `fc_parity.c:101–104,626–681`, `pid_init.c:415–424`, `rc.c:499–626`, patch 0031:131–134, BBL | Transition/averaging в BF default off; CR их не реализует — см. «UNKNOWN» ниже |
| PID sum limits / I-term / windup / yaw LPF | BF `pidSumLimit=500`, yaw `400`, `itermLimit=400`, windup `85`, yaw LPF `100` | Те же | PG те же; BBL `pidsum_limit:500`, `pidsum_limit_yaw:400`, `iterm_windup:85`, `yaw_lowpass_hz:100` | Совпадает | **OK** | `fc_parity.c:105–109,919,953`, `pid.c:131–136,154`, patch 0031:119–123, BBL | — |

### 2.2 Фильтры, RC, микшер, моторы, DShot, overflow

| Параметр | Источник истины BF | Факт CR | Факт BF | Ожидание | Статус | Доказательство | Влияние / задача |
|---|---|---|---|---|---|---|---|
| Gyro LPF1 dynamic | BF default `250…500 Hz`, expo `5`, тип PT1; `downsampleFilterEnabled` включает LPF2 | `250/500/5`, PT1 dyn LPF, LPF2 применяется последовательно | PG `250/500/5`, LPF2 `500`, типы PT1; BBL `gyro_lpf1_type:0` (PT1), `gyro_lpf1_dyn_hz:250,500`, `gyro_lpf1_dyn_expo:5`, `gyro_lpf2_type:0`, `gyro_lpf2_static_hz:500` | Совпадает | **OK** | `fc_parity.c:87–90,770–792,863–867`, `gyro.h:43–45`, `gyro.c:105–134`, `gyro_init.c:246–268`, `gyro_filter_impl.c:38–40,59–62`, patch 0031:141–151 | T-189: в parity apply simplified_gyro/dterm/pids выключены; фильтры защищены от перезаписи CLI/MSP, readback проверен smoke-тестом |
| D-term LPF1/2 | BF default dyn `75…150 Hz`, expo `5`, LPF2 `150 Hz`, PT1; static LPF1 `75` | `75/150/5`, LPF2 `150`, PT1 | PG те же; BBL `dterm_lpf1_type:0`, `dterm_lpf1_dyn_hz:75,150`, `dterm_lpf1_dyn_expo:5`, `dterm_lpf2_static_hz:150` | Совпадает | **OK** | `fc_parity.c:91–94,868–870`, `pid.h:67–69`, `pid.c:169–178`, patch 0031:124–127, BBL | — |
| Notch / RPM filters | BF default notches `0`; RPM filter выключен (`rpm_filter_harmonics=0`, `dshot_bidir:0`) | Notch/RPM в CR не реализованы | Notch `0`; BBL `gyro_notch_hz:0,0`, `rpm_filter_harmonics:0`, `dshot_bidir:0` | По умолчанию оба выключены | **OK (default)** | `fc_parity.c` (нет фильтров), BBL, patch 0017:770–782 | При включении RPM/notch через конфиг CR не сможет повторить — вне текущего профиля |
| RC center / deadband | BF `midrc=1500`, `mincheck=1050`; `rcControlsConfig()->deadband=0`, `yaw_deadband=0`; BBL `deadband:0` | `rc_center_us=1500`, `rc_deadband_us=2` мкс, `mincheck=1050`, trim `0` | Host CRSF: `midrc=1500`, snapping центра `±2 мкс` до 1500 **до** 11-битного CRSF-кодирования; BF PG deadband остаётся `0` | Эффективный мёртвый центр ±2 мкс, центр 1500 у обоих | **OK (CRSF, trim=0)** | `fc_parity.c:113–121,596–615`, `fc_parity_bf_defaults.h:89–97`, patch 0031:30–38,153–156, `pg/rx.c:90–91,105–111`, BBL | Механизм разный: BF PG deadband=0, снап делает host-HAL на CRSF; при не-CRSF RX поведение разойдётся — T-190 |
| RC trim | Профиль trim `0`; host применяет trim к CRSF-кадрам | Применяет `rc_trim_us` к `rc_us` до дедбенда | В `host_crsf_send_frame` trim берётся по индексу `ch < 3 ? ch : 0` (для AETR ch2 — throttle, а не yaw) | При нулевом trim совпадает | **UNKNOWN (nonzero trim)** | `fc_parity.c:601`, `fc_parity_bf_defaults.h:94`, patch 0031:32–35 | Латентный баг индекса trim при ненулевом trim/yaw; T-190 |
| RC 11-bit квантование | BF принимает CRSF 11 бит | CR получает исходные `rc_us` без квантования | BF host кодирует/декодирует CRSF (шаг ~0.62 мкс; центр снапится ±2 мкс); после снапа остаётся квантование стиков вне deadband | Нулевой центр и близкие стики; малая разница на краях | **DIFF_MINOR (quant)** | patch 0031:30–40, `rc.c:691–709`, T-160 stage1 §3.3 | Малый фазовый/амплитудный эффект; учесть в тестах/допусках T-190 |
| RC smoothing / feedforward | BF `rc_smoothing_mode=1`, auto factor `30` (rpy+throttle), cutoff auto `0`, PT3; feedforward smoothing/boost/jitter | Те же параметры; PT3-фильтры, авто-кадастр 15 Гц min, seed состояний в первом кадре | PG те же; patch 0024 в SITL (`FC_SITL_VIRTUAL_CLOCK`) сидит PT3 состояния первым входом; BBL/`test_fc_sitl_bf_rc_smoothing` подтверждают отсутствие провала газа на 1 с | Совпадает в SITL-сборках | **OK** | `fc_parity.c:99–104,683–768`, `pg/rx.c:105–111`, `rc.c:296–488`, patch 0024:36–52, patch 0031:157–162 | Seed включён только в SITL-патче BF; реальный BF без патча сохраняет upstream-поведение — вне паритета SITL |
| RC timing / loop | 8 кГц (`loop_rate_hz=8000`), CRSF 250 Гц | 8 кГц тик, RX-кадр каждые 32 тика (250 Гц) | `targetLooptime=125 us`, RX CRSF 250 Гц; scheduler host-HAL | Одинаковая сетка 8 кГц / 250 Гц | **OK (configured)** | `mt_sim_fc.c:35,103–105`, `fc_cleanroom.c:882–889`, `fc_parity.c:492–493`, `fc_betaflight.c:447–457` | Фазовый джиттер scheduler BF vs простой делитель CR не измерялся — UNKNOWN, проверить в T-190 |
| Throttle map / endpoints | BF `mincheck=1050`, `maxthrottle=2000`, `minthrottle=1070`, `mincommand=1000`; `thrMid8=50`, `thrExpo8=0` | `mincheck=1050`, `maxthrottle=2000`, `minthrottle=1070`, `mincommand=1000`; линейная карта | PG те же; BBL `minthrottle:1070`, `maxthrottle:2000`, `motorOutput:1070,2000`, `thr_mid:50`, `thr_expo:0`; `test_fc_sitl_bf_smoke` таблица газа | Совпадает (допуск 1–2 мкс на INT PWM) | **OK** | `fc_parity.c:113–122,481–486,617–623`, `pg/rx.c:90–92`, `pg/motor.c:61–76`, `rc.c:710–725,781–787`, patch 0031:164–167, `test_fc_sitl_bf_smoke.c:731–758` | Таблица подтверждена тестом BF; CR использует ту же формулу |
| Motor idle / range | BF `minthrottle-mincommand = 70/1000 = 0.070`, `max-min = 930/1000 = 0.930` | `motor_idle=0.070`, `motor_range=0.930` | PG/readback `0.070/0.930`; BBL endpoints | Совпадает | **OK** | `fc_parity.c:117–118`, `fc_parity_bf_defaults.h:93–94`, patch 0031:164–167,255–256, `test_fc_sitl_bf_smoke.c:598–602` | BF моторный выход квантуется в целые мкс (`int16_t`) — см. DShot |
| Mixer QUADX / motor order | BF `mixerQuadX`: RR, FR, RL, FL; facade переставляет в контракт FR,RL,FL,RR | CR `rows` для FR,RL,FL,RR | PG `MIXER_QUADX`; BBL `mixer_type:LEGACY`; mapping и знаки совпадают с `mixer_init.c:72–77` | Совпадает | **OK** | `fc_parity.c:965–983`, `fc_betaflight.c:895,944–956`, `mixer_init.c:72–77`, `test_flight_control_parity` (знаки осей) | — |
| Airmode-off mix scaling | BF `applyMixerAdjustment` при `MIXER_LEGACY`: throttle<0.5 → factor `scaleRangef(throttle,0,0.5,0.5,1)=0.5+throttle`, нормализация mix при range>1, clamp throttle | CR: при `throttle<0.5` factor `0.5+throttle`, при range>1 `factor/=range`, clamp throttle | BF build по умолчанию `disable_airmode=1` → `FEATURE_AIRMODE` снят; `mixer_type=LEGACY`; формула `applyMixerAdjustment` совпадает с CR | Совпадает при default-профиле | **OK (default)** | `fc_parity.c:986–999`, `mixer.c:571–600,735–749`, `fc_betaflight.c:60–63,524`, patch 0032, BBL `mixer_type:LEGACY` | Профильный флаг `airmode_off_mix_scaling` в PG не пишется; `mixer_type` не форсируется при apply — при смене через NVM/CLI возможен дрейф (**UNKNOWN**, T-190) |
| DShot / motor output | BF в SITL использует PWM-мок (`PWM_TYPE_STANDARD` + `useUnsyncedPwm`), реальный DShot bit-bang/DMA не моделируется; фасад синтезирует 11-бит DShot | CR: `dshot=floor(motor_cmd*2047+0.5)`, `motor_cmd` float | BF: `motor_cmd = pwm_int16 * 0.001` (усечение до 1 мкс), затем `dshot=floor(cmd*2047+0.5)`; PG `dshot_bidir:0`, `rpm_filter_harmonics:0`; BBL | Одинаковая формула DShot; допуск по квантованию | **DIFF/UNKNOWN (quant)** | `fc_parity.c:303–312`, `fc_betaflight.c:944–957`, `fc_cleanroom.c:148–158,584–587`, patch 0017:770–782, patch 0031:273–278, BBL | BF PWM-путь и int16-усечение дают отставание/дискретизацию относительно float CR; транспорт DShot не эмулируется — T-190 |
| Motor RPM / ESC telemetry | BF `out->motor_rpm` из DShot telemetry/RPM filter (`hs.dshot_rpm`); при `enable_dshot_telemetry=0` (default конфиг) — 0 | CR синтезирует `motor_rpm = motor_cmd * 26000` всегда | BF при default `enable_dshot_telemetry=0` → `dshot_rpm=0`; BBL `rpm_filter_harmonics:0` | Не определено; сейчас расходятся | **DIFF** | `fc_cleanroom.c:55,585–587`, `fc_betaflight.c:514–515,994`, `bf_host.h:310`, patch 0017:773–781, `mt_sim_fc.c` (enable_dshot_telemetry не задан => 0) | Влияет на `fc_outputs.motor_rpm`/OSD/телеметрию; T-190 |
| GYRO_OVERFLOW / статус `0x95` | BF: флаг `FC_STATUS_GYRO_OVERFLOW = 1<<7`, устанавливается фасадом при `bf_host_imu_status() & 1` (IMU-модель: любая ось > `0.98*FSR`); BF internal `gyroOverflowDetected()` имеет свои пороги 97.5%/92.5% counts и обнуляет PID | CR **никогда** не выставляет `FC_STATUS_GYRO_OVERFLOW`; FSR-насыщение/overflow не отслеживается | BF-логи содержат `0x95 = ARMED(0x1)+BLACKBOX_ACTIVE(0x4)+MSP_CONNECTED(0x10)+GYRO_OVERFLOW(0x80)` (894/11/146/265/38/261 сэмплов в T-160 отчётах); CR `0x95` не встречается | Флаг overflow и реакция на него должны быть согласованы | **DIFF (major)** | `include/mt_api/fc_sitl.h:108–115`, `fc_betaflight.c:969–987` (978–980), `bf_imu_model.c:507–515`, `fc_cleanroom.c:908–912`, `docs/acceptance/T-160-manual-logs-analysis.md:44`, `T-160-autotest-long-analysis.md:26–35,73` | CR не знает о переполнении; BF внутренний `gyroOverflowDetected()` и флаг фасада — два разных механизма; T-190 |

### 2.3 Per-class профиль и tune

| Параметр | Факт | Статус | Доказательство | Влияние / задача |
|---|---|---|---|---|
| PID/rates по классам 3"/5"/7" | **T-191:** явный per-class профиль (PID/rates/FF/D_MIN/TPA/фильтры) выбирается по классу из геометрии пресета (канонический `board.craft_name` `FuckPV 3in/5in/7in`); 5" — прежний baseline `45/47/45`, `80/84/20`, `40/46/0`, FF `120/125/120`, D_MIN `30/34/0`, rates `7/67/0`; 3" — `7/60/0`, PID `50/52/50`, `82/86/22`, `42/48/0`, FF `125/130/125`, D_MIN `32/36/0`, TPA 60%, D-term 80/160/5 (LPF2 160); 7" — `7/55/0`, PID `50/52/48`, `90/95/25`, `45/50/0`, FF `130/135/130`, D_MIN `35/40/0`, TPA 60%, gyro 200/400/5 (LPF2 400), D-term 70/140/5 (LPF2 140). Значения — базовая раскладка механизма до тюнинга T-195 | **OK (mechanism, T-191)** | `src/fc_sitl/bf_host/fc_parity_class.h`, `fc_parity.c` (`fc_parity_default_for_class`), `fc_parity_bf_defaults.h`, `mt_sim_fc.c`, `fc_cleanroom.c`, `fc_betaflight.c`; тесты `test_fc_parity`, `test_flight_control_e2e`, `test_fc_sitl_bf_smoke` | T-191: одинаковый профиль класса применяется CR и BF; финальные значения — T-195 |
| `cfg.tune` | **T-191:** legacy-tune (ADR-031) применяется одинаково в CR и BF к выбранному профилю класса через общий `fc_parity_apply_legacy_tune()`: ненулевое поле — относительный множитель к legacy-дефолту (PID/FF ×, gyro/D-term LPF ×), нулевое — без изменений; приложение больше не обнуляет tune поверх адаптера (базовый default tune=0); BF валидирует tune как CR | **OK (T-191)** | `src/fc_sitl/fc_parity_tune.h`, `fc_cleanroom.c`, `fc_betaflight.c`, `src/app/mt_sim_fc.c`, `src/app/mt_app.c`; тесты `test_fc_parity`, `test_flight_control_e2e`, `test_fc_sitl_bf_smoke` | При нулевом tune оба FC на одном профиле класса; ненулевой tune даёт одинаковый результат (проверено round-trip PG) |

## 3. Подтверждённые и опровергнутые подозрения

**Подтверждено кодом/логами:**
1. **`throttle_boost` — реальное 10-кратное расхождение коэффициента:** CR `0.01*pct = 0.05` против BF `0.1*pct = 0.5` (`fc_parity.c:961–963` vs `pid_init.c:317`, `mixer.c:663`). Параметры PG (`throttle_boost=5`, cutoff 15) совпадают; расходится формула. **Исправлено в T-189:** CR использует `0.1*pct` (5 → 0.5).
2. **`rate_limit`:** профиль CR `2000`, BF CLI/PG `1998` (патч 0031 клампит). **Исправлено в T-189:** профиль/CR-кламп/валидация = `1998` (200..1998).
3. **`GYRO_OVERFLOW`/статус `0x95`:** CR не устанавливает бит `FC_STATUS_GYRO_OVERFLOW` и не моделирует насыщение FSR; BF выставляет его по IMU-модели >0.98 FSR; в BF-логах `0x95` присутствует, в CR — нет.
4. **DShot/ESC/motor output:** BF SITL использует PWM-мок и `int16_t` мкс-квантование, DShot-значение синтезируется фасадом; CR работает с float `motor_cmd`; `motor_rpm` в CR синтетический (`cmd*26000`), в BF — из DShot telemetry/RPM filter (по умолчанию 0).
5. **RC/trim:** эффективный центральный deadband ±2 мкс в BF реализован только в CRSF-энкодере host-HAL, а не в PG (`debug`/BBL `deadband:0`); CR применяет deadband напрямую. CRSF 11-бит квантование даёт шаг ~0.62 мкс. В host-HAL trim для каналов `>=3`/AETR ch2 использует индекс `ch<3 ? ch : 0` — латентное расхождение при ненулевом trim.
6. **Airmode-off/mixer:** в default-профиле поведение совпадает, но `mixer_type` и флаг `airmode_off_mix_scaling` не закреплены в PG apply/readback — при изменении через NVM/CLI возможен дрейф.
7. **Единый 5" профиль для 3"/5"/7" и обнуление/игнорирование `tune`** — подтверждено пресетами и кодом; **исправлено в T-191** (per-class профиль по каноническому `craft_name` и общее применение legacy `tune` в CR/BF, см. §10).

**Опровергнуто (ложные подозрения из этапа 1):**
- **`iterm_relax_type=1` в BF против `0` в профиле:** BF enum имеет `ITERM_RELAX_GYRO=0, ITERM_RELAX_SETPOINT=1` (`pid.h:121–125`), патч 0031 маппит ADR `0` (SETPOINT) → PG `1` (SETPOINT), readback возвращает ADR `0`; BBL `iterm_relax_type:1` — это **SETPOINT**, а не GYRO. CR реализует setpoint-фактор. **Поведение совпадает, расхождения нет.**
- **`tpa_mode=1` в BF против `0` в профиле:** BF enum `TPA_MODE_PD=0, TPA_MODE_D=1` (`pid.h:73–75`), патч маппит ADR `0` (D) → PG `1` (D); BBL `tpa_mode:1` — это **D-only**. CR применяет TPA только к D-терму. **Поведение совпадает, расхождения нет.**
- **`iterm_relax=1`:** BF `RP=1`, профиль `1=RP`; совпадает (BBL `iterm_relax:1`).

## 4. Неизвестное / требует проверки в T-189/T-190

- **BF internal `gyroOverflowDetected()` против флага фасада:** порог фасада `0.98*FSR` из `bf_imu_model.c:514`; драйвер BF считает overflow по counts (`31980/32768 = 97.5%`, reset `92.5%`) и обнуляет PID (`pid.c:1139–1150`). Нужно проверить, срабатывает ли `gyroOverflowDetected()` в host-HAL от vSPI-данных синхронно с `FC_STATUS_GYRO_OVERFLOW`, и какая семантика нужна для паритета.
- **Scheduler timing BF vs CR:** настроенная сетка 8 кГц/250 Гц совпадает, но фазовый джиттер scheduler host-HAL и задержки задач относительно простого делителя CR не измерялись.
- **Custom-поля профиля (T-189, частично исправлено):** `iterm_relax RPY_INC` (ADR 4 ↔ BF 4) больше не теряется при readback (биекция `{0,1,3,2,4}`); диапазоны `tpa_rate_pct`/`tpa_low_rate_pct` сужены до BF `TPA_MAX=100`, `rc_smoothing_*cutoff` — до `0..200`; enum/флаги валидируются. Остаётся для **T-190**: `airmode_off_mix_scaling` не пишется в PG, `mixer_type` не форсируется; `feedforward_transition`/`feedforward_averaging` (BF default 0/off) отсутствуют в профиле.
- **Simplified tuning (T-189, исправлено):** в BF default `gyroConfig()->simplified_gyro_filter=true`, `currentPidProfile->simplified_dterm_filter=true`, `simplified_pids_mode=RPY`; CLI `simplified_tuning apply`/MSP мог перезаписать фильтры. В T-189 `bf_host_parity_apply` явно выключает `simplified_gyro_filter`, `simplified_dterm_filter` и `simplified_pids_mode=OFF`; readback-хук `bf_host_parity_simplified_get()` проверяется в Betaflight smoke-тесте.
- **`motor_rpm`/DShot telemetry:** фактическое использование `fc_outputs.motor_rpm` в UI/OSD/логгере не показало активного потребителя (grep по `src/app`, `src/ui` пуст); тем не менее контракт и возможные будущие потребители расходятся.
- **Trim index bug:** при `rc_trim_us != 0` host-HAL применяет trim по AETR индексу `ch<3 ? ch : 0` (для yaw ch3 берётся trim[0]) — не проверено тестом с ненулевым yaw trim.

## 5. Приоритетный список расхождений

### T-189 (профиль управления) — выполнено (T-189)
1. **P0 — `throttle_boost`:** исправлено — CR использует BF-семантику `0.1 * throttle_boost_pct` (5 % → 0.5); числовой/парный тест pct=0/5/100 и сверка дефолтов CR↔BF.
2. **P1 — `rate_limit`:** исправлено — профиль, CR-кламп и валидация приведены к BF `1998` dps (диапазон 200..1998); тесты обновлены.
3. **P1 — `simplified_tuning` flags:** исправлено — `bf_host_parity_apply` явно выключает `simplified_gyro_filter`/`simplified_dterm_filter`/`simplified_pids_mode=OFF`; добавлен readback-хук и проверка в BF smoke.
4. **P2 — lossy custom enums/диапазоны:** исправлено для профиля управления — `RPY_INC` без потери при readback, диапазоны `tpa_rate_pct`/`rc_smoothing_*` приведены к BF, enum/флаги валидируются. Остаток по `airmode_off_mix_scaling`/`mixer_type` перенесён в T-190 (см. §2.2 и список T-190).
5. **P2 — передача per-class tune (T-191):** выполнено в T-191 — явный per-class профиль 3"/5"/7" и единое применение legacy `cfg.tune` в CR и BF (см. §10).

### T-190 (микшер/airmode/RC/DShot/overflow)
1. **P0 — `GYRO_OVERFLOW` и статус `0x95`:** добавить в CR модель/порог переполнения FSR и установку `FC_STATUS_GYRO_OVERFLOW` (согласовать порог с BF `0.98*FSR`/97.5%); проверить и синхронизировать BF internal `gyroOverflowDetected()` с IMU-моделью; парный тест на насыщение и статус.
2. **P1 — DShot/ESC/motor output:** выровнять/задокументировать квантование BF `int16` PWM vs CR float, синтез `dshot` и `motor_rpm` (CR synthetic vs BF telemetry), проверить DShot protocol mock; добавить тест `motor_cmd`/`dshot`/`motor_rpm` на граничных значениях.
3. **P1 — RC deadband/smoothing/trim/quantization:** исправить индекс trim в host-HAL; решить, переносить ли deadband в PG или документировать как CRSF-only; проверить/допустить 11-битное квантование; тест с ненулевым trim и границами deadband.
4. **P1 — mixer/airmode-off:** закрепить `mixer_type=MIXER_LEGACY`, `mixerMode=QUADX`, `airmode_off_mix_scaling` в apply/readback; тест при airmode-off и низком газе.
5. **P2 — timing/ordering:** проверить джиттер scheduler BF vs CR-делитель; при необходимости синхронизировать порядок/фазу RC-кадров и PID-тика.
6. **P2 — custom RC smoothing/feedforward:** реализовать/явно ограничить `feedforward_transition`, `feedforward_averaging`, ручные cutoff'ы (сейчас только default 0/off).

## 6. Регрессионные тесты T-188

Расширены существующие тесты (без изменения production-поведения):

- **`tests/unit/test_fc_parity.c`** (цель `test_fc_parity`, собирается и запускается в cleanroom и Betaflight сборках):
  - `test_default_matrix()` — полная матрица дефолтов профиля: rates/expo/rate_limit, PID/FF/D_MIN, iterm_relax/type/cutoff, TPA mode/rate/breakpoints/low_always, anti-gravity, airmode-off, фильтры gyro/dterm, D_MIN gain/advance, RC smoothing/feedforward, yaw LPF, PID/I-term лимиты, throttle endpoints, motor idle/range, RC center/deadband/trim, RX rate.
  - Внутри `test_default_matrix()` — **синхронизация** `fc_parity_default()` ↔ `bf_host_parity_default()` поле-в-поле (критический инвариант; расхождение дефолтов CR/BF ловится сразу).
  - `test_known_parity_diagnostics()` — явные диагностические строки `DIAG T-188 ...` для подтверждённых расхождений (`throttle_boost`, `rate_limit`, `gyro_overflow`, `dshot/rpm`) и подтверждение маппинга enum; тест проходит на текущем коде, не маскируя дефекты (фиксация в отчёте/матрице).
- **`tests/unit/test_fc_sitl_bf_smoke.c`** (только Betaflight-сборка):
  - расширен readback-блок PG: `iterm_windup/iterm/pidSum/yaw LPF`, `tpa_mode` (ADR D), `tpa_low_always`, `rc_deadband/trim/RX rate`, `feedforward 25/7/15/90`, `throttle_boost 5/15`, `sag=0`, `d_min_gain/advance`, эффективные флаги `dyn_lpf/use_d_min/anti_gravity/throttle_boost`;
  - диагностические строки по enum-маппингу и PG rate_limit cap;
  - проверка `bf_host_airmode_enabled() == 0` при штатном parity-init (airmode-off совпадает с CR).

## 7. Локальные проверки (выполнено)

Сборка и запуск (Windows x64, clang-cl, существующие build-каталоги):

```text
cmake --build build/windows-clangcl-cleanroom --target test_fc_parity
cmake --build build/windows-clangcl --target test_fc_parity test_fc_sitl_bf_smoke
```

Результаты:

- `build/windows-clangcl-cleanroom/test_fc_parity.exe` → `== fc_parity checks=128189 fails=0 ==`, `ALL TESTS PASSED`.
- `build/windows-clangcl/test_fc_parity.exe` → `== fc_parity checks=128189 fails=0 ==`, `ALL TESTS PASSED`.
- `build/windows-clangcl/test_fc_sitl_bf_smoke.exe` → `== checks=212 fails=0 ==`, `ALL TESTS PASSED`.
- `ctest --test-dir build/windows-clangcl-cleanroom -R "fc_parity_unit|flight_control_parity_fast|rc_center_throttle|app_fc_defaults|flight_control_e2e" --output-on-failure` → **5/5 passed**.
- `ctest --test-dir build/windows-clangcl -R "fc_parity_unit|fc_sitl_bf_smoke|flight_control_parity_fast|rc_center_throttle|app_fc_defaults|flight_control_e2e" --output-on-failure` → **6/6 passed**.

Гейты:

- `python scripts/check_deps.py --root . --modules modules.json` → `check_deps: OK (14 модулей, граф ацикличен)` (только предупреждения о отсутствующих путях `audio_synth`, `platform_fs` — вне изменений T-188).
- `python scripts/check_mojibake.py` → `check_mojibake: OK (773 файлов, бинарных пропущено: 140)`.
- `python scripts/check_flags.py --compile-commands build/windows-clangcl-cleanroom/compile_commands.json` → `check_flags: OK (32 детерминированных файлов, clang-cl)`.
- `python scripts/check_symbols.py --build-dir build/windows-clangcl-cleanroom --platform windows` → `check_symbols: OK (9 библиотек, 77728 инструкций)`.
- `python scripts/check_flags.py --compile-commands build/windows-clangcl/compile_commands.json` → `check_flags: OK (141 детерминированных файлов, clang-cl)`.
- `python scripts/check_symbols.py --build-dir build/windows-clangcl --platform windows` → `check_symbols: OK (10 библиотек, 147080 инструкций)`.

Ограничение: полный `ctest` и x86/WASM-сборки в этой задаче не перезапускались (production-код не менялся); релевантный parity-набор и гейты для затронутых сборок пройдены. `check_deps` выдаёт два штатных warning'а о модулях без каталогов в текущей ветке.

## 8. T-189 — исправления профиля управления (выполнено)

Ветка `task/T-189-control-profile-parity` (PR #204); production-код `src/fc_sitl/`, патч 0031 и тесты обновлены.

- **`throttle_boost`:** `fc_parity.c` использует `fc_parity_throttle_boost_factor()` = `0.1 * throttle_boost_pct` (BF `pid_init.c`/`mixer.c`); 5 % → 0.5. Парный тест: pct=0/5/100, сверка дефолтов CR↔BF.
- **`rate_limit`:** профиль CR и BF-дефолты = `1998` dps; валидация `200..1998`; patch 0031 клампит `200..1998`.
- **`simplified_tuning`:** в `bf_host_parity_apply` выключаются `simplified_gyro_filter`, `simplified_dterm_filter`, `simplified_pids_mode=OFF`; `bf_host_parity_simplified_get()` и BF smoke-тест подтверждают PG/readback.
- **`iterm_relax`:** ADR-кодировка расширена `4 = RPY_INC`; маппинг ADR↔BF биективный `{0,1,3,2,4}`, readback без потерь; INC-семантика (relax только при уменьшении I) приведена к BF.
- **Диапазоны/валидация:** `tpa_rate_pct`/`tpa_low_rate_pct` 0..100 (BF `TPA_MAX`), `rc_smoothing_*cutoff` 0..200; валидируются enum/flags. `iterm_relax_type=SETPOINT` и `tpa_mode=D` подтверждены как корректный маппинг enum (не дефект).
- **Тесты (T-189):** `test_fc_parity` — 128221 checks, 0 fails (CR и BF); `test_fc_sitl_bf_smoke` — 218 checks, 0 fails; `rc_center_throttle` — CR 101/0, BF 147/0 (таблица газа прогревается 1000 тиков до установившегося режима с учётом throttle boost; BF момент проверяется по точному float-выходу с допуском квантования int16 PWM ≤1 мкс/мотор); `flight_control_parity` + компаратор CR↔BF — fast 16 сценариев / 133 PASS, full 58 сценариев / 560 PASS, Level A 0 / Level B 0; `ctest` cleanroom 8/8, BF 9/9; `check_deps`/`check_flags`/`check_symbols`/`check_mojibake` OK.
- **Не входит в T-189:** T-190 (`GYRO_OVERFLOW`/0x95, DShot/RPM/motor_rpm, RC trim/квантование, mixer/airmode-off apply/readback, scheduler timing, feedforward transition/averaging) и T-191 (per-class tune / `cfg.tune`).

## 9. T-190 — микшер/airmode-off, RC/DShot/timing и overflow 0x95 (выполнено)

Ветка `task/T-190-mixer-rc-dshot-overflow`; production-код `src/fc_sitl/`, патч `src/fc_sitl/patches/0038-host-hal-t190-gyro-overflow-rc-mixer.patch` и тесты обновлены.

- **P0 `GYRO_OVERFLOW`/статус `0x95`:** CR получил latch-модель насыщения FSR (`FC_PARITY_GYRO_OVERFLOW_TRIGGER_FSR=0.98`, `RESET_FSR=0.925`, `RESET_US=50000`) и бит `FC_STATUS_GYRO_OVERFLOW`; при активном overflow PID-термы обнуляются (как BF `pid.c`), статус виден и в DISARM. BF внутренний `gyroOverflowDetected()` включён в SITL: триггер — статус IMU-модели `>0.98*FSR` (тот же порог, что у CR и фасада), сброс — BF `92.5%/50 мс`; фасадный бит берётся из того же latch. Тесты: насыщение 1980 dps -> бит 0x95/внутренний latch, удержание <50 мс и сброс >50 мс, отсутствие ложного overflow в обычном полёте; CR/BF синхронно.
- **P1 DShot/ESC/motor output:** единый контракт: `dshot = clamp(round(motor_cmd*2047),0,2047)`; `motor_rpm = 0` при выключенной DShot-телеметрии и `eRPM / pole_pairs` при включённой (CR использует `s->esc_erpm`, BF — bidir DShot/RPM фильтр); `motor_cmd` BF квантуется int16 PWM (`≤1 мкс`), CR — float, допуск парных тестов `≤1.2e-2` (CRC/BF таблица). Тесты: границы idle 0.070/dshot ~143 и полного газа ~1.0/2047, `dshot == round(cmd*2047)`, telemetry off -> `motor_rpm==0`, on -> eRPM/pole_pairs.
- **P1 RC deadband/smoothing/trim/квантование:** исправлен AETR-индекс trim в host-HAL (`ch0 roll, ch1 pitch, ch3 yaw -> trim[2]`, throttle без trim; ранее yaw брал `trim[0]`), deadband ±2 мкс (CRSF-only snap, явное соответствие профилю), 11-бит CRSF roundtrip в пределах 1 мкс (`max error 0` на 1000..2000). Тесты: ненулевые trim по осям, отсутствие протечки roll->yaw/throttle, границы ±2/±3 мкс в CR и BF; RC-smoothing seed/поведение не сломано (`fc_sitl_bf_rc_smoothing` 23/0).
- **P1 mixer/airmode-off:** в `bf_host_parity_apply` закреплены `mixer_type=MIXER_LEGACY`, `mixerMode=MIXER_QUADX`, `feedforward_transition=0`, `feedforward_averaging=OFF`; `airmode_off_mix_scaling` применяется к air mode (DEFAULT/ON -> off) и читается обратно из фактического feature-состояния; переключатель `disable_airmode` в `bf_host_init` авторитетен. Тесты: readback PG/хуков, low-throttle spread airmode-off/ON = 2.00, smoke airmode=0.
- **P2 timing/ordering и feedforward:** обе реализации используют одну фазу RC-сетки `tick % (8000/250=32) == 0` (фаза 0), BF scheduler квантует 125 мкс без джиттера фазы — синхронизация/документирование, изменение кода не требуется. Ручные `rc_smoothing_*cutoff` поддерживаются и проверены (`40/50/60 Гц` в CR, PG/readback в BF); `feedforward_transition/averaging` в профиль v1 не добавлялись, зафиксированы дефолты BF `0/OFF` (остаток на T-191 при необходимости).
- **Golden/replays:** `hover_fc` изменился (контракт `motor_rpm=0` при telemetry off + latch/статус overflow в каноническом хеше), `hover_bf` — из-за исправления T-189 `simplified_*` фильтров (golden был устаревшим; первое расхождение — тик 5300 после ARM). Перегенерация по процедуре: двойная генерация replay байт-в-байт совпала (`hover_fc` SHA-256 `3FF22BD2…AA1B`, `hover_bf` `ACC0BB59…1DE0`) + 3 replay байт-в-байт; golden `hover_fc` SHA-256 `06F5AC07…DAA0`, финальный хеш `0x8f92e73dee28b9e4`, `replay_crc32=0x1a292119`; `hover_bf` SHA-256 `EE3AAD00…50E`, финальный хеш `0x4afa0bb431c05c31`, `replay_crc32=0x144aabaf`.
- **Проверки (T-190):** `test_fc_parity` — 128233 checks/0 fails (CR и BF); `test_fc_sitl_bf_smoke` — 222/0; `rc_center_throttle` — CR 229/0, BF 1306/0; `test_fc_sitl_bf_rc_smoothing` 23/0; `test_fc_sitl_bf_msp` 215/0 (после обновления фикстуры e2e через `--emit`); `test_fc_sitl_bf_osd_bb` 236/0 (ожидание OSD_FLYMODE `ACRO` при airmode-off); `flight_control_parity` + компаратор CR↔BF — fast 16/133 PASS, full 58/560 PASS, Level A 0 / Level B 0; `det_hover_fc`/`det_hover_bf`/`det_hover`/`det_step`/`det_terminal`/`det_crash` PASS; `ctest` релевантные наборы cleanroom 10/10, BF 19/19 (2 compare-skip без peer-бинаря); гейты `check_deps`/`check_flags`/`check_symbols`/`check_mojibake` OK.
- **Фикстура/e2e (ревью T-190):** `tests/fixtures/bf_configurator_e2e_transcript.hex` обновлена штатным `--emit`; diff с прежней фикстурой — только ожидаемые строки CLI `diff all`: `feature -AIRMODE` (airmode-off по умолчанию, T-160/PO) и `set simplified_{gyro,pids,dterm}_* = OFF` (T-189 simplified_tuning off). Регрессии протокола нет; `fc_sitl_bf_msp` 215/0, `fc_sitl_bf_osd_bb` 236/0.
- **Остатки для T-191/T-193:** per-class PID/rates/tune (`cfg.tune`) — **выполнено в T-191** (см. §10); кастомные `feedforward_transition`/`feedforward_averaging` (не входят в профиль v1), расширение parity-матрицы ступенек/синуса/дабл-степа и CI-гейтов — T-193.

## T-193 — расширение parity-тестов и CI-гейтов (выполнено)

Ветка `task/T-193-parity-tests-ci`; отчёт — `docs/acceptance/T-193-parity-tests-ci.md`.
Production-код, профиль ADR-040, `include/mt_api/*` и golden не менялись.

- **Матрица `test_flight_control_parity`:** 58 → **90 сценариев** (fast 16 → **31**): double-step 0.2→0.4
  по roll/pitch/yaw, полные стики roll/pitch (s=1.0), yaw на пределе/выше 3.6 рад/с (0.53/0.55),
  низкий газ + полный стик/airmode-off, GYRO_OVERFLOW/0x95 (1980 dps latch ~50 мс, PID zero/active),
  5"/7" Racing на реальных пресетах (`presets/drone_{5,7}_racing.json`, per-class T-191) с метриками
  gyro tracking/yaw/saturation/overflow/моторов/газа/vbat/ibat. В JSON добавлены `class_id/preset_id`
  и метрики моторов/питания/overflow.
- **Компаратор `compare_flight_parity.py`:** kind 6/7/8, sat=2 и парные Racing-допуски (class/preset,
  overflow 0x95=0 в норме, motor_mean/spread/per-motor ≤0.03, dshot_max ≤64, saturation ticks,
  vbat ≤0.15 В, ibat ≤max(3 A;10%) / max(2 A;10%)); существующие Level A/B допуски не ослаблены.
  Добавлен self-test `tests/tooling/test_compare_flight_parity.py` (ctest
  `flight_control_parity_compare_selftest`, 21/0).
- **Per-class/tune round-trip e2e:** readback реального FC для 3/5/7, Racing-пресеты → класс,
  legacy tune (×2 PID axis0 / ×0.5 LPF) одинаково CR/BF, замена класса 7in→5in→3in→5in без утечек.
- **CI:** в `betaflight.yml` Linux/Windows добавлена сборка cleanroom peer-цели и реальный
  `compare_flight_parity.py --fast` + full; в default ctest новых тестов/сирот нет.
- **Проверки:** CR fast 31/116/0, BF fast 31/146/0; full CR 90/291/0, BF 90/380/0; compare fast
  360 PASS / full 1059 PASS, Level A 0 / Level B 0; `test_fc_parity` 128391/0; e2e 226/0; BF smoke
  234/0; ctest cleanroom 7/7, BF 8/8 (compare_fast Skipped 77 без peer); гейты
  `check_deps/flags/symbols/mojibake` OK; `py_compile` OK. Реальных дефектов паритета не выявлено;
  остатки (7" yaw 1.0 settle 1622–1624 мс > 1.5 с при идентичном CR/BF, Racing 0.4 в Acro и ручные
  логи) — T-194/T-195.

## 10. T-191 — per-class профиль PID/rates/tune (выполнено)

Ветка `task/T-191-per-class-tune`; production-код `src/fc_sitl/`, `src/app/mt_sim_fc.c`, `src/app/mt_app.c`, приватные заголовки и тесты обновлены; `include/mt_api/*` не менялся.

- **Выбор класса.** `mt_sim_fc_default_config()` определяет класс 3"/5"/7" по диаметру пропеллера пресета (`<0.10` — 3", `>0.155` — 7", иначе 5") и пишет канонический `board.craft_name` `FuckPV 3in`/`FuckPV 5in`/`FuckPV 7in`. Оба FC разбирают его одинаково (`fc_parity_class_from_craft_name`); любое иное/пустое имя — baseline 5".
- **Профиль класса.** `fc_parity_default_for_class()` и `bf_host_parity_default_for_class()` синхронны поле-в-поле (`test_fc_parity`: `check_class_sync`). 5" совпадает с прежним `fc_parity_default()`/`bf_host_parity_default()` (baseline/golden не меняются). 3": rates `7/60/0`, PID `50/52/50`, `82/86/22`, `42/48/0`, FF `125/130/125`, D_MIN `32/36/0`, TPA 60 %, D-term 80/160/5 (LPF2 160). 7": rates `7/55/0`, PID `50/52/48`, `90/95/25`, `45/50/0`, FF `130/135/130`, D_MIN `35/40/0`, TPA 60 %, gyro 200/400/5 (LPF2 400), D-term 70/140/5 (LPF2 140). Общие поля (RC, газ, моторы, overflow, feedforward, лимиты) не меняются. Значения — детерминированная раскладка механизма, не финальный тюнинг (T-195).
- **`cfg.tune`.** Общий `fc_parity_apply_legacy_tune()` (`fc_parity_tune.h`) одинаково масштабирует PID/FF и gyro/D-term LPF относительно legacy-дефолтов в CR (`fc_cleanroom.c`) и BF (`fc_betaflight.c`); BF также валидирует `tune` как CR. Приложение не обнуляет `fcfg.tune` поверх адаптера (`mt_app.c`); базовый `mt_sim_fc_default_config` по-прежнему отдаёт `tune=0`.
- **Тесты:** `test_fc_parity` — 128391 checks/0 fails (CR и BF): class mapping, профили 3/5/7, валидация, синхронизация CR↔BF, tune round-trip; `test_fc_sitl_bf_smoke` — 234/0: PG apply/readback классов 3/5/7, фасадный выбор класса и tune, отклонение невалидного tune; `test_app_fc_defaults` — 37/0: craft_name по геометрии пресетов; `test_flight_control_e2e` — 226/0 CR и BF: применение профиля класса и tune реальным FC. `flight_control_parity` + компаратор CR↔BF — fast 16/133 PASS, full 58/560 PASS, Level A 0 / Level B 0; `det_hover_fc`/`det_hover_bf`/`det_*`/`replay_v1_v2` PASS (golden не менялись).
