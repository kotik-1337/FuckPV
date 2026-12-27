# ADR-040 — Единый профиль управления полётом FC (flight-control parity profile v1)

**Дата:** 2026-12-20. **Статус:** принято оркестратором; реализация —
T-130/T-131/T-132/T-133/T-134; профиль v1 и golden/fixtures **заморожены T-135**
(2026-12-22, см. раздел T-135 в конце файла).

## Контекст

- `docs/current_research/08_flight_control_parity/report.md` показал, что бит-в-бит паритет cleanroom и Betaflight 4.5.1 недостижим, но практический паритет при одинаковых входах и профиле возможен.
- Решения PO от 2026-12-20 (report §12): эталон — общий профиль + логика Betaflight 4.5.1; дефолты рейтов/PID — Betaflight 4.5.1; одинаковый реалистичный шум и калибровка в игре, чистый сенсор в тестах; критерий — допуски Level A; общий предел yaw; Acro остаётся основным режимом.
- P0-задачи T-125/T-126/T-127/T-128 закрыты: контактная опора, IMU-семантика, RC-smoothing и RC-центр/газ согласованы. Требуется зафиксировать единый словарь параметров и способ его задания.

## Решение

1. **Канонический профиль** — дефолты Betaflight 4.5.1. Cleanroom повторяет их семантику в своих единицах; Betaflight host-HAL применяет тот же профиль к `pidProfile`, `controlRateProfile`, `mixerConfig`, `rcConfig`, `gyroConfig`.

2. **Расположение.** В v0.1 профиль является **приватным** модулем `src/fc_sitl/fc_parity.h/.c` (не public `include/mt_api/`). Структура `fc_parity_profile` имеет поля `struct_size` и `version` (v1), что позволяет позже экспонировать её через `fc_config` append-only без слома совместимости. Публичный `MT_API_VERSION` и `FC_SITL_ABI_VERSION` этим ADR **не** меняются; публичное расширение — отдельный ADR после v0.1.
   - `fc_parity_default()` возвращает дефолты BF 4.5.1; нулевые/незаполненные поля трактуются как дефолт.
   - Валидация: конечные значения, положительные частоты/гейны, диапазоны рейтов, разумные лимиты; ошибка → `MT_ERR_CONFIG`.
   - Только детерминированные C17/float32 вычисления; без `malloc`, `time`, `rand`, `getenv` в тике. Профиль — конфигурация, поэтому сам по себе не меняет `fc_state_hash`; изменение поведения отражается в состоянии.

3. **Словарь параметров v1** (оси 0=roll, 1=pitch, 2=yaw):
   - `rates_type = ACTUAL`, `rc_rate[3]`, `rate[3]`, `expo[3]`, `rate_limit[3]`;
   - `pid_p[3]`, `pid_i[3]`, `pid_d[3]`, `pid_ff[3]`, `d_min[3]`; `iterm_relax`, `tpa`, `anti_gravity`, `airmode_off_mix_scaling`;
   - `gyro_lpf_hz`, `dterm_lpf_hz`, `rc_smoothing_mode` и cutoff'ы;
   - `throttle`: `mincheck`, `minthrottle`, `maxthrottle`, `mincommand`, `idle`, `sag_compensation`;
   - `rc_deadband_us`, `rc_trim_us[3]`, `rc_center_us = 1500`;
   - `gyro_model`/`imu_mode` и калибровка: в игре одинаковый реалистичный профиль для обоих FC, в тестах — `FC_IMU_EXTERNAL`/`FC_GYRO_IDEAL`.

4. **Применение по бэкендам:**
   - **T-130 (cleanroom):** читать профиль, перевести BF-единицы PID/FF/D_MIN и рейты ACTUAL в внутренние коэффициенты, добавить iterm relax/TPA/anti-gravity/airmode-off scale, throttle mapping/idle, RC-smoothing/deadband/trim, LIMIT `pidSum`/`iterm`; сохранить запас устойчивости на рабочих точках висения (step 0.2/0.4/0.8/1.0 при thr≈1253/1285).
   - **T-131 (Betaflight host-HAL):** писать те же поля в PG Betaflight и привести моторный выход к согласованному представлению (float/round/DShot или зафиксированный допуск 1 мкс).
   - **T-133:** e2e-компаратор CR vs BF на одинаковых входах; **T-134:** интеграция в приложение и подсказки; **T-135:** golden/fixtures и документация.

5. **Критерии приёмки (Level A, report §5.3):** знаки совпадают всегда; steady/mean ≤2% или ≤0.02 рад/с; overshoot ≤5 п.п.; rise/lag ≤5 мс; rms/cross ≤2%; post-release ≤0.05 рад/с; угол ≤2–3° (2–3° на 30–60°); на земле 10 с: `|roll|,|pitch|≤0.05°`. Level B (целевой): `Δpos≤0.1 м` за 1 с, угол ≤5° на длинном манёвре. Высокий yaw сравнивается только до согласованного общего предела (T-132).

