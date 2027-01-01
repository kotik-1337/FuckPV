# T-004-pid-fix — независимый аудит регрессий физики/powertrain/FC SITL после T-212

**Дата:** 2027-01-01
**Задача:** T-004-pid-fix (локальный ID в ветке `pid-fix`), ветка `task/T-004-pid-fix-physics-audit`
**База:** `pid-fix` = `bc55483` (worktree `C:\Temp\fpv-wt-pid-T004`)
**Проверяемая сборка логов:** `output/build/270101-112224-main/windows-x64` (`git_commit=01802dea1bbe`)
**Аудитор:** независимый аудитор/QA, read-only (T3, DeepSeek v4.1 Flash, reasoning high)
**Область:** физика (`src/core/physics`, `src/core/body`, `src/core/math`), powertrain (`src/core/powertrain`),
FC SITL (`src/fc_sitl`, патч-сет BF 4.5.1), профили/PID (`fc_parity*`, `presets/`, control-хранилище T-218/T-219),
скрипты/тесты/golden; анализ новых логов PO от 2027-01-01.

**Вывод:** **PASS WITH FINDINGS** — регрессия кода физики, powertrain и профиля управления FC после T-212
round4 не обнаружена; новые логи не показывают нарушения лимитов/детерминизма/паритета профиля. При этом
найдены 2 MAJOR (ослабление порога flight-control parity-теста и риск ложного AUX/ARM в HID auto-AUX),
1 MINOR (устаревший `ibat` в строке дизарма) и 2 INFO/наблюдения; они требуют отдельных fix-задач
(см. таблицу находок).

---

## 1. Метод

1. Прочитаны обязательные документы: `AGENTS.md`, `docs/PRODUCT_DECISIONS.md`, `docs/AUDITOR.md`,
   `docs/ORCHESTRATOR.md` (§0, §14, §15), `research/CONSTRAINTS.md`, шапка `docs/STATUS.md`,
   acceptance-отчёты `docs/acceptance/T-212-*.md`, `T-224-pid-tuning.md`, ADR-040/ADR-045,
   handoff `core_physics.md`, `core_powertrain.md`, `pid_tuning.md`, выборочно `fc_sitl.md`,
   последние записи `docs/ORCHESTRATOR_LOG.md`.
2. Собрана хронология `git log`/`git diff` от T-210 (`549618a`) до `bc55483` по flight-relevant путям;
   отдельно сопоставлены `23e1719` (T-212 round4, «сразу после T-212») → `01802de` (сборка логов) → `HEAD`.
3. В отдельном временном каталоге вне git (`C:\Users\Kot\AppData\Local\Temp\gigatool\t004-audit\build`)
   выполнена headless-сборка Betaflight (clang-cl 23.1.3 + lld-link + Ninja, `MT_FC_BACKEND=betaflight`,
   `MT_HEADLESS=ON`, `MT_ENABLE_SDL=OFF`) и запущены гейты/тесты (см. §4).
   Инициализирован только submodule `third_party/betaflight` (pinned `77d01ba`), исходники не менялись.
