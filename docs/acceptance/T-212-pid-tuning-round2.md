# T-212 — вторая итерация PID-тюнинга 3"/5"/7" (round2)

**Дата:** 2026-12-27
**Ветка:** `task/T-212-pid-tuning-round2b`, база `main` `7d6dc04` (T-212, commit `a1d68d2`).
**Логи PO после T-212:** `output/build/261227-194749-main/windows-x64/betaflight/output/logs`
(14 ручных BF-логов, commit `a1d68d2`).
**Статус:** стартовые правки применены синхронно в `src/fc_sitl/fc_parity.c` и
`src/fc_sitl/bf_host/fc_parity_bf_defaults.h`, уточнены по parity/headless-тестам без ослабления
порогов; unit/smoke/e2e/parity-тесты, CR↔BF comparator, ctest, T-209-лимиты, golden/fixture по
ADR-040 и гейты проходят. Проверка на новых ручных BF-логах после этой сборки — следующий шаг PO.

## 1. Итоговые значения профиля (CR и BF синхронно)

| Класс | P (R/P/Y) | I (R/P/Y) | D (R/P/Y) | D_MIN | TPA | FF (R/P/Y) | FF smooth/jitter/boost |
|---|---|---|---|---|---|---|---|
| 3" | 44/46/70 | 70/74/10 | 56/62/60 | 44/48/0 | 25% @1350 | 100/105/110 | 30/5/5 |
| 5" | 41/43/60 | 76/80/16 | 46/52/48 | 32/36/0 | 38% @1350 | 120/125/125 | 25/7/15 |
| 7" | 50/52/74 | 90/95/12 | 47/52/55 | 35/40/0 | 46% @1350 | 130/135/130 | 30/8/12 |

Остальные параметры:
- **3":** rates 60/60/62; yaw LPF 180; D-term LPF 80/150/150; gyro LPF 250/500/500;
  FF max rate 90%; `iterm_relax_cutoff=16`; `pid_sum_limit_yaw=450`.
- **5":** rates 67/67/70; yaw LPF 160; D-term LPF 75/150/150; gyro LPF 250/500/500;
  FF max rate 90%; `iterm_relax_cutoff=16`; `pid_sum_limit_yaw=450`.
- **7":** rates 55/55/62; yaw LPF 170; D-term LPF 70/140/140; gyro LPF 200/400/400;
  FF max rate 90%; `iterm_relax_cutoff=20`; `pid_sum_limit_yaw=450`.
- Все классы: `iterm_relax=1` (RP), `iterm_relax_type=0` (SETPOINT), `tpa_mode=0` (D),
  `pid_sum_limit=500`, `iterm_limit=400`, остальные фильтры/AG/RC без изменений.
- `include/mt_api/`, ADR, replay-контракт, пресеты и T-209-лимиты не менялись.

## 2. Уточнения относительно стартовых значений (для прохождения проверок)

Стартовые значения из задачи применялись как исходная точка; по тестам/headless-сценариям они
уточнены (пороги не ослаблялись):
- **5":** `D 46/52/48` и `TPA 38%@1350` подтверждены; `d_min` оставлен **32/36/0** (при 30/34
  post-release CR↔BF расходился до >0.03); yaw I поднят **12→16** (при 12 падали внутренние
  yaw settle-пороги `step_yaw_p_0.4`/`r5_step_yaw_0.4`); `iterm_relax_cutoff` **16** вместо 18–20
  (17/18 давали post-release diff 0.0316–0.0454 >0.03, 16 проходит Level A; 15 также проходит).
  Остальные значения совпадают со стартовыми.
- **3":** `I 70/74/10`, `D 56/62/60`, `TPA 25%@1350`, `FF 30/5/5`, rates 60/60/62, yaw LPF 180,
  D-term 80/150/150 подтверждены; для step overshoot ≤25% и settle ≤250 мс/P-порогов уточнены
  **P 44/46/70**, **D_MIN 44/48/0**, **FF 100/105/110**, yaw P yaw=70, `iterm_relax_cutoff=16`
  (при 20 расходился CR↔BF sine gain; при 16 sine и step проходят).
- **7":** применён **per-class компромисс 7LR/7R** без per-preset override (отдельного ABI/ключа
  7R нет): P yaw 74, I yaw 12, D 47/52/55, D_MIN 35/40/0, TPA 46%, yaw rates 62, yaw LPF 170,
  FF 30/8/12, `iterm_relax_cutoff=20`. 7LR не ухудшен; для 7R стартовые D 48/54 и TPA 42%
  отдельно не вынесены — ограничение зафиксировано ниже.