6. **Golden:** включение профиля изменит поведение cleanroom; `hover_fc` (и при изменении BF-стороны `hover_bf`) перегенерируются владельцем задачи по процедуре `docs/perf/mt_sim.md` с доказательствами двойной генерации и трёх replay. До финальной приёмки T-133 golden-расхождения фиксируются в PR, а не маскируются.

## Общий предел yaw (T-132, решение PO)

- **Наблюдение.** Betaflight 4.5.1 (host-HAL, нулевой `cfg.tune`) при командных
  4.50/7.68/11.69 рад/с (стик 0.6/0.8/1.0) выходит на установившиеся
  2.768/2.311/2.311 рад/с; на 0.8/1.0 `rms ≈ 0.000`, то есть это насыщение, а не
  шум или ошибка знака (research/08 §4.4/§4.5/§12). Cleanroom на тех же входах
  выходит на 4.091 рад/с — у сборок разные физические потолки.
- **Причина насыщения BF — моторно-физический предел:**
  - `pidSumLimitYaw = 400` ограничивает yaw-микш значением 0.4;
  - `itermLimit = 400` при yaw I (x2.5) упирается в тот же потолок;
  - idle-пол моторов 0.070 при висении ~0.25 обрезает нижнюю пару моторов,
    поэтому реальный дифференциал меньше 0.4;
  - момент сопротивления винтов `M = -8*ratio*I*omega` (T-092/ADR-039) при
    конечном моменте ограничивает установившуюся угловую скорость.
- **Согласованный общий предел (обновлено PO 2026-12-21, T-133):** 3.6 рад/с
  (206.26481 dps). Прежний предел 2.8 рад/с (T-132) был верхней границей
  насыщения при air mode on; по уточнению PO паритет Acro проверяется при
  **отключённом air mode в BF**, где оба FC (CR и BF host-HAL) на стике 0.6
  контролируемо держат плато 3.5953/3.5949 рад/с. При стике 0.8/1.0 BF с
  дефолтным `runaway_takeoff_prevention` (anti-taz) снимал arm (pidSum yaw ≥ 600
  дольше 75 мс при |ω_yaw| > 50 dps), и наблюдённые ранее 2.441/3.294 рад/с —
  скорость свободного вращения после disarm, а не потолок насыщения. Решением
  PO anti-taz отключён в desktop/host-профиле BF (патч 0033
  `0033-host-hal-desktop-anti-taz-off.patch`, `pidConfig.runaway_takeoff_prevention=0`;
  CLI-настройка остаётся управляемой), после чего BF в high-yaw не дизармится и
  выходит на ~3.595 рад/с. Константы `FC_PARITY_YAW_LIMIT_RPS` и
  `FC_PARITY_YAW_LIMIT_DPS` объявлены в `src/fc_sitl/fc_parity.h`.
- **Уточнение T-146 (2026-12-21):** плато 3.595 рад/с было следствием ошибочного
  демпфирования yaw 8 1/с (вместо 2 1/с) и yaw I=80; после исправления оба FC на
  s=0.6/0.8/1.0 выходят на рейтовые ~4.42/7.94/11.78 рад/с (~253/455/675 °/с).
  `FC_PARITY_YAW_LIMIT_RPS/DPS` (3.6 рад/с) остаётся порогом Level A (PO T-133),
  а не production-лимитом; выше порога паритет CR↔BF не требуется, но проверяются
  нормальные рейты, ограниченность, устойчивость и затухание.
- **Семантика паритета.** Level A по yaw требуется только **ниже** предела
  (стики до 0.4 включительно); выше предела (0.6/0.8/1.0) паритет не требуется:
  проверяются только знак, ограниченность и отсутствие раскачки; потолки CR и
  BF не выравниваются искусственно.
- **Проверка.** `tests/unit/test_flight_control_e2e.c` (режим `mode 1`) гоняет
  стики ±0.6/±0.8/±1.0; T-133: оба бэкенда — 209 проверок, 0 fails (дизарм в
  полёте запрещён, post-window T+0.5..1.0 ≤0.25 рад/с); CR насыщение 4.091,
  BF 4.49..5.95 рад/с (разные hover). Паритетный набор
  `test_flight_control_parity` (58 сценариев) сравнивает CR и BF при air mode
  off; относительные критерии CR↔BF и Level B проходят.
- **Golden.** В T-133 `hover_fc` перегенерирован (решение оркестратора,
  ADR-040 §6) после BF-точного исправления cleanroom: одиночное обновление
  AG/TPA за тик вместо двойного (первое расхождение — тик 2700). Процедура
  `docs/perf/mt_sim.md`: двойная генерация и три replay байт-в-байт, финальный
  хеш `0xd5663d236c58b61a`; `hover_bf` (`0x3f88c1548340c81e`) не менялся.

## Уточнение критериев Level A (PO, 2026-12-21, T-133, вариант A)

По итогам T-133 на air mode off относительный паритет CR↔BF по Acro подтверждён
(все относительные проверки и Level B — PASS), а два абсолютных порога
research/08 §5.3 оказались недостижимы даже для эталонного BF 4.5.1:

