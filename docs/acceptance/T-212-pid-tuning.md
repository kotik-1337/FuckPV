# T-212 — этап PID-тюнинга по новым BF-логам (устранение «пружины» и просадки D на газе)

**Дата:** 2026-12-27
**Задача:** T-212 — коррекция PID/TPA/FF по новым ручным BF-логам PO (сборка 185624, commit `549618a`,
профиль T-210) и результатам read-only анализа: 3" «пружинит» по всем осям и плохо реагирует на газ,
5F/5R стали хуже (больше пружинят), 7LR летает хорошо, 7R слегка пружинит.
**Ветка:** `task/T-212-pid-tuning`, база `main` (`549618a`).
**Сборки:** `build/windows-clangcl-cleanroom` (cleanroom, clang-cl 23.1.3 + lld-link) и
`build/windows-clangcl` (Betaflight 4.5.1 host-HAL).
**Статус:** значения применены синхронно в CR и BF-зеркале; unit/smoke/e2e/parity-тесты,
компаратор CR↔BF (fast/full, Level A/B), релевантный ctest, токовые проверки T-209 и golden/fixture
по ADR-040 проходят. Нужна проверка на новых ручных BF-логах после сборки этой ветки (см. §6).

## 1. Исходные данные (новые ручные BF-логи PO, сборка `261227-185624-main`)

