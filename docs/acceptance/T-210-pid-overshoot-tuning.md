# T-210 — коррекция PID/фильтров по новым BF-логам (устранение отскоков/overshoot)

**Дата:** 2026-12-27
**Задача:** T-210 — подбор/коррекция PID по новым BF-логам PO (жалоба: заметные отскоки
назад по yaw почти на всех пресетах, по pitch/roll — на некоторых, сильнее всего на 3").
**Ветка:** `task/T-210-pid-overshoot-tuning`, база `main` (`0627869`).
**Сборки:** `build/windows-clangcl-cleanroom` (cleanroom, clang-cl 23.1.3 + lld-link) и
`build/windows-clangcl` (Betaflight 4.5.1 host-HAL).
**Статус:** базовая коррекция профиля применена синхронно в CR и BF; unit/smoke/e2e/parity
тесты и компаратор CR↔BF (fast/full, Level A/B) проходят; golden `hover_fc`/`hover_bf` и
CLI-фикстура перегенерированы по ADR-040. Паритет CR↔BF на полёте и парная перепроверка
T-211 этой задачей не заявляются. Публичный ABI `include/mt_api/`, ADR, `docs/STATUS.md`,
`docs/ORCHESTRATOR_LOG.md`, `docs/acceptance/T-196-flight-acceptance.md` и пользовательские
JSON не изменялись.

## 1. Исходные метрики (read-only анализ новых BF-логов PO, сборка `261227-150748-main`, commit `0627869`)

Логи: `output/build/261227-150748-main/windows-x64/betaflight/output/logs` — сессии
`20261227-081638` (3" cinewhoop), `081718` (5" freestyle), `081757` (7" longrange),
`081842` (5" racing), `081929` и `081958` (7" racing).

Стартовая оценка (использована как исходная точка; в отчёте не пересчитывалась):

- **3":** release roll median 23.9 °/с / 9.3 % (max 78.5 / 23.5 %), pitch 59.2 / 11.9 %
  (max 108.1 / 48.3 %), yaw 101.7 / 25.4 % (max 134.3 / 38 %); settle10 yaw 262/462 мс
  (5/11); step overshoot roll/pitch median 3.9/3.6 %, max 28.8/20.5 %; iterm yaw в
  насыщении 41 % времени; 3" — худший pitch/roll.
- **5" freestyle:** roll/pitch median отскок 3.1/6.2 °/с; yaw 13.6/169.8 °/с
  (7.4/26.3 %), settle10 yaw 180/324 мс (2/9).
- **5" racing:** roll/pitch median 6.2/13.9 °/с; yaw 95.7/177.9 (22.6/29.9 %),
  settle10 248/396 мс (10/14); yaw tracking corr 0.66.
- **7" longrange:** roll/pitch median 5.3/5.4 °/с; yaw 15.1/134.9 °/с (6.2/26.8 %),
  settle10 273/363 мс (9/12).
- **7" racing (081929/081958):** roll median 8.5/4.4 °/с, pitch 14.8/17.1 °/с
  (max 28.7/81.9), yaw 16.3/14.1 °/с (max 84.1/114.8 °/с), settle10 yaw 216/414 и
  86/365 мс; impact/overflow-окна (081929 26.1–26.5 с; 081958 33.69–33.95 и
  36.31–36.36 с) исключены из метрик.
- Причина yaw-отскоков: I-терм yaw (в `fc_parity.c:1044` `ki × 2.5`) часто насыщается
  (`|I|≥390`: 3" 41 %, 5F 25 %, 7LR 37 %, 5R 20.5 %); на пересечении нуля I остаётся
  противоположным −280…−128, а P уже тормозит; yaw corr/slope низкие 0.66–0.84 / 0.40–0.65.

## 2. Изменения профиля (синхронно `src/fc_sitl/fc_parity.c` и
`src/fc_sitl/bf_host/fc_parity_bf_defaults.h`)

Класс 5" является baseline `fc_parity_default()`/`bf_host_parity_default()`; отдельные
per-preset overrides не потребовались — базовые значения покрывают freestyle/racing
(5" Racing и 7" Racing parity-сценарии проходят). `iterm_relax` не менялся
(`1 = RP`, предупреждение о несовпадении enum CR↔BF учтено; маппинг не трогался).

| Класс | Параметр | Было | Стало |
|---|---|---|---|
| 5" (baseline) | P / I / D | 45/47/50, 80/84/20, 40/46/12 | **45/47/56, 80/84/18, 40/46/35** |
| 5" | d_min / FF / rates | 30/34/0, 120/125/120, 67/67/67 | без изменений |
| 5" | TPA / yaw LPF | 65 % / 1350, 120 Гц | 65 % / 1350, **140 Гц** |
| 5" | gyro LPF / dterm LPF | 250/500/500, 75/150/150 | без изменений |
| 5" | FF smooth / jitter / boost | 25 / 7 / 15 | **30 / 8 / 12** |
| 3" cinewhoop | P / I / D | 50/52/72, 82/86/24, 42/48/30 | **44/46/70, 82/86/16, 46/52/45** |
| 3" | d_min / FF | 32/36/0, 125/130/125 | **30/34/0, 100/105/125** |
| 3" | rates (roll/pitch/yaw) | 60/60/60 | **60/60/55** |
| 3" | TPA / yaw LPF | 60 % / 1350, 150 | 60 % / 1350, 150 (bp задан явно) |
| 3" | gyro LPF / dterm LPF | (наслед. 250/500/500), 80/160/160 | 250/500/500 (явно), **75/145/145** |
| 3" | FF smooth / jitter / boost | 25 / 7 / 15 | **35 / 9 / 10** |
| 7" longrange/racing | P / I / D | 50/52/70, 90/95/25, 45/50/30 | **50/52/72, 90/95/18, 45/50/45** |
| 7" | d_min / FF / rates / TPA / yaw LPF | 35/40/0, 130/135/130, 55/55/55, 60 %/1350, 150 | без изменений |
| 7" | gyro LPF / dterm LPF | 200/400/400, 70/140/140 | без изменений |
| 7" | FF smooth / jitter / boost | 25 / 7 / 15 | **30 / 8 / 12** |

**Отклонение от рекомендованных стартовых значений:** 5" yaw I оставлен **18** вместо 15.
При I=15 существующая e2e-проверка затухания после release на full-stick yaw
(`test_flight_control_e2e`, окно T+0.5…1.0 с, порог `<0.25` рад/с) даёт
**0.4044 рад/с (CR) / 0.4072 (BF)**; при I=18 — **0.1837 / 0.1856** рад/с.
Yaw D=35 при этом сохранён, а overshoot step-yaw снижен с 30 % до ~22 % (при I=15 было
~16 %); лучшее затухание и сохранение tracking выбраны как компромисс по существующему
критерию. Остальные значения соответствуют рекомендациям PO.

## 3. Результаты проверок и замеры до/после

### 3.1. Step/release/overshoot в parity-сценариях (CR; BF совпадает в пределах Level A/B)

Метрики `test_flight_control_parity --json` (до — HEAD `0627869`, после — этот профиль):

| Сценарий | Overshoot %, до → после | Settle, мс до → после | Mean, рад/с до → после |
|---|---|---|---|
| `step_yaw_p_0.2` (5") | 30.0 → 21.9 | 477.2 → 491.8 | 0.654 → 0.665 |
| `step_yaw_p_0.4` (5") | 30.0 → 22.0 | 794.4 → 573.6 | 2.135 → 2.172 |
| `doublet_yaw` (5") | 30.0 → 22.0 | 796.6 → 573.0 | 2.135 → 2.172 |
| `yaw_high_p_0.6` | 28.6 → 21.4 | 848.4 → 825.9 | 4.456 → 4.548 |
| `yaw_high_p_0.8` | 12.6 → 10.2 | 1135.6 → 953.5 | 7.966 → 8.087 |
| `yaw_high_p_1.0` | 2.8 → 2.4 | 1241.0 → 1040.5 | 11.785 → 11.796 |
| `r5_step_yaw_0.4` | 32.2 → 24.4 | 654.9 → 479.8 | 2.138 → 2.158 |
| `r5_yaw_high_1.0` | 6.5 → 4.6 | 1007.4 → 825.8 | 12.028 → 12.142 |
| `r3_step_roll_0.2` | 29.0 → 31.9 | 204.8 → 228.8 | 0.614 → 0.615 |
| `r3_step_pitch_0.2` | 0.0 → 0.0 | 193.2 → 219.4 | −0.614 → −0.614 |
| `r3_step_yaw_0.4` | 37.3 → 21.3 | 735.1 → 569.6 | 1.930 → 1.847 |
| `r3_yaw_high_0.8` | 9.7 → 9.8 | 1123.2 → 729.0 | 7.348 → 6.985 |
| `r3_yaw_high_1.0` | 9.5 → 8.2 | 1212.4 → 848.2 | 9.501 → 9.479 |
| `r7_step_roll_0.2` | 21.3 → 21.6 | 122.2 → 123.6 | 0.579 → 0.579 |
| `r7_step_pitch_0.2` | 0.0 → 0.0 | 122.1 → 123.6 | −0.579 → −0.579 |
| `r7_step_yaw_0.4` | 28.1 → 15.7 | 691.2 → 610.9 | 1.813 → 1.862 |
| `r7_yaw_high_0.6` | 26.9 → 14.0 | 786.5 → 650.5 | 3.725 → 3.844 |
| `r7_yaw_high_1.0` | 2.7 → 2.2 | 1115.4 → 784.4 | 9.731 → 9.772 |

BF-замеры (полный набор) дают те же изменения в пределах допусков Level A/B:
`step_yaw_p_0.4` 30.0 → 21.9 % / 796.8 → 573.6 мс; `r3_step_yaw_0.4` 37.3 → 21.2 % /
735.4 → 569.8 мс; `r7_step_yaw_0.4` 28.1 → 15.7 % / 698.1 → 610.5 мс;
`r3_yaw_high_1.0` 9.5 → 8.2 % / 1212.4 → 847.5 мс.
Добавлены локальные регрессионные проверки в `tests/unit/test_flight_control_parity.c`:
yaw step/doublet overshoot ≤26 %, settle-границы, 3" roll/pitch overshoot/settle,
high-yaw settle (сим-тики, без wall-clock).

### 3.2. Тесты и компаратор

| Проверка | Команда | Результат |
|---|---|---|
| CR build | `cmake --build build\windows-clangcl-cleanroom --parallel 6` | OK |
| BF build | `cmake --build build\windows-clangcl --parallel 6` | OK |
| `test_fc_parity` CR/BF | `test_fc_parity.exe` | `checks=128394 fails=0` оба |
| `test_fc_sitl_bf_smoke` | `test_fc_sitl_bf_smoke.exe` | `checks=234 fails=0` |
| `test_flight_control_e2e` CR/BF | `test_flight_control_e2e.exe` | `checks=226 fails=0` оба |
| `rc_center_throttle` CR/BF | `test_rc_center_throttle.exe` | 234/0 и 1315/0 |
| Parity fast CR/BF | `test_flight_control_parity.exe --fast` | CR `37/147/0`, BF `37/183/0` |
| Parity full CR/BF | `test_flight_control_parity.exe` | CR `105/355/0`, BF `105/459/0` |
| Comparator fast | `python tests\tooling\compare_flight_parity.py --fast --a ...cleanroom... --b ...betaflight...` | `cases=37 checks_passed=509 n/a=0 LevelA_fails=0 LevelB_fails=0` |
| Comparator full | та же команда без `--fast` | `cases=105 checks_passed=1387 n/a=0 LevelA_fails=0 LevelB_fails=0` |
| Comparator self-test | `python tests\tooling\test_compare_flight_parity.py --script tests\tooling\compare_flight_parity.py` | `checks=23 fails=0` |
| E2E release (5" full-stick yaw) | `test_flight_control_e2e.exe` | post_mean CR 0.1837 / BF 0.1856 рад/с (<0.25) |
| ctest cleanroom (релевантный набор) | `ctest --test-dir build\windows-clangcl-cleanroom -R "^(fc_parity_unit|...|det_hover_fc|...)$"` | 26/26 PASS |
| ctest betaflight (релевантный набор) | аналогично для `build\windows-clangcl` + `fc_sitl_bf_*` | 27/27 PASS |
| det_math/детерминизм | `det_math_gate`, `det_hover`, `det_step`, `det_terminal`, `det_crash`, `det_hover_fc`/`det_hover_bf` | PASS (6+6) |

Дополнительная проверка T-209 (токи/насыщение не ухудшены, профиль управления не меняет
powertrain): `test_powertrain_current_limit.exe` — `checks=81 fails=0` в CR и BF;
фактические значения: 3" `max_ibat=127.49` А, 5" free/racing `194.99` А,
7" LR `59.85` А / `tail=45.00` А, 7" Racing `240.30` А (`max_motor=60.00` А) —
в пределах целевых T-209. `flight_log_e2e` PASS в обоих ctest-наборах.

### 3.3. Golden, replay и фикстура (процедура ADR-040 / `docs/perf/mt_sim.md`)

- `hover_fc` (480 000 тиков, cleanroom): двойная генерация replay байт-в-байт
  (SHA-256 `7a1c6ba237ff21f4a33a62d7f7d7ed98b7dcadc72459c74b221197ff846c6628`),
  3 replay байт-в-байт (hashes SHA-256
  `d4e7c0705671267fbe6408d62730a9d72195c053976d0dff182e1cc50f6fbd06`), 4801 хеш,
  `replay_crc32=0x8bcd7abe`, финальный хеш **`0xc9f454cdbc82e61a`** (прежний
  `0x56ac7eec007055d9`; первое расхождение — тик 5300: `0x63aeb68d69718e32` →
  `0xcf98a9341e84a065`).
- `hover_bf` (480 000 тиков, betaflight): replay SHA-256
  `5b428cee7c44a27b3c5206fd14c4e0ef248ef50c97ca65181d021136d8cba347`, 3 replay
  байт-в-байт (hashes SHA-256
  `f1f7a98effc73a19f6c1dad81d4fa8a12b55f735a026173fbc6bcd8cb2e9a6d5`), 4801 хеш,
  `replay_crc32=0x0c3b5d81`, финальный хеш **`0x9e0855c7bc60e7d9`** (прежний
  `0x913887f9db7a6996`; первое расхождение — тик 100: `0xf5cd73771dc404f1` →
  `0x7f1da2524c9580b6`).
- `hover`/`step`/`free_fall`/`terminal`/`crash` не менялись и прошли на прежних golden.
- `tests/fixtures/bf_configurator_e2e_transcript.hex` перегенерирована штатным
  `test_fc_sitl_bf_msp.exe --emit` (LF SHA-256
  `756985f50c575625af1e75c9ff64fbfefda1b63c84e1284d01feaba891b98fc0`); `test_fc_sitl_bf_msp`
  215/0.
- `det_hover_fc` (cleanroom) и `det_hover_bf` (betaflight) PASS после обновления golden.

### 3.4. Replay новых ручных BF-логов

`scripts/replay_bf_log_in_cr.py` на новом CR-бинарнике: 6/6 сессий OK,
`output/build/261227-150748-main/windows-x64/replay_cr_t210_after/manifest.json`
(`all_ok=true`; RC/t_ms/closed совпадают с BF-источником). Для сравнения сохранён
baseline-replay `replay_cr_t210` (старый профиль) на тех же RC; единого строгого
метрического вывода по release-событиям на ручных логах не делалось (мало
автоматически выделенных release-событий при текущей эвристике), поэтому основным
доказательством до/после служат parity step/doublet-замеры выше и e2e-критерий release.

## 4. Изменённые файлы

- Production: `src/fc_sitl/fc_parity.c`, `src/fc_sitl/bf_host/fc_parity_bf_defaults.h`.
- Тесты: `tests/unit/test_fc_parity.c`, `tests/unit/test_fc_sitl_bf_smoke.c`,
  `tests/unit/test_flight_control_e2e.c`, `tests/unit/test_flight_control_parity.c`
  (значения профиля + T-210 регрессионные сверки + допуск квантования PG для tuned-фильтров).
- Golden/replay/fixture: `tests/replays/hover_{fc,bf}.mtreplay`,
  `tests/determinism/golden/hover_{fc,bf}.hashes`,
  `tests/fixtures/bf_configurator_e2e_transcript.hex`.
- Документация: `docs/acceptance/T-210-pid-overshoot-tuning.md`,
  `docs/perf/mt_sim.md` (секция T-210).
- Без изменений: `include/mt_api/`, ADR, пресеты, `research/`, `docs/STATUS.md`,
  `docs/ORCHESTRATOR_LOG.md`, `docs/acceptance/T-196-flight-acceptance.md`,
  пользовательские `input_profile_custom.json`, `settings_calibration.json`,
  `settings_ui.json`.

## 5. Гейты

| Проверка | Результат |
|---|---|
| `python scripts\check_deps.py --root . --modules modules.json` | OK (14 модулей, граф ацикличен; штатные WARN) |
| `python scripts\check_flags.py --compile-commands ...` (CR и BF) | OK (32 / 142 файла, clang-cl) |
| `python scripts\check_symbols.py --build-dir ... --platform windows` (CR и BF) | OK (9 библиотек, 79683 инстр.; 10, 150128) |
| `python scripts\check_mojibake.py` | OK (815 файлов) |
| `git diff --check -- <файлы T-210>` | чисто |

## 6. Ограничения и следующий шаг

- 5" yaw I скорректирован 15→18 по e2e-критерию затухания после release (см. §2);
  остаточный tail и насыщение I на новых ручных логах нужно проверить на свежей
  Windows-сборке с этим профилем.
- Per-preset overrides для Racing не добавлялись: базовые класс-профили проходят
  parity/e2e-сценарии; при появлении звона на новых ручных racing-логах допустимы
  небольшие overrides отдельной задачей (без ABI/архитектурных изменений).
- `iterm_relax` и маппинг enum CR↔BF не менялись (оставлен RP=1); отдельная проверка
  маппинга — вне T-210.
- Парная перепроверка паритета на новых логах (T-211) не начиналась; долгосрочный
  хаотический дрейф F-1 остаётся вне области этого тюнинга.
- Golden обновлены локально (Windows clang-cl 23.1.3, платформа `windows-gcc-local`);
  окончательная сверка на CI Linux/MSVC — после слияния/прогона CI.