- **`post-release`.** Окно `max|ω|` на `[T+0.1, T+1] ≤ 0.05 рад/с` ловит
  реверс-выброс после сброса стика (у BF 0.075–0.165 на roll/pitch 0.2/0.4) и
  медленное затухание yaw без D-терма (до 1.1 рад/с у обоих). Заменено на
  **время успокоения** — последний момент после release, когда `|ω_основной
  оси| > 0.05 рад/с`: **roll/pitch ≤ 0.25 с, yaw ≤ 1.5 с** у обоих (факт:
  roll/pitch 0.035–0.200 с, yaw 0.1/0.2/0.4 — 0.452/0.836/1.265 с,
  doublet_yaw — 1.425 с). Относительная проверка `|post_max CR−BF| ≤ 0.03`
  сохранена. Center/offset оставлены на прежней `post_max ≤ 0.05` (факт
  0.001–0.005).
- **`rms steady yaw`.** Абсолютный порог `≤ 2% команды или 0.02 рад/с` нарушает
  сам эталон BF: у обоих FC незатухающее колебание yaw ≈2.5 Гц (rms 0.044/0.045
  на 0.2; 0.0635/0.0640 на 0.4; doublet_yaw 0.0635/0.0635) — свойство штатного
  yaw-тюна BF (P=45, I=80×2.5, D=0). Для yaw с `|want| > 0.1` и `doublet_yaw`
  введены относительный `|rms CR−BF| ≤ tol` (`tol = max(0.02; 2% команды)`) и
  отсутствие нарастающей раскачки `rms ≤ 0.10·|mean|` у обоих (факт ≤6.7 %).
  Для roll/pitch и yaw `|want| ≤ 0.1` абсолютный `rms ≤ tol` сохранён.

Итог компаратора: full 58 сценариев — 536 PASS, **Level A FAIL 0, Level B FAIL
0**; fast 16 сценариев — 129 PASS, **0/0**; `--strict-b` — 0/0. Допуски
relative/Level B и остальные абсолютные проверки не ослаблялись.

## Влияние

- `include/mt_api/*` не изменяется; публичный контракт остаётся замороженным.
- Новые приватные файлы `src/fc_sitl/fc_parity.*` и тесты в зоне Dev-C/Dev-A; проверки `check_deps/flags/symbols/mojibake`, determinism, `fc_sitl_unit`, `flight_control_e2e`.
- План T-129 завершён этим ADR; дальше — T-130 (cleanroom), T-131 (BF), T-132 (yaw), T-133 (e2e), T-134 (app), T-135 (фиксация). AUDIT-010 зависит от всей цепочки.
- T-134/T-146/T-144/T-145 завершены; T-135 (2026-12-22) зафиксировал профиль v1, golden/fixtures и документацию — см. раздел T-135 в конце.

## Открытые вопросы

- Публичное API для пользовательского тюнинга профиля — пост-MVP (PRODUCT_DECISIONS §2), отдельный ADR с инкрементом версии.
- Точная карта BF-единиц в cleanroom (масштаб PID, FF-сглаживание, D_MIN) уточняется в T-130 по замерам T-113; расхождения фиксируются в PR, а не «подгонкой под зелёный».

## Санкционированные отклонения от буквальных дефолтов BF 4.5.1 (после AUDIT-001)

- `rc_deadband_us = 2` вместо BF-дефолта 0 — компенсация 11-битного CRSF-квантования центра (T-128).
- `rate_limit`: T-189 выровнял профиль и CR-кламп на BF CLI/PG cap **1998 dps** (`CONTROL_RATE_CONFIG_RATE_LIMIT_MAX`); ранее (T-131) профиль 2000 ограничивался 1998 при записи в PG.
- Моторный выход: точное float-значение хранится в `host_motor_float[]`, целочисленный PWM — `int16_t` с усечением; зафиксированный допуск 1 мкс (T-131).
- Наследие ADR-031: ненулевой `cfg.tune` в cleanroom и BF расходятся; parity-сравнение T-133 выполняется при нулевом `tune`.
- Решение PO 2026-12-21 (T-133): для паритета Acro в BF отключается air mode (`FEATURE_AIRMODE`, приватный тестовый хук) и в desktop/host-профиле BF отключён anti-taz (`runaway_takeoff_prevention=0`, патч 0033); чистый сенсор (`FC_GYRO_IDEAL`/`FC_IMU_EXTERNAL`), `cfg.tune=0`, общий предел yaw 3.6 рад/с.
- `pid_i[1] = 84` — восстановлен BF-дефолт `PID_PITCH_DEFAULT.I` по AUDIT-001 A-001; временное значение 80 и ссылка на ADR-040 ошибочны и устранены.
- **T-146 (2026-12-21):** демпфирование yaw в `core_body` исправлено с 8 на 2 1/с (см. ADR-039);
  yaw `pid_i[2]` снижен с BF-дефолта 80 до 20 (P=45, D=0, FF=120 без изменений) — при малом
  физическом демпфировании yaw I=80×2.5 давал автоколебание ~2 Гц; рейты ACTUAL не менялись
  (670 dps на полном стике). `FC_PARITY_YAW_LIMIT_RPS/DPS` (3.6 рад/с) остаётся **только порогом
  Level A** (решение PO T-133), не production-лимитом; выше порога паритет CR↔BF не требуется, но
  проверяются нормальные рейты ~670 dps, ограниченность, устойчивость и затухание.