Логи: `output/build/261227-185624-main/windows-x64/betaflight/output/logs` — 9 сессий:
`115752` (3"), `115939` (5F), `120048/120113/120141` (7LR), `120245` (5R),
`120332/120448/120520` (7R). Read-only анализ (использован как исходная точка):

- **3":** release roll med/max 31.5/199.5 °/с (10.0/59.8 %), pitch 27.6/142.1 (10.8/63.4 %),
  yaw 22.9/115.9 (11.0/32.0 %), settle10 yaw 327/412 (12/13), tracking corr roll/pitch/yaw
  0.922/0.844/0.713; step over max 36.4/38.8/16.1 %; насыщение моторов 37.8 % всего и 86 % при
  `rc_t≥1800`; чистые газовые панчи дают roll/pitch P2P 35–67 °/с и до 107/148 °/с max,
  насыщение 70–93 %, `accZ` 0.6g→4g; TPA 60 % режет эффективный D на полном газе до ~0.45×;
  I roll/pitch не насыщен; FF в чистых газовых эпизодах ~0.
- **5F/5R:** roll/pitch release med/max у 5F 17.9/79.0 и 12.2/193.7 °/с, у 5R 34.3/108.5 и
  28.8/75.1; yaw существенно лучше (5R corr 0.662→0.947, rebound 95.7/177.9→24.2/51.8);
  tracking roll/pitch упал (5F 0.986/0.965→0.931/0.897; 5R 0.968/0.942→0.955/0.892);
  в T-210 у 5" менялись FF smooth/jitter/boost 25/7/15→30/8/12, yaw I/D; TPA 65 % режет D на
  высоком газе.
- **7LR/7R:** 7LR в целом хорошо; 7R слегка пружинит (roll release med/max 14.6/99.1, 34.4/71.5,
  15.9/88.5; pitch 18.3/180.1, 14.5/57.3, 12.3/116.1; yaw улучшен 6.5–14.4 med / 42–68 max;
  pitch reversal 7R_c +28.9 % на t=12389 мс).
- **Токи:** 3" 98.25 А, 5" 194.4–194.9 А (лимит 195), 7LR 48.9–59.84 А (45/59.85), 7R 240.3 А
  (4×60); 495 А нет. Low SoC на 3" (0.301) и 7R (0.159–0.175) может усиливать просадку.

## 2. TPA: проверка направления эффекта и синхронности CR↔BF

В профиле TPA — процент **снижения** D на высоком газе (`tpa_mode=0` = D). В CR
(`fc_update_tpa`, `fc_parity.c`) и BF (`pidUpdateTpaFactor`, `pid.c`; `D = preTpaD * tpaFactor`)
формула одинакова:

- `tpa_factor = 1 - tpa_rate_pct/100` на полном газе (при breakpoint 1350 мкс, `tb=0.35`:
  `tpaMultiplier = (0.01*tpa_rate_pct)/(1-tb)`, `rate = tpaMultiplier*(1-tb) = 0.01*tpa_rate_pct`);
- было 60 % → 0.40× D, 65 % → 0.35× D;
- стало 40 % → **0.60× D** (3"), 45 % → **0.55× D** (5"), 50 % → **0.50× D** (7") — эффективный D
  на полном газе вырос, а не упал; ниже breakpoint (в т.ч. на hover-сценариях parity) TPA не
  влияет. `tpa_mode`, breakpoint 1350 и `tpa_low` не менялись; BF и CR применяют одинаково
  (синхронизация полей проверяется `test_fc_parity` и BF PG readback/smoke).

## 3. Внесённые изменения (синхронно `src/fc_sitl/fc_parity.c` и
`src/fc_sitl/bf_host/fc_parity_bf_defaults.h`)

Per-class архитектура сохранена, per-preset overrides для 5R/7R не вводились; `iterm_relax=1/RP`,
TPA-mode, rates и фильтры не менялись.

| Класс | Параметр | Было (T-210) | Стало (T-212) |
|---|---|---|---|
| 3" cinewhoop | P / I / D | 44/46/70, 82/86/16, 46/52/45 | **40/42/68, 78/82/16, 46/52/45** |
| 3" | d_min / TPA | 30/34/0, 60 %/1350 | **32/36/0, 40 %/1350** |
| 3" | FF / rates / фильтры | 100/105/125, 60/60/55, 250/500/500, 75/145/145, yaw 150, FF 35/9/10 | без изменений |
| 5" (baseline) | P / I / D | 45/47/56, 80/84/18, 40/46/35 | **41/43/56, 76/80/18, 42/48/35** |
| 5" | d_min / TPA | 30/34/0, 65 %/1350 | **32/36/0, 45 %/1350** |
| 5" | FF smooth/jitter/boost | 30/8/12 | **25/7/15** |
| 5" | FF / yaw / фильтры | 120/125/120, yaw P56/I18/D35, rates 67/67/67, yaw LPF 140, gyro 250/500/500, dterm 75/150/150 | без изменений |
| 7" | TPA | 60 %/1350 | **50 %/1350** |
| 7" | P/I/D/FF/rates/фильтры/yaw | 50/52/72, 90/95/18, 45/50/45, 130/135/130, 55/55/55, 200/400/400, 70/140/140, yaw 150, FF 30/8/12 | без изменений |

**Итерация 1 → 2 (обязательная коррекция по parity):** при стартовом 3" yaw P=64 полный parity
дал провал существующей проверки `T-210 3in high yaw settle <= 900 ms`: `r3_yaw_high_0.8`
settle 931.0 мс (CR) / 931.8 мс (BF) против 729 мс до; `r3_yaw_high_1.0` 1067/1068 мс против 848 мс
до; `r3_step_yaw_0.4` settle 594.6/593.8 мс против 569.6/569.8 мс. Порог не ослаблялся:
3" yaw P поднят до **68**; повторный прогон: `r3_yaw_high_0.8` settle **715.5/715.9 мс**,
`r3_yaw_high_1.0` **827.9/828.1 мс**, `r3_step_yaw_0.4` **577.8/579.1 мс** (overshoot
21.8 %), full parity проходит. Остальные значения стартового набора подтверждены.

## 4. Результаты проверок и замеры до/после

### 4.1. Parity-сценарии (step/release; CR и BF, сим-тики)

До — HEAD `549618a` (T-210), после — профиль T-212; формат «overshoot %, settle мс».
BF-значения отличаются в пределах Level A/B.

| Сценарий | CR до → после | BF до → после |
|---|---|---|
| `step_yaw_p_0.2` (5") | 21.9/491.8 → 21.8/491.1 | 22.0/498.5 → 21.8/498.0 |
| `step_yaw_p_0.4` (5") | 22.0/573.6 → 21.8/573.2 | 22.0/573.6* → 21.8/572.9 |
| `doublet_yaw` (5") | 22.0/573.0 → 21.8/572.8 | 22.0/573.0* → 21.8/573.0 |
| `yaw_high_p_0.6` | 21.4/825.9 → 21.4/825.4 | 21.4/825.9* → 21.4/826.6 |
| `yaw_high_p_0.8` | 10.2/953.5 → 10.2/953.5 | 10.2/953.5* → 10.2/955.9 |
| `yaw_high_p_1.0` | 2.4/1040.5 → 2.4/1040.6 | 2.4/1040.5* → 2.4/1041.4 |
| `r5_step_yaw_0.4` | 24.4/479.8 → 24.2/478.9 | 24.4/479.8* → 24.1/476.9 |
| `r5_yaw_high_1.0` | 4.6/825.8 → 4.6/825.9 | 4.6/825.8* → 4.7/818.4 |
| `step_roll_p_0.2` (5") | 17.6/112.2 → 15.9/120.9 | 17.3/113.2 → 15.3/122.6 |
| `step_roll_p_0.4` (5") | 6.2/199.2 → 4.6/198.4 | 6.1/200.6 → 4.5/203.0 |
| `step_roll_p_1.0` (5") | 2.7/228.5 → 3.6/213.8 | 2.6/229.2 → 3.6/212.4 |
| `doublet_roll` (5") | 6.2/195.6 → 4.6/110.4 | 6.1/196.0 → 4.5/110.9 |
| `dstep_roll_p` (5") | 6.5/191.5 → 5.3/122.6 | 6.5/192.1 → 5.4/123.1 |
| `dstep_pitch_p` (5") | 0.0/179.6 → 0.0/122.9 | 0.0/181.0 → 0.0/123.8 |
| `r5_step_roll_0.2` | 19.4/106.2 → 17.1/113.9 | 19.1/105.6 → 17.0/113.0 |
| `r3_step_roll_0.2` | 31.9/228.8 → 31.0/240.4 | 32.3/225.6 → 31.6/238.9 |
| `r3_step_pitch_0.2` | 0.0/219.4 → 0.0/228.0 | 0.0/218.0 → 0.0/223.4 |
| `r3_step_yaw_0.4` | 21.3/569.6 → 21.8/577.8 | 21.2/569.8 → 21.8/579.1 |
| `r3_yaw_high_0.8` | 9.8/729.0 → 9.9/715.5 | 9.8/729.0* → 9.9/715.9 |
| `r3_yaw_high_1.0` | 8.2/848.2 → 8.2/827.9 | 8.2/848.2* → 8.2/828.1 |
| `r7_step_roll_0.2` | 21.6/123.6 → 21.6/123.6 | 21.4/123.2 → 21.4/123.2 |
| `r7_step_pitch_0.2` | 0.0/122.1 → 0.0/123.6 | 0.0/122.1* → 0.0/123.2 |
| `r7_step_yaw_0.4` | 15.7/610.9 → 15.7/610.9 | 15.7/610.5 → 15.7/610.5 |
| `r7_yaw_high_0.6` | 14.0/650.5 → 14.0/650.5 | 14.0/650.5* → 14.0/649.6 |
| `r7_yaw_high_1.0` | 2.2/784.4 → 2.2/784.4 | 2.2/784.4* → 2.2/785.0 |

\* значения BF «до» — из полного прогона T-210 (`docs/acceptance/T-210-pid-overshoot-tuning.md`);
для fast-сценариев до/после также сверены отдельными JSON-прогонами.

Наблюдения: на 5" снижены overshoot roll и settle doublet/dstep (`doublet_roll` 195.6→110.4 мс,
`dstep_roll` 191.5→122.6, `dstep_pitch` 179.6→122.9), при небольшом росте settle одиночного
малого шага (+8–9 мс) и `post_max` (например, `step_pitch_p_1.0` 0.086→0.166 рад/с — вклад
возврата FF smooth/jitter/boost и роста D; e2e-порог release на full-stick yaw при этом
`0.1836/0.1855 рад/с < 0.25`). На 3" уменьшены overshoot/pitch/roll и улучшен settle высокого
yaw (729→715.5 / 848→828 мс); на 7" при hover-сценариях без изменений (единственное изменение —
TPA на высоком газе). E2E `test_flight_control_e2e` проходит оба backend (226/0).

### 4.2. Тесты, компаратор, ctest

| Проверка | Команда | Результат |
|---|---|---|
| `test_fc_parity` CR/BF | `build/windows-clangcl-cleanroom|clangcl/test_fc_parity.exe` | `checks=128394 fails=0` оба |
| BF smoke | `build/windows-clangcl/test_fc_sitl_bf_smoke.exe` | `checks=234 fails=0` |
| E2E CR/BF | `test_flight_control_e2e.exe` | `checks=226 fails=0` оба; yaw full-stick release `0.1836/0.1855` рад/с |
| Parity fast CR/BF | `test_flight_control_parity.exe --fast` | CR `37/147/0`, BF `37/183/0` |
| Parity full CR/BF | `test_flight_control_parity.exe --json ...` | CR `105/373/0`, BF `105/477/0` |
| Comparator fast | `compare_flight_parity.py --fast ...` | `cases=37 checks_passed=509 LevelA_fails=0 LevelB_fails=0` |
| Comparator full | `compare_flight_parity.py ...` | `cases=105 checks_passed=1387 LevelA_fails=0 LevelB_fails=0` |
| Comparator self-test | `test_compare_flight_parity.py` | `checks=23 fails=0` |
| ctest cleanroom (релевантный) | `ctest --test-dir build/windows-clangcl-cleanroom -R ...` | 12/12 PASS (1 штатный SKIP compare без peer) |
| ctest betaflight (релевантный) | `ctest --test-dir build/windows-clangcl -R ...` | 13/13 PASS (1 штатный SKIP) |
| T-209 токи | `test_powertrain_current_limit.exe` CR/BF | `checks=81 fails=0` оба |

T-209 фактические значения: 3" `max_ibat=127.49` А (≤127.5), 5" free/racing `194.99` А (≤195),
7LR `59.85` А / `tail=45.00` А, 7R `240.30` А (`max_motor=60.00`); 495 А нет.

### 4.3. Golden, replay и фикстура (процедура ADR-040 / `docs/perf/mt_sim.md`)

- `hover_fc` (480 000 тиков, cleanroom): двойная генерация replay байт-в-байт (SHA-256
  `93c5d6b0f60ce6208b54cb0e66a0b19bd5e5c3b72c44f488b80cf6e016b168de`), 3 replay байт-в-байт
  (hashes SHA-256 `c5a84b8c03429d9b300955f88ff5c9e31476697b20311346a2299dd7d767ef2f`), 4801 хеш,
  `replay_crc32=0xf75319da`, финальный хеш **`0xff0178baf37007fa`** (прежний
  `0xc9f454cdbc82e61a`; первое расхождение — тик 5300: `0xcf98a9341e84a065` →
  `0xbaa477c3d1a3cd47`).
- `hover_bf` (480 000 тиков, betaflight): двойная генерация replay байт-в-байт (SHA-256
  `0d32b618a2cf237c1d68d3ee6b26ad1f4976767890062f37b7f4b4f63057e140`), 3 replay байт-в-байт
  (hashes SHA-256 `d7b319e95a9508e12242e6e769f8ca91d6406ca53748748c32b85d7cbe477a41`), 4801 хеш,
  `replay_crc32=0xd3816484`, финальный хеш **`0xec908767bac6c756`** (прежний
  `0x9e0855c7bc60e7d9`; первое расхождение — тик 100: `0x7f1da2524c9580b6` →
  `0xe0f301ba1da824e3`).
- `hover`/`step`/`free_fall`/`terminal`/`crash` не менялись и прошли на прежних golden;
  `det_hover_fc`/`det_hover_bf` PASS.
- `tests/fixtures/bf_configurator_e2e_transcript.hex` перегенерирована штатным
  `test_fc_sitl_bf_msp.exe --emit` (LF SHA-256
  `5e5306529d3898df72b8e331bffe998c12fdd227987740f89bdbb5d838729c3a`); `fc_sitl_bf_msp`
  прошёл в ctest.

## 5. Гейты

| Проверка | Результат |
|---|---|
| `python scripts\check_deps.py --root . --modules modules.json` | OK (14 модулей, граф ацикличен; штатные WARN) |
| `python scripts\check_flags.py --compile-commands build/windows-clangcl-cleanroom/compile_commands.json` | OK (32 файла, clang-cl) |
| `python scripts\check_flags.py --compile-commands build/windows-clangcl/compile_commands.json` | OK (142 файла, clang-cl) |
| `python scripts\check_symbols.py --build-dir build/windows-clangcl-cleanroom --platform windows` | OK (9 библиотек, 79687 инстр.) |
| `python scripts\check_symbols.py --build-dir build/windows-clangcl --platform windows` | OK (10 библиотек, 150125 инстр.) |
| `python scripts\check_mojibake.py` | OK (816 файлов) |
| `git diff --check` (файлы T-212) | чисто |

## 6. Изменённые файлы и ограничения

- Production: `src/fc_sitl/fc_parity.c`, `src/fc_sitl/bf_host/fc_parity_bf_defaults.h`.
- Тесты: `tests/unit/test_fc_parity.c`, `tests/unit/test_fc_sitl_bf_smoke.c`,
  `tests/unit/test_flight_control_e2e.c` (ожидания новых значений профиля; существующие
  parity-пороги не ослаблялись).
- Golden/replay/fixture: `tests/replays/hover_{fc,bf}.mtreplay`,
  `tests/determinism/golden/hover_{fc,bf}.hashes`, `tests/fixtures/bf_configurator_e2e_transcript.hex`.
- Документация: `docs/acceptance/T-212-pid-tuning.md`, `docs/perf/mt_sim.md` (секция T-212).
- Без изменений: `include/mt_api/`, ADR, пресеты, `research/`, `docs/STATUS.md`,
  `docs/ORCHESTRATOR_LOG.md`, `docs/acceptance/T-196-flight-acceptance.md`,
  `docs/acceptance/T-211-parity-new-logs.md`, пользовательские `input_profile_custom.json`,
  `settings_calibration.json`, `settings_ui.json`.

**Ограничения / следующий шаг:** проверка на новых ручных BF-логах после сборки этой ветки ещё не
выполнялась — нужны свежие Windows-логи PO на 3"/5"/7" (включая 5F/5R/7R) и повторный read-only
разбор release/overshoot/насыщения, а также парный CR replay для оценки паритета на новых логах.
При сохранении остаточной «пружины» на конкретном классе допустима следующая итерация с
per-preset override (отдельной задачей, без изменения ABI). Golden обновлены локально (Windows
clang-cl 23.1.3, платформа `windows-gcc-local`); окончательная сверка на CI Linux/MSVC — после
слияния и прогона CI.