## 3. Метрики до/после

### 3.1 До (по 14 BF-логам PO после T-212, commit a1d68d2)

- **3":** release rebound med/max roll **39.4/161.4**, pitch **39.1/185.4**, yaw **15.3/135.2 °/с**;
  step overshoot max **72.6/60.2/27.4%**; насыщение моторов **87%** при газе ≥1800; D high
  ~**0.17×** low (TPA 40% резал D).
- **5":** rebound roll/pitch med **8–16** / max **40–92 °/с**; TPA 45% → D **0.55×**; токи
  **194.8–195 А**.
- **7LR:** летает хорошо, без существенных жалоб.
- **7R:** лёгкий отскок pitch **16.1** / yaw **17.3 / 127.8 °/с**.
- **Yaw (все классы):** yaw I sat **41–52%**, `pid_sum_limit_yaw=400` давал clamp **25–75%**;
  yaw tracking corr **0.59–0.86** против **0.89–0.99** roll/pitch; yaw rise/t90/lag в **1.5–3×**
  хуже — объективное отставание yaw-контура.

### 3.2 После (headless/parity-сценарии; новые BF-логи PO ещё не записаны)

| Сценарий | CR | BF | Комментарий |
|---|---:|---:|---|
| `r3_step_roll_0.2` overshoot / settle | 23.4% / 161.6 мс | 23.7% / 161.5 мс | цель 3" step ≤25% достигнута |
| `r3_step_pitch_0.2` overshoot / settle | 0.0% / 160.4 мс | 0.0% / 159.9 мс | — |
| `r3_step_yaw_0.4` overshoot / settle | 8.7% / 629.5 мс | 8.7% / 626.9 мс | внутренний порог ≤650 мс |
| `r3_yaw_high_0.8` settle | 800.0 мс | 799.1 мс | внутренний порог ≤900 мс |
| `r5_step_roll_0.2` overshoot / settle | 17.3% / 114.9 мс | 16.8% / 113.3 мс | цель 5" step ≤20% достигнута |
| `r5_step_yaw_0.4` overshoot / settle | 18.2% / 528.2 мс | 18.0% / 524.8 мс | внутренний порог ≤560 мс |
| `step_yaw_p_0.4` overshoot / settle | 15.7% / 625.9 мс | 15.7% / 627.9 мс | внутренний порог ≤650 мс |
| `r7_step_roll_0.2` overshoot / settle | 23.1% / 125.9 мс | 21.4% / 123.4 мс | 7LR/7R общий per-class профиль |
| `r7_step_yaw_0.4` overshoot / settle | 5.7% / 687.5 мс | 5.7% / 688.1 мс | внутренний порог ≤700 мс |

Дополнительно: 5" TPA 38% → эффективный D на полном газе **0.62×**; 3" TPA 25% → **0.75×**;
7" TPA 46% → **0.54×**; `pid_sum_limit_yaw=450`; yaw-рейты подняты (5": 67→70, 3": 55→62,
7": 55→62). Фактические rebound med/max и yaw corr на новых полётных логах после этой сборки
ещё не измерялись — это следующий шаг (нужны новые ручные BF-логи PO на сборке ветки).

**T-209-лимиты (без изменений, тест CR/BF 81/0):** 3"cine max_ibat **127.49 А** (≤127.5),
5free/5racing **194.99 А** (≤195), 7lr **59.85 А** (45/59.85), 7racing **240.30 А** (как до
изменений; тест T-209 проходит).

## 4. Проверки (фактические результаты)

- `test_fc_parity`: cleanroom **128396/0**, betaflight **128396/0**.
- `test_fc_sitl_bf_smoke`: **234/0**.
- `test_flight_control_e2e`: cleanroom **226/0**, betaflight **226/0**.
- `test_flight_control_parity` (full, внутренние пороги): cleanroom **105 cases / 373 checks /
  0 fails**, betaflight **105 / 477 / 0**; fast-набор в ctest PASS.
- CR↔BF comparator (`compare_flight_parity.py`): fast **37 cases / 509 checks / Level A 0 / B 0**,
  full **105 / 1387 / Level A 0 / B 0**; self-test PASS.