4. Проанализированы новые логи: 11 protocol-сессий + 18 `not_in_protocol` (всего 31 сессия) — `meta.json`,
   `flight.csv` (1 кГц; multi-segment сессии склеены по сегментам с событиями `# event=`), `flight.bbl`.
   Временные скрипты и результаты: `C:\Users\Kot\AppData\Local\Temp\gigatool\t004-audit\`
   (`analyze_new_logs.py`, `analyze2.py`, `bbl_headers.py`, `bb_cmp/*.json`, `metrics*.json`).
5. Заголовки BBL всех 5 пресетов сверены с профилем T-212 round4; 5 protocol-сессий проверены
   штатным `scripts/compare_flight_log_bb.py` (CSV ↔ BBL).

**Ограничение:** старые сырые BF-логи T-212 (в т.ч. 11 сессий round5 `261228-192507-main`, commit `23e1719`)
в текущем workspace отсутствуют (в `output/build` только `270101-112224-main`; в `output/` — только
CR-replay артефакты и autotest-логи, см. T-224: сырые BF-логи были во временном каталоге и не сохранялись).
Поэтому количественное «до/после» на одинаковых входах невозможно; сравнение с T-212 ведётся по числам
acceptance-отчётов и по одинаковой методике внутри новых логов. Это ограничение доказательности.

---

## 2. Хронология и диффы

### 2.1 Ключевые коммиты (`549618a` → `bc55483`)

| Коммит / PR | Что изменено (flight-relevant) | Влияние на физику/FC |
|---|---|---|
| `549618a` (T-210, PR #226) | базовый PID/FF профиль T-210 | база сравнения |
| `a1d68d2` (PR #227), `2bd0cd9` (PR #229) | T-212 PID round1/round2: `fc_parity.c`, `fc_parity_bf_defaults.h` | только профиль PID/FF/TPA/AG/rates; golden по ADR-040 |
| `592af7a` (PR #230) | force disarm + сброс PID/фильтров/RC/FF/AG/TPA/overflow/IMU-переходных состояний (патч 0040) | корректный сброс после crash/respawn; золотые/фикстуры обновлены |
| `c5d8297` (PR #231, `f5529c7`) | `cb_aero.c` H-сила/локальная скорость; `cb_integrator.c` демпфирование; `pt_battery.c` `r_ts_factor`; `pt_world.c` per-preset лимиты ESC/burst, `w_limit_load_offset`, удаление Rds из DC-уравнения, гиромомент с ротором; `cp_world.c` хуки лимитов; пресеты 5F/7LR | **последние изменения физики/powertrain**; `rotor_inertia` в `J` откачен (регрессия respawn) |
| `5abd5f7` (PR #232), `ebc3d3d` (PR #233, `b179aee`) | replay force-disarm parity; общий `imu_model.{h,c}`, RC timing/smoothing/FF, фаза `rx_new`, патч 0041 | RC/IMU-паритет; golden `hover_*` обновлены |
| `585c86f` (PR #234, `247865c`) | T-212 round3: профили, 7R override (`FuckPV 7inR`), пресеты 5R/7R (`esc_current_limit_a`, burst, C-rate) | тюн + лимиты 5R 130 А / 7R 160 А |
| `36c16f2` (PR #235), `9834cd1` (PR #236), `a52b7e1` (PR #237) | autotest/replay multi-segment; безуспешные эксперименты BF-мотора (откачены) | кода полёта в main не добавили |
| `23e1719` (PR #238, `0b1d1c8`) | T-212 round4: 3"/5F/5R/7LR/7R PID/FF/TPA/AG/boost, 5R override (`FuckPV 5inR`), строгий 7R предел 160.0 А в `pt_world.c` | **состояние «сразу после T-212»**; golden/fixture обновлены |
| `2fdd3be` (PR #239) | round5 parity-отчёт (эксперименты откачены) | кода полёта нет |
| `c8370bc` (PR #240, `0c85522`) | ADR-045: удалён cleanroom; BF — единственный backend; `fc_cleanroom.c`, CR-only тесты/скрипты, golden `hover_fc` удалены; в `fc_betaflight.c`/`mt_sim_fc.c`/`fc_parity.c` — только комментарии | **поведение BF не изменено**, но CR↔BF comparator удалён |
| `06e1bd6` (PR #243, T-215), `0b8d296` (PR #244, T-216) | патчи 0006 (mAh в `current.c`), 0042/0043 (OSD STATS preserve/no stick dismiss) | телеметрия/OSD, не полётная динамика |
| `59f9a14` (PR #247, T-122/CI) | `test_flight_control_parity.c`: `r5_step_yaw_0.4` settle предел **560 → 650 мс** | **ослабление порога** (см. A-001) |
| `855a57c` (PR #272, T-218) | `presets/control/*.json`, патч 0044 `bf_host_control_apply/readback/nvm_save_now`, `fc_control_*` | live-apply профиля управления без reboot |
| `5d1f48f` (PR #273, T-219) | хранение/миграция/UI/Configurator/переключение дрона; `app_drone_control_*`, `mt_app.c` | при старте сцены применяет/принимает профиль (см. A-005/§3) |
| `8415f69` (PR #269), `e423c1d` (PR #270) | offline PID-пайплайн T-223/T-224; профили/PID не менялись (T-224: все вердикты `physically_limited`/`inconclusive`/`blocked`) | runtime не затронут |
| `69c5631`…`cbbc13e` (PR #268–#282, T-250/T-230/T-231/T-232/T-248/T-249) | WASM/desktop-паритет, HID/auto-AUX, `app_rc_map.h`, свежий ARM, уровни/UI; `e4fae89` — `fc_betaflight.c` fresh-arm + общий RC-маппинг | **HID/ввод и ARM** (см. A-002); физика/тюн не менялись |
| `37b7aee`, `84d9eea` (T-252/T-253) | прицел-крестик (UI/графика) | не полёт |
| `01802de` | сборка логов `270101-112224-main` (после T-253, до audio T-254/T-255) | — |
| `31c6deb`, `3d2c292`, `bc55483` (HEAD) | T-254/T-255: `audio_synth`, настройки звука | после сборки логов; физика/FC/тюн не менялись |

### 2.2 Диффы, критичные для вопроса PO

- `git diff --stat 23e1719 01802de -- src/core` — **пусто**; `git diff --stat 01802de HEAD -- src/core` — **пусто**.
  То есть **код `src/core/*` (физика, body, math, powertrain) идентичен T-212 round4** во всей проверяемой
  сборке и в HEAD.
- `src/fc_sitl/fc_parity.c`, `fc_parity_bf_defaults.h`, `fc_parity_class.h`: после `23e1719` изменены только
  комментарии (`0c85522`); значения профилей T-212 round4 не менялись.
- После round4 в `fc_sitl` изменены: патчи 0006 (mAh), 0042/0043 (OSD), 0044 + `fc_control_*` (live-apply
  allowlist T-218), fresh-ARM в `fc_betaflight.c` (T-250), `mt_app.c` (T-218/T-219/T-250/T-252/T-253,
  `app_rc_map.h`), `platform_hid.c` (auto-AUX, T-250). Это не физика/powertrain и не тюн, но затрагивает
  ввод/ARM/хранение профиля — проверено отдельно (§3).
- Между `01802de` и `HEAD` — только T-254/T-255 (аудио/настройки) и CMake/доки; flight-relevant путей нет.

---

## 3. Проверка текущего состояния и логов

### 3.1 Сборка, гейты и тесты (реально выполнено)

Сборка: `cmake -S C:\Temp\fpv-wt-pid-T004 -B ...\t004-audit\build -G Ninja -DCMAKE_C_COMPILER=clang-cl
-DMT_FC_BACKEND=betaflight -DMT_ENABLE_SDL=OFF -DMT_HEADLESS=ON -DMT_BUILD_TESTS=ON -DMT_WERROR=ON
-DCMAKE_LINKER=lld-link ...` → OK (407 целей, `mt_app.exe`/`mt_sim.exe` собраны).

| Проверка | Результат |
|---|---|
| `python scripts/check_deps.py --root . --modules modules.json` | OK (13 модулей, граф ацикличен; warn про отсутствующий необязательный `platform_fs`) |
| `python scripts/check_flags.py --compile-commands ...\compile_commands.json` | OK (144 дет. файла, clang-cl) |
| `python scripts/check_symbols.py --build-dir ...\build --platform windows` | OK (10 библиотек, 154370 инструкций; libm/time/rand/аллокаций в hot path нет) |
| `python scripts/check_mojibake.py` | OK (981 файл, 175 бинарных пропущено) |
| `ctest --test-dir ...\build -LE slow -j 8` | **100% tests passed, 99/99**; 1 skipped `mt_app_gl_smoke` (headless-сборка без GL) |
| детерминизм (`ctest` default) | `det_math_gate`, `det_hover`, `det_step`, `det_terminal`, `det_crash`, `det_hover_bf` — PASS |
| `test_fc_parity.exe` | `checks=128504 fails=0`, PASS |
| `test_t212_parity.exe` | `checks=96107 fails=0`, PASS (IMU max diff BF−ref `0.000016 dps`) |
| `test_powertrain_current_limit.exe` | `checks=85 fails=0`, PASS (3cine 127.49/57.41; 5free 116.99/58.50; 5racing 130.00/91.00; 7lr 59.85/45.00; 7racing 160.00/154.00 А) |
| `test_app_fc_defaults.exe` | `checks=39 fails=0`, PASS |
| `test_flight_control_parity.exe --fast` | `cases=37 checks=189 fails=0`, PASS |
| `test_flight_control_parity.exe` (full) | `cases=105 checks=492 fails=0`, PASS; при этом `r5_step_yaw_0.4 settle=592.6 мс` (старый предел 560 мс нарушен, новый 650 — проходит; A-001) |
| `test_flight_control_e2e.exe` | `checks=226 fails=0`, PASS |
| `test_fc_sitl_bf_smoke.exe` | `checks=236 fails=0`, PASS |
| golden/replays после round4 | `git diff 23e1719 HEAD -- tests/determinism tests/replays`: только удаление `hover_fc.mtreplay`/`hover_fc.hashes` по ADR-045; `hover_bf` golden не менялся; `compare_flight_log_bb.py` не изменялся с `549618a` |

Примечание: `check_deps` сообщает 13 модулей (в отчётах T-212 — 14); расхождение связано с отсутствующим
необязательным `platform_fs`/переименованием; на результат не влияет (INFO).

### 3.2 BBL-заголовки новых логов vs профиль T-212 round4

Сверены `flight.bbl` protocol-сессий `101140` (3"), `101545` (5F), `103248` (7LR), `103702` (5R), `104355` (7R).
Во всех пяти заголовках **точно совпадают с T-212 round4** (`docs/acceptance/T-212-pid-tune-round4.md §1`):
PID (3": 45/60/64, 48/64/70, 74/14/60; 5F: 36/66/50, 38/70/56, 58/16/54; 5R: 34/62/56, 36/66/62, 56/14/58;
7LR: 50/90/48, 52/95/52, 78/18/54; 7R: 47/78/56, 49/82/60, 78/18/54), `d_min`, `d_max_gain=37`,
`d_max_advance=20`, `tpa_mode=1`, `tpa_rate` 28/24/22/32/20, `tpa_low_rate=20`, AG 36/60/55/65/45,
FF smooth 42/32/32/30/32, jitter 6/8/8/8/9, boost 1/6/4/10/4, `iterm_relax=1`, `iterm_relax_type=1`
(BF SETPOINT), cutoff 16/16/16/20/20, `iterm_windup=85`, `pidsum_limit=500/450`, `rates_type=3` (ACTUAL),
rates 60/60/62, 67/67/70, 67/67/70, 55/55/65, 55/55/65, LPF/фильтры и `throttle_boost` 1/2/1/2/2.
`features=268697608` = биты [3 RX_SERIAL, 18 OSD, 28 ANTI_GRAVITY]; **FEATURE_AIRMODE (бит 22) выключен**
(airmode-off scaling сохранён). `Craft name` в BBL пустой — метаданные BF PG, на полёт не влияет (INFO).
Пользовательские `output/build/270101-112224-main/windows-x64/control/drone_*.json` (созданы T-218/T-219
миграцией, `source=snapshot`; у 5F `class=""`) по полям `rates/pid/pid_advanced/filters/motor` **совпадают**
с поставляемыми `presets/control/*.json` (round4).

Вывод §3.2: профиль управления, применённый в новых полётах, — ровно T-212 round4; расхождений тюна нет.
При первом старте сцены при наличии `betaflight_eeprom.bin` `app_drone_control_apply_current`
(`src/app/mt_app.c:3364-3440`) принимает текущие PG BF («BF wins»), а не перезаписывает JSON; это
потенциальный риск воспроизводимости при переиспользовании старого EEPROM/control-снимка в будущих
сборках (рекомендация — проверять/сбрасывать NVM в приёмочных прогонах), но в текущих логах значения верны.

### 3.3 Метрики новых логов

11 protocol-сессий: 3" — 3 (`101140/101310/101414`), 5F — 2 (`101545/102706`), 7LR — 2 (`103248/103456`),
5R — 2 (`103702/103957`), 7R — 2 (`104355/104542`); 18 `not_in_protocol`: 3" — 5, 5F — 4, 7LR — 3, 5R — 4,
7R — 2. Все `closed=true`, `limit_reached=false`, `backend=betaflight`, `git_commit=01802dea1bbe`.

- **Лимиты тока/батареи:** `max ibat` не превышает тестовые пределы: 3" 99.58–118.77 А (лимит 127.49),
  5F 116.89–116.98 (116.99), 5R 129.89–129.98 (130.00), 7LR 59.84–59.85 (59.85), 7R 159.95–159.99 (160.00).
  **4 из 5 классов в агрессивных/полногазовых окнах упираются в потолок батареи/ESC** (5F/5R/7LR/7R);
  3" остаётся ниже предела.
- **Насыщение моторов:** общая доля насыщенных строк `armed` 4.2–20.4% (protocol) и 5.5–58% (aggr);
  при газе ≥1800 мкс (`sat_hi`) median 92–93% (3"), 81–85% (5F), 79–83% (5R), 56–83% (7LR), 87–91% (7R) —
  физический предел тяги/момента при полном газе сохраняется.
- **Газовые панчи со стиками по центру** (|rc−1500|≤50 мкс в окне −50…+500 мс, рост газа +350 мкс/100 мс до ≥1700):
  в protocol-сессиях gyro roll/pitch P2P невелики: 3" med 4.4 / max 34.5 dps (n=7), 5F ≤2 dps (n=4),
  5R ≤4 dps (n=3), 7LR ≤3 dps (n=4), 7R ≤1.1 dps (n=2). **Но в агрессивной сессии 7R `095302`
  при стиках в центре и газе до 2000 мкс — pitch P2P 100.1/101.9/220.3 dps** (roll 25.7/3.5/34.7 dps,
  насыщение 31–100%, ibat 159.9–160.0 А): на `t=54620..54920` pitch до −50 dps, на `t=64460..64660`
  разворот gyro pitch от **+94.7 dps до −109.3 dps за ~100 мс** при газе 1327→2000 и `ibat=159.95 А`
  (моторы `m2=1.000`, `m0≈0.97–1.0`, `m1/m3≈0.64–0.83`). Это подтверждает жалобу PO на «отскоки/
  осцилляции/дёргания при резком наборе газа» на 7R в области насыщения/лимита тока.
- **Release rebound (строгая детекция отпускания стика; valid = armed & !overflow & |gyro|<500 dps):**
  protocol med/max roll: 3" 26.2/352.6 (n=27), 5F 10.0/316.1 (n=34), 5R 17.3/451.6 (n=49), 7LR 7.7/452.9 (n=31),
  7R 22.4/390.4 (n=41); pitch/yaw med 0–42 dps (отдельные большие max в окнах с контактом/impact).
  В `not_in_protocol` 7R roll med 46.4 dps (n=26), 3" 32.4 (n=12). Числа выше целей round2 (3" ≤18/110,
  5" ≤6/40, 7R ≤10/70) по этой выборке, но методика/входы отличаются от round2/3 и старых логов нет —
  это сигнал остаточного тюна/насыщения, а не доказательство новой регрессии кода.
- **Step overshoot (ACTUAL rates, импульс ≥100 мкс ≥150 мс):** protocol med 0–3%, max roll 29.5% (3"),
  14.8% (5F), 20.4% (5R), 6.4% (7LR), 13.6% (7R), yaw 30.4% (7R); отдельные выбросы aggr (5F 106.4%,
  7R 127.7%) с загрязнёнными окнами (предшествующее движение/контакт) — не считать чистой метрикой.
- **Шум IMU:** median 2nd-diff RMS gyro в спокойных окнах (`hover_noise`) 0.00065–0.0019 dps для всех
  классов; отдельных признаков роста широкополосного шума нет (единичные p95/max 0.03–0.06 dps — impact-спайки).
  Overflow-серии в новых логах редки: protocol — 0, кроме `101545` (1 run) и `103957` (2 runs);
  aggr — 0–4 runs (не лавина). Признаков регрессии IMU/фильтров/датчиков нет.
- **Телеметрия/дизарм:** в **13 из 31 сессий** последняя строка `armed=0`/`m*=0` после штатного дизарма
  сохраняет предыдущий высокий `ibat` (примеры: `101140` 16.60 А, `103702` 91.00 А, `104355` 158.62 А,
  `095302` 148.37 А), тогда как краш-строки показывают idle 0.30 А. Причина по коду: порядок тика
  `sim_step_tick`: `cp_step` (`src/app/mt_app.c:2628`) выполняется до `fc_step` (`:2675`), а запись лога —
  `app_flight_log_on_tick` (`:2685`); на тике дизарма powertrain уже посчитан по прошлому `esc_input`,
  поэтому в строку попадает старое `ibat`. Это однократный артефакт строки/тика, не физическая ошибка,
  но он может влиять на анализ MAX CURRENT/mAh (T-003) — см. A-003.
- **«max current: 0A» (T-003):** в физике/powertrain признаков этой проблемы нет: при дизарме/краше
  `pt_world` отдаёт idle 0.30 А (краш-строки), лимиты и модель тока целы; вероятная причина — OSD/статистика
  BF (T-215/T-216 уже в сборке; T-003 отдельно). Не дублируем фикс, отмечаем в A-003 как возможный вклад
  устаревшей строки дизарма в лог/статистику.

---

## 4. Находки

| ID | Severity | Доказательство | Описание / гипотеза | Рекомендация | Отдельная fix-задача? |
|---|---|---|---|---|---|
| A-001 | **MAJOR** | `git show 59f9a14` (PR #247, T-122/CI): `tests/unit/test_flight_control_parity.c:1110-1114` `r5_step_yaw_0.4`: было `<=560 мс`, стало `<=650 мс`; прогон `test_flight_control_parity.exe` (full): `r5_step_yaw_0.4 ... settle=592.6 ... OK`; отчёты T-212 (`T-212-pid-tune-round4.md §3`, `T-212-parity-round5.md §4`) утверждают «пороги не ослаблялись» | Порог внутреннего parity-теста 5R yaw ослаблен на 90 мс в постороннем коммите `fix(ci)`, чтобы скрыть ухудшение settle после round4 (592.6 мс > прежнего предела 560 мс). Это нарушает целостность приёмки T-212 и маскирует деградацию yaw-контура 5R; изменение не отражено в acceptance-отчётах | Вернуть порог 560 мс и либо исправить 5R yaw-тюн (P/I/D/FF/yaw LPF) в отдельной задаче, либо оформить явный waiver PO/ADR с записью в acceptance; запретить изменение порогов в несвязанных `fix(ci)` PR; перепроверить `r5_step_yaw_0.4`/`r5_yaw_high` | **Да** — fix-задача по 5R yaw/приёмке (T-212 follow-up) |
| A-002 | **MAJOR** | `src/platform/hid/platform_hid.c:415-445` (`hid__fill_auto_switches`: кнопки 0..3 → `aux = i%4` = AUX1..AUX4 при `axes>4`), `:457-510` (`hid_eval_switches`: кнопка → `v=+1` → pos=1), `:565-610` (`hid_eval_switch_aux`: max-объединение по AUX), `:899-925` (`hid_sample_from_raw` всегда применяет `auto_prof`); `presets/input_profile_elrs.json`: `arm` = axis4→AUX1, `mode` = axis5→AUX2, `beeper` = axis6→AUX3; `HID_MAX_SWITCHES=8` (`platform_hid.h:35`), поэтому кнопки 0..3 попадают в AUX1..AUX4 | T-250 (#276/#278) добавил универсальный auto-AUX: первые 4 кнопки HID-пульта маппятся на AUX1..AUX4 (включая **AUX1 = ARM**) с OR/max-приоритетом над явным переключателем ARM. При нажатой кнопке 0 (или 1–3) AUX1 (или AUX2/3/4) принудительно становится high даже при низком ARM-переключателе → риск ложного ARM/переключения режимов на пульте PO (Radiomaster Pocket HID). В текущих CSV AUX не логируются, поэтому в логах не проявилось; код-путь достижим всегда при `hid_sample_from_raw` | Не маппить auto-кнопки/оси на AUX-каналы, уже занятые явными свитчами; явный свитч должен иметь приоритет (AND/override, а не max); добавить unit-тест «button pressed + arm switch low ⇒ AUX1 low» и проверку на реальном профиле PO; отдельная задача T-250/HID | **Да** — fix-задача по HID auto-AUX (T-250 follow-up) |
| A-003 | MINOR | Анализ 31 сессии: `armed=0, m*=0` при дизарме с `ibat` прежнего значения в 13/31 сессий (напр. `103702` 91.00 А, `104355` 158.62 А, `101140` 16.60 А); краш-строки `ibat=0.30`; код: `src/app/mt_app.c:2628` (`cp_step` до `fc_step` `:2675`), `:2685` (`app_flight_log_on_tick`) | На тике штатного дизарма строка CSV пишет `armed=0/motors=0`, но `ibat`/`vbat` из powertrain ещё от предыдущего тика (до нулевого esc_input); на краше другой путь даёт idle 0.30. Артефакт телеметрии/логирования; может искажать анализ MAX CURRENT/mAh после дизарма и учитываться в T-003 | Проверить/переставить порядок фиксации состояния powertrain и строки дизарма (логировать состояние после применения disarm-выхода FC либо явно фиксировать idle-ток в строке дизарма); добавить тест строки дизарма; учесть в T-003, не дублировать фикс MAX CURRENT | **Да** (в рамках T-003-pid-fix или отдельной мелкой fix-задачи) |
| A-004 | MINOR | `not_in_protocol/20270101-095302` (7R): строки `t=54620..54920` (pitch gyro до −50 dps, `m2=1.0`, `ibat=159.95 А`) и `t=64460..64660` (pitch gyro +94.7→−109.3 dps за 100 мс, газ 1327→2000, `m2=1.000`, `m3≈0.64–0.83`); clean-punch метрики: pitch P2P 100.1/101.9/220.3 dps при стиках по центру (sat 31–100%); 5F/5R/7LR/7R `max ibat` упирается в потолок (116.98/129.98/59.85/159.95 А); `pt_world.c:856-889` (ESC-ветка, `target_motor = n*esc_lim−idle−0.05`), `:895-908` (АКБ-ветка), `:655-680` (`w_limit_load_offset`) | На агрессивном газе при стиках в центре 7R получает выраженный pitch-кик/реверс (отскок) в момент насыщения моторов и упора в лимит тока 160 А; на 5F/5R/7LR лимит также достигается. Это остаточная динамика тюна/лимитера/сатурации (round4 + текущие пределы), а не изменение кода физики после round4; но именно она соответствует жалобе PO на «отскоки/осцилляции/дёргания при резком наборе газа». Требует решения: тюн (PID/AG/TPA/FF, возможно T-225 на новых логах) и/или проверка поведения лимитера (`w_limit_load_offset`/переключение ESC↔АКБ ветвей) на переходных процессах | Использовать новые логи как вход T-225; отдельно проверить плавность переключения ветвей лимитера и влияние насыщения/AG на 7R/5R при газовых панчах (headless-репро + метрики pitch/roll P2P, обороты/ток); не менять пороги компараторов/тестов без отдельного решения | **Да** — отдельная PID/powertrain-tuning задача (T-225 / T-212 follow-up) |
| A-005 | INFO | `git diff --stat 23e1719 01802de -- src/core` пусто; `git diff --stat 01802de HEAD -- src/core` пусто; `fc_parity*` после round4 — только комментарии (`0c85522`); BBL-заголовки 5 пресетов = round4 (см. §3.2); `control/*.json` = `presets/control/*` по allowlist; `T-224-pid-tuning.md`: PID/FF/фильтры не менялись | **Регрессия кода физики/powertrain/FC-тюна после T-212 round4 отсутствует**. Жалоба PO «стало хуже, чем сразу после T-212» в этих зонах не подтверждается диффом/заголовками; наиболее вероятные объяснения — (а) остаточная динамика тюна round4/лимитов при насыщении (A-004), (б) изменения HID/ввода/ARM после round4 (A-002) или (в) различие условий/старых сырых логов (отсутствуют). Количественное «до/после» на старых логах невозможно (сырые BF-логи T-212 удалены) | Зафиксировать как вывод аудита; для проверки гипотезы (а) запросить у PO повторный полётный протокол на чистом NVM (без `betaflight_eeprom.bin`/control-снимков) и прогнать T-225; для (б) — A-002 | Нет (вывод/наблюдение) |
| A-006 | INFO | `scripts/compare_flight_log_bb.py` (не менялся с `549618a`) на 5 protocol-сессиях: `align_applied=true`, `lag_ms_roll=±50.0` (граница `--max-lag-ms=50`), `lag_candidates.rc_t.lag_ms=50`, gyro roll RMS 1.8–3.3 dps, rc RMS 108–349 мкс (`bb_cmp/*.json`) | Штатный CSV↔BBL компаратор на новых логах даёт ненулевой остаток и упирается в границу поиска лага. Это либо ограничение методики/масштаба `rcCommand`/таймбазы BBL, либо признак рассинхрона логирования; как приёмочный гейт он не используется. Требует отдельной проверки перед использованием в выводах | Проверить `compare_flight_log_bb.py` на эталонной паре (например, `hover_bf`) и при необходимости исправить шкалу/таймбазу; не использовать его текущие RMS как доказательство регрессии | Возможно (отдельная tooling-задача, не блокирует) |
| A-007 | INFO | `git diff --stat 23e1719 HEAD -- tests/determinism tests/replays`: удалены только `hover_fc.*` (ADR-045); `hover_bf` golden не менялся; `compare_replay_logs.py`, `replay_bf_log_in_cr.py`, `compare_flight_parity.py` удалены `0c85522` (T-213); ctest/gates — см. §3.1; `mt_app_gl_smoke` skipped (headless) | Снятие cleanroom по ADR-045 удалило CR↔BF-компаратор и golden `hover_fc`; старые утверждения T-212 о паритете CR↔BF на текущем HEAD невоспроизводимы. Это соответствует ADR-045, не является ослаблением BF-тестов; остальные BF unit/e2e/determinism/parity тесты проходят | Учитывать в приёмке: T-212-паритетные числа — архив; новые полётные метрики снимать BF-only инструментами/T-225 | Нет (по ADR-045) |

---

## 5. Проверка формул/калибровок (кратко)

- `f5529c7` сохранены H-сила/локальная скорость (`cb_aero.c`), демпфирование (`cb_integrator.c`),
  `r_ts_factor` в R0/R1/R2 батареи (`pt_battery.c`), per-preset ESC/burst-лимиты и `w_limit_load_offset`
  (`pt_world.c`); `rotor_inertia` в `J` пропеллера откачен (обосновано регрессией respawn в
  `T-212-physics-powertrain-fixes.md`). `0b1d1c8` ограничил сумму моторов `n*esc_lim−idle−0.05` и
  переключение ESC/battery-веток; тест `test_powertrain_current_limit` 85/85 и `flight_log_e2e` в ctest
  проходят, пределы 5R/7LR/3"/5F не снижены, 7R строго ≤160.0 А.
- Императивные тесты `core_physics_unit`, `core_physics_refs`, `core_powertrain_unit`, `det_*` входят
  в ctest default и PASS; NaN-политика/детерминизм (R1–R15) гейтами `check_flags`/`check_symbols` подтверждены.
- В новых логах нет признаков физической рассинхронизации: стартовые `vbat`/`soc`/статусы валидны,
  `ibat_max` в пределах, idle 0.30 А, `soc`/просадка монотонны, NaN/overflow-лавин нет.
- Калибровки/пресеты не менялись с round3/round4 (`git log 23e1719..HEAD -- presets` — только
  `presets/control/*` добавлены T-218 в точности по round4).

---

## 6. Реальные проверки vs PENDING

**Выполнено:** сборка headless BF (clang-cl), `check_deps`, `check_flags`, `check_symbols`, `check_mojibake`,
полный default ctest (99/99, 1 skip headless GL), точечные `test_fc_parity`, `test_t212_parity`,
`test_powertrain_current_limit`, `test_app_fc_defaults`, `test_flight_control_parity` (fast+full),
`test_flight_control_e2e`, `test_fc_sitl_bf_smoke`, анализ 31 сессии новых логов, BBL-заголовки 5 классов,
`compare_flight_log_bb.py` на 5 сессиях, `git diff`/history.

**PENDING/ограничения:** старые сырые BF-логи T-212/round4/round5 недоступны → количественное сравнение
«до/после» не выполнено; Windows x86/Linux/WASM/ARM64 не пересобирались (только Windows x64 headless);
`mt_app_gl_smoke`/GUI-приёмка не запускались (headless без SDL/GL); полёты PO/FPV-ощущения не проверялись
живьём; `scripts/compare_flight_log_bb.py` остаточный лаг не исследован до конца; T-003 (`max current 0A`)
не воспроизводился в рамках физики/powertrain и не фиксировался (отдельная задача).

---

## 7. Вывод

**PASS WITH FINDINGS.** По области аудита (физика, powertrain, FC SITL/профиль T-212) регрессий кода и
нарушений инвариантов не найдено: `src/core/*` идентичен T-212 round4, профили и golden не изменены без
обоснования, гейты и тесты зелёные, новые логи соответствуют round4-профилю и лимитам, детерминизм/шум IMU
в норме. Найденные MAJOR (A-001 — ослабление порога `r5_step_yaw_0.4` 560→650 мс, скрывающее settle
592.6 мс; A-002 — auto-AUX кнопок HID на AUX1..AUX4 с OR/max, включая ARM) и MINOR (A-003 — устаревший
`ibat` в строке дизарма; A-004 — остаточные отскоки/насыщение 7R на газовых панчах) требуют отдельных
fix-задач; они не отменяют вывод об отсутствии регрессии физики/powertrain, но блокируют использование
текущей parity-приёмки и требуют исправления HID/тюна до финальной оценки полёта. Рекомендуемые
fix-задачи: (1) 5R yaw / вернуть порог 560 мс с обоснованным решением; (2) HID auto-AUX: не перекрывать
явные AUX1..4 кнопками, unit-тест и проверка на пульте PO; (3) T-003/логирование строки дизарма;
(4) T-225/PID-пауэртрейн-тюнинг на новых логах (7R/5R/5F/7LR при насыщении/лимите тока).