## T-146 — медленный yaw на полном стике (2026-12-21)

- **Диагностика:** рейты профиля корректны (`rates_type=ACTUAL`, `rc_rate=7`, `rate=67`, `expo=0`
  → 670 dps = 11.694 рад/с; `fc_parity_rates_actual_dps`), `FC_PARITY_YAW_LIMIT_RPS/DPS` в
  `src/fc_sitl/fc_parity.{h,c}`, `fc_cleanroom.c`, `fc_betaflight.c` не используются (только тесты,
  компаратор, документация). Фактическое плато ~3.595–4.091 рад/с (~206–234 °/с) создавали
  совместно `pidSumLimitYaw=400`/idle 0.070/airmode-off scaling и роторное демпфирование yaw
  `8*ratio` (до 12 1/с при `ratio=1.5`) из T-092/ADR-039; при `pidSumLimitYaw=1000` и
  `itermLimit=500` потолок всё равно ~5.45 рад/с (~312 °/с).
- **Исправление:** `cb_integrator.c` — `damp_rp = 8.0*ratio` (roll/pitch), `damp_yaw = 2.0*ratio`
  (yaw); `fc_parity.c` и `fc_parity_bf_defaults.h` — `pid_i[2] = 20.0f` (T-146). Оба FC используют
  один профиль и одну физику, паритет CR↔BF сохранён.
- **Результат (e2e, чистый сенсор, tune=0):** s=0.6/0.8/1.0, желаемые 4.503/7.679/11.694 рад/с:
  CR mean 4.466/7.691/11.940, BF mean 4.481/7.581/11.647 рад/с; rms 0.057/0.194/0.320 (CR),
  0.057/0.139/0.078 (BF); s=0.4 rms 0.027/0.034 (было 0.043/0.050 при плато). Parity-стенд
  (air mode off): s=0.6/0.8/1.0 CR 4.418/7.939/11.786, BF 4.419/7.942/11.783 рад/с, rms
  0.169/0.576/0.260, settle 1066/1188/1270 мс (≤1500). Компаратор full 560 PASS, Level A 0 /
  Level B 0 (`--strict-b` 0/0); fast 133 PASS, 0/0.
- **Тесты:** `test_flight_control_e2e` (CR/BF 215/0) — в режиме высокого yaw добавлена проверка
  нормального слежения `|mean-want| ≤ 0.15·|want|+0.05`, `FC_YAW_HIGH_MAX_RPS` 6.0 → 13.0;
  `test_flight_control_parity` (CR 142/0, BF 199/0) — для `sat` проверяются слежение, rms,
  ограниченность и `settle ≤ 1500 мс`; `compare_flight_parity.py` — аналогично для `sat`
  (порог `yaw_limit_rps` 3.6 сохранён); `test_fc_parity` и `test_fc_sitl_bf_smoke` —
  ожидания yaw I=20 и проверка `ACTUAL yaw full stick = 670 dps`.
- **Golden:** перегенерированы `hover`, `step`, `hover_fc`, `hover_bf` по процедуре
  `docs/perf/mt_sim.md` (двойная генерация + 3 replay); причина — изменение физики yaw-демпфирования
  и yaw I профиля. Хеши/SHA-256 — `docs/perf/mt_sim.md` (T-146).

## T-134 — интеграция профиля в приложение и сценарии (2026-12-21)

- Приложение (desktop cleanroom/betaflight и web/WASM через общий `mt_sim_fc`/
  cleanroom FC) использует единый профиль ADR-040 без обхода: `scene_rebind`
  явно обнуляет `cfg.tune` (cleanroom — `fc_parity_default`, BF —
  `bf_host_parity_default`); backend-зависимых переопределений FC/RC/IMU/газа нет.
- Дефолты согласованы: `MT_SIM_FC_HOVER_THROTTLE_US=1242` (единый газ 5" для
  `hover_fc`/`hover_bf`, `mt_app --throttle-us`, MSP-моста; hover-hold parity
  1234/1235 мкс, |Δ|=1≤3), единый таймлайн сценариев ARM 5200 / газ 5800,
  IMU `FC_GYRO_ICM42688P` + `FC_IMU_INTERNAL`, CRSF 250 Гц/16, `tune=0` — для
  обоих бэкендов (T-126/T-130/T-131/T-146). Публичный `include/mt_api/*` не
  менялся, новый ADR не требовался.