- `test_powertrain_current_limit`: cleanroom **81/0**, betaflight **81/0**.
- ctest релевантный: cleanroom **22/22** (2 штатных skip: compare без peer-бинарника),
  betaflight **30/30** (2 штатных skip); включая `det_hover_fc` (новый golden) и `det_hover_bf`
  (новый golden), `fc_sitl_bf_msp` (новая fixture) и `fc_sitl_bf_osd_bb`.
- Golden/fixture по ADR-040 (двойная генерация replay byte-в-байт, 2 replay byte-в-байт,
  `--hash-every 100`, платформа `windows-gcc-local`):
  - `hover_fc`: replay SHA-256 `40215d83a799951729dfd584c1be9d6dc6f0a176046690d470d47f66fbababd9`,
    4801 хеш, hashes SHA-256
    `295928867f35458c30edc40845e8a7d1014713ed80c6aadf846c62b2f9d1ca53`,
    финальный хеш **`0xe4da71d7ad8fa7e8`** (прежний `0xff0178baf37007fa`).
  - `hover_bf`: replay SHA-256 `ed9b27a2802fddd1e7cddf90fe658a79a66b28115a2762afec3eeb1f514e951f`,
    4801 хеш, hashes SHA-256
    `4814221a1bd1a435cceb8f2e25a8ebf88b29f2049c853a389a6b1681cfb497ba`,
    финальный хеш **`0xfbb8baaf12cefe04`** (прежний `0xec908767bac6c756`).
  - `hover`/`step`/`free_fall`/`terminal`/`crash` не менялись, прошли на прежних golden.
  - fixture `tests/fixtures/bf_configurator_e2e_transcript.hex` перегенерирована `--emit`:
    LF SHA-256 `b3f73845a4554148c8a6ba4501cdf1822fdc35adfbbe3d6912f18a03f5f05cda`;
    `--emit` 213/0, проверка с fixture 215/0.
- Гейты: `check_deps` OK (14 модулей, граф ацикличен; 2 штатных WARN об отсутствующих модулях
  audio_synth/platform_fs), `check_flags` CR OK (32 файла) / BF OK (142 файла),
  `check_symbols` CR OK (9 библиотек, 79693 инструкций) / BF OK (10 библиотек, 150139 инструкций),
  `check_mojibake` OK (817 файлов, 140 бинарных пропущено), `git diff --check` — exit 0.
- Обновлены `docs/perf/mt_sim.md` (секция T-212 round2), golden/replay/fixture, тесты.
  Не менялись: `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, старые `docs/acceptance/T-196*`,
  `T-211*`, `T-212-intermediate*`, пользовательские untracked JSON, `include/mt_api/`, ADR,
  replay-контракт, T-209-лимиты.

## 5. Ограничения и что осталось

1. **Нет per-preset override 7R:** отдельного ключа/ABI для 7R vs 7LR нет; применён per-class
   компромисс (`D 47/52/55`, `TPA 46%`, `yaw I 12/D 55`, `P yaw 74`, yaw rates 62, LPF 170).
   Для 7R стартовые `D 48/54`, `TPA 42%` отдельно не вынесены; 7LR не ухудшен.
2. **Отклонения от стартовых значений по тестам:** 5" `iterm_relax_cutoff=16` (не 18–20),
   `yaw I=16` (не 12), `D_MIN=32/36`; 3" `P 44/46/70`, `D_MIN=44/48/0`, `FF 100/105/110`,
   yaw `P=70`, `iterm_relax_cutoff=16` (не 20). Все — вынужденные компромиссы для Level A/B 0 и
   внутренних settle/sine-порогов без их ослабления.
3. **Нет новых полётных BF-логов после round2:** целевые показатели PO по rebound med/max
   (3" ≤18/110, 5" ≤6/40, 7R ≤10/70, 7LR не хуже) и yaw rebound med ≤12/8/10, t90/rise/lag ↓,
   yaw corr ≥0.85 подтверждены только headless-сценариями; требуется запись новых логов PO на
   сборке ветки и повторный анализ rebound/saturation/yaw corr.
4. **Golden обновлены локально** (Windows clang-cl 23.1.3, платформа `windows-gcc-local`);
   окончательная сверка на CI Linux/MSVC — после слияния PR.
5. **CI-гейты:** локальные гейты и релевантный ctest зелёные; полный CI прогоняется после
   слияния/на PR (PR не слит).