- Проверочные сценарии `stage4`/`stage4-bando`/`input` держат стики в центре;
  прежние ненулевые демо-стики — только явный `--demo-sticks` (маркер
  `demo_sticks=1`). Golden `hover_fc` перегенерирован (`0x3aa251d1f7b2bc05`),
  `hover_bf` бит-в-бит совпал с T-146 (`0x1de1f2f6b52d129d`);
  подробности — `docs/handoff/mt_app.md`, `docs/handoff/fc_sitl.md`,
  `docs/perf/mt_sim.md` (T-134).
- Границы: Acro — основной; Angle/Horizon/air mode — T-136; калибровка/подсказки
  и предупреждение о ненулевом центре/триме — T-144; HID hot plug — T-145;
  финальная фиксация golden/fixtures/документации — T-135.

## T-135 — заморозка профиля v1 и golden/fixtures (2026-12-22)

- Профиль v1 (ADR-040) и общая физика T-146 заморожены для паритета Acro: rates ACTUAL
  7/67/0 (670 dps), PID roll 45/80/40/FF120, pitch 47/84/46/FF125, yaw 45/**20**/0/FF120
  (yaw I=20 — санкционированное T-146 отклонение), D_MIN 30/34/0; `damp_yaw=2·ratio`,
  roll/pitch `8·ratio` 1/с. Санкционированные отклонения и определение Level A/B — ADR-039
  (раздел T-135) и этот ADR; `include/mt_api/*` не менялся.
- T-134 зафиксировал дефолты приложения/сценариев для CR и BF: hover 1242 мкс, timeline
  ARM 5200 / газ 5800, `FC_GYRO_ICM42688P` + `FC_IMU_INTERNAL`, CRSF 250 Гц/16, `tune=0`.
- T-144/T-145 (per-device HID-калибровка/блокировка неоткалиброванного физического пульта
  и HID hot plug/безопасное состояние) — вне профиля FC; профиль/физика/golden ими не
  затронуты. Исключения калибровки: клавиатура, виртуальный/REPLAY, WebHID/Gamepad,
  тестовый/синтетический ввод; одинаковые пульты без уникального serial делят запись
  (`shared=true`).
- Golden/replays/fixture сверены на текущем коде и актуальны **без перегенерации**:
  `hover` `0x195ddfcff020b547`, `step` `0xd4bd77b9bbf625f1`, `hover_fc`
  `0x3aa251d1f7b2bc05`, `hover_bf` `0x1de1f2f6b52d129d`, `free_fall`
  `0x467187f2a9315499`, `terminal` `0x827490f4ed74694c`, `crash` `0x5e795a66d27d90e8`;
  fixture `tests/fixtures/bf_configurator_e2e_transcript.hex` LF SHA-256
  `67073ac319d098adc90445bca75f48507c38881522abe776fa30dc7df5009254` (обновлена в T-146
  под yaw I=20). `run_determinism` `hover_fc`/`hover_bf` OK (4801 хеш); `det_*` PASS.
- Компаратор CR↔BF (T-135): full 58 сценариев — 560 PASS, Level A 0 / Level B 0; fast
  16 — 133 PASS, 0/0 в обе стороны; `flight_control_e2e` 215/0 в CR и BF; cleanroom
  `ctest -LE slow` 66 (65 PASS + 1 SKIP), slow 4 (3 PASS + 1 SKIP); betaflight
  `ctest -LE "slow|level"` 72 (70 PASS + 2 SKIP); `fc_sitl_bf_msp` 158/0; гейты
  `check_deps/flags/symbols/mojibake`, `py_compile`, `git diff --check` PASS.
- Границы: Angle/Horizon и air mode как продуктовая опция — T-136 (не реализованы/planned);
  публичное API тюнинга профиля — пост-MVP; CI в GitHub не проверялся по указанию PO
  (один прогон после T-144/T-145/T-135). Подробности — `docs/handoff/fc_sitl.md` (T-135),
  `docs/perf/mt_sim.md` (T-135), `docs/perf/fc_sitl.md` (T-135).

## T-189 — паритет фактического профиля управления (2026-12-26)

- **`throttle_boost`:** CR приведён к BF-семантике `0.1 * throttle_boost_pct` (5 % → **0.5**;
  было `0.01 * pct` → 0.05). Добавлена чистая функция `fc_parity_throttle_boost_factor()`,
  числовой/парный тест pct=0/5/100 и сверка дефолтов CR↔BF (`test_fc_parity.c`).
- **`rate_limit`:** профиль CR/CR-кламп и BF-дефолты = `1998` dps (BF CLI/PG cap); валидация
  `200..1998`; patch 0031 клампит `200..1998`; обновлены тесты и матрица T-188.
- **`simplified_tuning`:** в `bf_host_parity_apply` (patch 0031) явно выключаются
  `simplified_gyro_filter`, `simplified_dterm_filter`, `simplified_pids_mode=OFF` — CLI/MSP
  `simplified_tuning apply` не перезаписывает фильтры профиля; добавлен readback-хук
  `bf_host_parity_simplified_get()` и проверка в Betaflight smoke-тесте.
- **`iterm_relax`:** ADR-кодировка расширена `4 = RPY_INC`; маппинг ADR↔BF биективный
  `{0,1,3,2,4}` (readback без потерь, включая RPY_INC); INC-семантика (relax только для
  RP_INC/RPY_INC при уменьшении I) приведена к BF. `iterm_relax_type=SETPOINT` и `tpa_mode=D`
  подтверждены как корректный маппинг enum (не дефект).
- **Диапазоны/валидация:** `tpa_rate_pct`/`tpa_low_rate_pct` сужены до BF `TPA_MAX=100`,
  `rc_smoothing_*cutoff` — до `0..200` (как пишет/читает parity PG); enum и флаги валидируются.
- **Тесты:** `test_fc_parity` — 128221 checks/0 fails (CR и BF); `test_fc_sitl_bf_smoke` — 218/0;
  `rc_center_throttle` — CR 101/0, BF 147/0 (таблица газа прогревается до установившегося
  режима с учётом throttle boost; BF момент проверяется по точному float-выходу с допуском
  квантования int16 PWM ≤1 мкс/мотор); `flight_control_parity` + компаратор CR↔BF — fast 133 PASS,
  full 560 PASS, Level A 0 / Level B 0; `ctest` cleanroom 8/8, BF 9/9; гейты
  `check_deps`/`check_flags`/`check_symbols`/`check_mojibake` OK.
- **Вне T-189:** T-190 (mixer/airmode-off apply/readback, RC trim/квантование, DShot/RPM,
  GYRO_OVERFLOW/0x95, scheduler timing, feedforward transition/averaging) и T-191 (per-class
  tune / `cfg.tune`).

## T-190 — микшер/airmode-off, RC/DShot/timing и overflow 0x95 (2026-12-26)

- **GYRO_OVERFLOW/0x95:** единый latch: триггер `>0.98*FSR` (IMU-модель BF и вход CR/фасад),
  сброс `все оси <0.925*FSR` непрерывно `>50 мс`; `FC_STATUS_GYRO_OVERFLOW` (бит 7) и внутренний
  `gyroOverflowDetected()` BF синхронизированы; при активном latch PID-термы обнуляются (BF
  `pid.c`; CR `fc_parity_ctrl_step` с флагом overflow). В SITL проверка BF включена и для ICM/BMI
  (patch 0038), триггер берётся из статуса IMU-модели `0.98*FSR`.
- **DShot/motor_cmd/motor_rpm:** контракт — `dshot = round(clamp(motor_cmd,0,1)*2047)`;
  `motor_rpm = 0` при `enable_dshot_telemetry=0`, иначе `eRPM / pole_pairs` (CR — из `s->esc_erpm`,
  BF — из bidir DShot/RPM фильтра). Неустранимая разница транспорта: BF `motor_cmd` квантуется
  int16 PWM (`≤1 мкс`), CR — float; парные допуски `≤1.2e-2` motor_cmd и `≤1` ПВМ-мкс.
- **RC trim/deadband/квантование:** AETR-маппинг trim исправлен (`roll/pitch/yaw -> trim[0/1/2]`,
  throttle без trim), deadband ±2 мкс оставлен на стороне виртуального CRSF RX (PG BF deadband=0,
  явное соответствие), 11-бит CRSF roundtrip проверен (`≤1 мкс`). RC-smoothing seed T-127 сохранён;
  ручные cutoff'ы (`rc_smoothing_*cutoff_hz`) применяются и читаются; `feedforward_transition` и
  `feedforward_averaging` не входят в профиль v1 и принудительно фиксируются на дефолтах BF `0/OFF`.
- **Микшер/airmode-off:** `parity_apply` фиксирует `mixer_type=MIXER_LEGACY`, `mixerMode=MIXER_QUADX`;
  `airmode_off_mix_scaling` применяется к FEATURE_AIRMODE (DEFAULT/ON -> off) и читается обратно из
  фактического состояния; `disable_airmode` в `bf_host_init` имеет приоритет.
- **Timing:** CR-делитель RC и BF host-HAL используют одну сетку `tick % (8000/rx_rate) == 0`
  (250 Гц -> 32 тика, фаза 0) при кванте scheduler 125 мкс; фазового джиттера нет.
- **Golden:** обновлены `hover_fc` (новый контракт motor_rpm + состояние overflow в хеше; финаль
  `0x8f92e73dee28b9e4`) и `hover_bf` (устаревший после T-189 simplified_* фильтров; финаль
  `0x4afa0bb431c05c31`), по процедуре двойной генерации replay + 3 replay байт-в-байт.
- **Тесты:** `test_fc_parity` 128233/0; `test_fc_sitl_bf_smoke` 222/0; `rc_center_throttle`
  CR 229/0, BF 1306/0; `flight_control_parity` + компаратор fast 133 PASS / full 560 PASS
  (Level A/B 0); `fc_sitl_bf_rc_smoothing` 23/0; `fc_sitl_bf_msp` 215/0; `fc_sitl_bf_osd_bb`
  236/0; `det_hover_fc`/`det_hover_bf` PASS; гейты
  `check_deps`/`check_flags`/`check_symbols`/`check_mojibake` OK.
- **E2E fixture:** `tests/fixtures/bf_configurator_e2e_transcript.hex` перегенерирована
  штатным `--emit`; diff — только ожидаемые CLI-строки `feature -AIRMODE` (airmode-off T-160/PO)
  и `set simplified_gyro_filter/simplified_pids_mode/simplified_dterm_filter = OFF` (T-189);
  OSD-тест `fc_sitl_bf_osd_bb` обновлён на `ACRO` в OSD_FLYMODE при airmode-off.
- **Остатки:** T-191 (per-class PID/rates/tune, `cfg.tune`), кастомные feedforward
  transition/averaging (вне профиля v1), T-193 (расширение parity-тестов/CI).

## T-191 — per-class профиль PID/rates/tune (2026-12-27)

- **Явный класс 3"/5"/7".** Приложение определяет класс по диаметру пропеллера пресета
  и передаёт его FC через существующее публичное поле `fc_config.board.craft_name`
  каноническим именем `FuckPV 3in`/`FuckPV 5in`/`FuckPV 7in` (публичный ABI v3 и
  `include/mt_api/*` не менялись). Приватный `fc_parity_class_from_craft_name()` трактует
  любое иное/пустое имя как baseline 5", поэтому штатный 5" профиль, паритет и golden
  не изменились.
- **Профиль класса.** `fc_parity_default_for_class()` (CR) и
  `bf_host_parity_default_for_class()` (BF) синхронны: 5" — ровно прежний канонический
  профиль (rates 7/67/0, PID 45/47/45, 80/84/20, 40/46/0, FF 120/125/120, D_MIN 30/34/0,
  TPA 65/1350, фильтры 250/500 и 75/150). 3" — rates 7/60/0, PID 50/52/50, 82/86/22,
  42/48/0, FF 125/130/125, D_MIN 32/36/0, TPA 60 %, D-term LPF 80/160/5 + LPF2 160.
  7" — rates 7/55/0, PID 50/52/48, 90/95/25, 45/50/0, FF 130/135/130, D_MIN 35/40/0,
  TPA 60 %, gyro LPF 200/400/5 + LPF2 400, D-term LPF 70/140/5 + LPF2 140. Общие поля
  (RC, газ, моторы, overflow, feedforward, лимиты) едины для всех классов. Значения —
  базовая раскладка механизма; финальный тюнинг по логам — T-195.
- **`cfg.tune`.** Legacy-тюн ADR-031 (`fc_parity_apply_legacy_tune()` в
  `fc_parity_tune.h`) одинаково применяется в CR и BF к выбранному профилю класса
  (те же относительные множители PID/FF и gyro/D-term LPF, нулевое поле — без
  изменений); BF валидирует `tune` по тем же границам, что CR. Приложение не обнуляет
  `fcfg.tune` поверх адаптера; default `mt_sim_fc_default_config` сохраняет `tune=0`.
- **Тесты.** `test_fc_parity` — 128391/0 (CR и BF): маппинг класса, профили 3/5/7,
  валидация, синхронизация CR↔BF, tune scaling; `test_fc_sitl_bf_smoke` — 234/0:
  round-trip PG 3/5/7, выбор класса через `fc_create` и валидация tune; `test_app_fc_defaults`
  — 37/0: craft_name по геометрии; `test_flight_control_e2e` — 226/0 CR/BF: применение
  профиля класса и tune реальным FC. Компаратор CR↔BF: fast 133 PASS / full 560 PASS,
  Level A 0 / Level B 0; `det_*`, `replay_v1_v2` PASS (golden не перегенерировались).

## T-193 — расширение parity-тестов и CI-гейтов (2026-12-27)

- **Профиль/ABI/поведение не менялись:** изменения только в тестах, компараторе, CMake/ctest,
  CI-workflow и отчётах; `include/mt_api/*`, `src/`, golden и параметры профиля ADR-040
  (включая per-class T-191) не затронуты.
- **Parity-матрица `test_flight_control_parity`:** 58 → 90 сценариев (fast 16 → 31): double-step
  0.2→0.4 по roll/pitch/yaw; полные стики roll/pitch s=1.0; yaw на пределе/выше 3.6 рад/с
  (0.53/0.55); низкий газ + полный стик/airmode-off (моторы/микс/dshot); GYRO_OVERFLOW/0x95
  (1980 dps >0.98·FSR, latch ~50 мс, PID zero/active); 5"/7" Racing на реальных пресетах
  (`presets/drone_{5,7}_racing.json`) с общим per-class профилем T-191 и парными метриками
  gyro tracking/yaw/saturation/overflow/моторов/газа/vbat/ibat. Для Racing-манёвров roll/pitch
  step = 0.2 и стартовая высота 40 м (в Acro при фиксированном газе наклон после release
  теряет высоту; это геометрия стенда, не расхождение CR↔BF).
- **Компаратор:** kind 6/7/8, sat=2 и Racing-метрики; допуски Level A/B T-133/T-146 не
  ослаблены. Добавлен deterministic self-test логики компаратора
  (`tests/tooling/test_compare_flight_parity.py`, ctest `flight_control_parity_compare_selftest`).
  Per-class/tune/замена классов проверены e2e readback реального FC CR/BF.
- **CI:** в `.github/workflows/betaflight.yml` (Linux и Windows) добавлен реальный CR↔BF
  compare-гейт: сборка cleanroom peer-бинаря `test_flight_control_parity` (без SDL/GL) и запуск
  `compare_flight_parity.py --fast` + full. `ci.yml` default ctest гоняет новые parity fast и
  self-test; compare без peer штатно Skipped (77).
- **Результаты (Windows, clang-cl):** CR fast 31/116/0, BF fast 31/146/0; full CR 90/291/0,
  BF 90/380/0; compare fast 360 PASS / full 1059 PASS, Level A 0 / Level B 0; `test_fc_parity`
  128391/0; e2e 226/0; BF smoke 234/0; ctest cleanroom 7/7, BF 8/8; гейты
  `check_deps/flags/symbols/mojibake` OK. Реальных дефектов паритета новые сценарии не выявили;
  7" yaw 1.0 settle 1622–1624 мс > 1.5 с при идентичном CR/BF и ручные 5"/7" Racing 0.4 —
  остаток для T-194/T-195. Подробно — `docs/acceptance/T-193-parity-tests-ci.md`.

## T-204 — устойчивый триггер GYRO_OVERFLOW на границах крэша/респавна (2026-12-27)

- **Причина F-4 (T-194):** на тике крэша контактный импульс физики даёт кламп
  `max_rate_rad_s` = 40 рад/с (2291.83 dps) на 1–9 отсчётов 8 кГц (125–1125 мкс).
  Это выше порога 0.98·FSR (1960 dps), но в 1-кГц логе пик не виден (сэмпл после
  спайка — 287–338 dps), поэтому T-194 помечал срабатывания как `low_peak`.
  CR проверял сырой вход `s->gyro_rad_s` без фильтра и мгновенно ставил latch;
  BF SITL IMU-модель считала статус после AAF 258 Гц Butterworth 2-го порядка
  (одиночный импульс 40 рад/с даёт ~210 dps) и не срабатывала. Случай 5 freestyle
  `021538` t≈54945 — артефакт clean-окна T-194: реальный latch начался на крэше
  t≈54595 (устойчивый пик 2185–2292 dps 350 мс), clean-окно обрезало прогон до
  хвоста 33 мс с пиком 1788.8 dps (<0.95·1960).
- **Исправление (пороги не ослаблены):** порог 0.98·FSR, сброс 0.925·FSR / 50 мс и
  `FC_STATUS_GYRO_OVERFLOW` сохранены. Добавлено требование устойчивости триггера:
  `FC_PARITY_GYRO_OVERFLOW_SUSTAIN_US = 1625` мкс (13 отсчётов 8 кГц) — время выхода
  AAF 258 Гц на 0.98·FSR для входа 40 рад/с. CR (`fc_cleanroom.c`) и BF SITL
  (`bf_imu_model.c`) считают статус по сырому входу до AAF/UI/шума; BF-патч 0038
  по-прежнему читает `bf_host_imu_status()`, поэтому `gyroOverflowDetected()` и
  `FC_STATUS_GYRO_OVERFLOW` синхронны в обоих режимах IMU. В CR начало серии
  хранится в существующем `gyro_overflow_time_us` (+1 как признак серии), поэтому
  раскладка `fc_state_hash` и golden `hover_fc`/`hover_bf` не меняются.
- **Тесты:** `test_rc_center_throttle` (CR и BF) — короткие пики 1/2/9 тиков и пик на
  границе respawn не ставят latch, устойчивый 1980 dps/15 мс ловится; BF
  `test_fc_sitl_bf_imu_noise` — одиночный отсчёт 1000 рад/с не ставит флаг,
  устойчивое насыщение ставит; `test_flight_control_parity` — новый kind 10
  `overflow_boundary_t204` (`overflow_false_hits=0`, реальный latch ~50 мс);
  `compare_flight_parity.py` — ветка kind 10 и self-test; pid `test_compare_flight_parity.py`.
- **Результаты:** CR `test_fc_parity` 128391/0, BF 128391/0; `test_fc_sitl` 381/0;
  `rc_center_throttle` CR 234/0, BF 1315/0; `fc_sitl_bf_imu_noise` 110/0;
  comparator full cases=96 checks=1231 LevelA/B=0, fast cases=34 checks=433,
  overflow filter 4/32 (kind 10 `false=0/0 ovf=507/509 clear=50.0/50.1ms`);
  self-test 23/0. Свежие логи `acro_7`/`axes_7` (CR и BF, `261227-t204-final`):
  `low_peak=0`, реальные overflow-прогоны сохранены. Подробно —
  `docs/acceptance/T-204-overflow-lowpeak.md`.
