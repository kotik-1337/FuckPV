# T-204 (F-4): ложный `low_peak` GYRO_OVERFLOW на границах крэша/респавна у CR

Дата: 2026-12-27. Ветка: `fix/T-204-overflow-lowpeak` (от `main` 113f294, включает T-200…T-203).
Область: `src/fc_sitl/` (CR и host-модель IMU BF), parity/overflow-тесты и компаратор; `include/mt_api/*`,
golden и `research/` не менялись.

## 1. Диагноз

### 1.1. Воспроизведение на текущем HEAD и исходные логи T-194

Исходные примеры T-194 (`output/build/261227-090551-main/windows-x64/autotest_logs_long/` и
`.../cleanroom/output/logs/20261227-021538`):

| Сегмент | Строка T-194 | Факт в логе 1 кГц | Сырой 8-кГц вход CR (воспроизведение) |
|---|---|---|---|
| `acro_7racing_bando` CR | t≈2663 мс, low_peak 338 dps | скачок 205.6/338.4 dps на тике крэша, latch 50 мс | 40 рад/с = **2291.83 dps** на **1 тик (125 мкс)** |
| `axes_7racing_bando` CR | t≈6138 мс, low_peak 287 dps | скачок −119.1/287.0 dps после события `crash count=1` | 40 рад/с на **2 тика (250 мкс)** (+ короткий 7-тиковый пик 0.875 мс) |
| 5 freestyle `20261227-021538` clean | t≈54945 мс, low_peak 1788.8 dps | реальный `crash` в 54595, `respawn` в 54946; latch 54596…54977 (382 мс) | latch начат реальным пиком 2185 dps (yaw) / −2292 dps (pitch) и удерживался 350 мс |

На текущем HEAD (T-201/T-202 применены) временная диагностика `fc_update_gyro_overflow` дала:

- `acro_7racing_bando` CR: `DBG_OVF t_ms=3312.375 g=2291.83/2291.83/-0.30 dps`, серия выше порога —
  **len=1** (125 мкс), сразу после `CRASH count=1`; настоящие переполнения — серии 121–2801 тик
  (15–350 мс) на 2292 dps.
- `axes_7racing_bando` CR: `DBG_OVF t_ms=6787.625 g=8.02/2291.83/337.76 dps`, серия **len=2**
  (250 мкс), и короткий 7-тиковый пик (875 мкс) во время крэша; остальные серии — 46–177 тиков.
- BF на том же `acro_7racing_bando`: на первом крэше overflow отсутствует; все BF-прогоны
  overflow начинаются на устойчивом насыщении 2292 dps и длятся 61–234 мс.

### 1.2. Причины

1. **Контактный импульс крэша + разный путь проверки FSR у CR и BF.** На тике крэша
   `cb_solve_contacts` разгоняет тело до клампа `max_rate_rad_s=40 рад/с` (2291.83 dps >
   0.98·FSR=1960 dps) на 1–9 отсчётов 8 кГц, после чего тело переходит в состояние крэша.
   CR (`fc_update_gyro_overflow`) проверял сырой `s->gyro_rad_s` каждый 8-кГц тик и мгновенно
   ставил latch. Лог пишется на 1 кГц (раз в 8 тиков), поэтому одиночный пик обычно не попадает
   в CSV — в строках виден уже спад 287–338 dps (`low_peak`). BF SITL IMU-модель
   (`bf_imu_model.c`) в режиме `FC_IMU_INTERNAL + ICM42688P` считала статус FSR после AAF
   258 Гц (Butterworth 2-го порядка): пик импульсной характеристики 0.0919 × 40 рад/с ≈ 210 dps,
   поэтому BF такой однократный пик не ловил. Это и есть расхождение CR↔BF.
2. **5 freestyle `021538` — артефакт clean-окна анализа, не ложный триггер FC.** Реальный крэш в
   54595 мс: t=54596…54599 yaw +2185 dps / roll −1660 dps, затем pitch −2292 dps устойчиво
   идёт до respawn (54946), latch снимается через 50 мс после нулевого гироскопа (≈54996).
   Clean-окно T-194 исключает интервал crash→respawn и обрезает активный прогон до
   54945…54977 (33 мс) с пиком 1788.8 dps; полный прогон 54596…54977 (382 мс) имеет реальный пик
   выше 0.98·FSR. Это не ошибка production-кода.
3. **Порядок обновления/сброса при respawn корректен.** `cp_respawn` обнуляет `omega` до
   формирования `cp_state`; `fc_on_respawn` вызывается до `mt_sim_fc_fill_sensors`/`fc_step`, а
   `fc_update_gyro_overflow` в тике respawn получает уже нулевой гироскоп. T-201/T-202 меняли
   семантику сброса PID/фильтров и powertrain, но не причину пика на тике крэша.

## 2. Исправление

Пороги не менялись: триггер `0.98·FSR`, сброс `0.925·FSR` непрерывно > 50 мс,
`FC_STATUS_GYRO_OVERFLOW` (0x80) и внутренний `gyroOverflowDetected()` BF сохранены.

- `src/fc_sitl/fc_parity.h`: добавлена `FC_PARITY_GYRO_OVERFLOW_SUSTAIN_US = 1625` мкс
  (13 отсчётов 8 кГц = время выхода AAF 258 Гц Butterworth 2-го порядка на 0.98·FSR при
  входе 40 рад/с; импульс короче 13 тиков не достигает порога, как и в BF AAF).
- `src/fc_sitl/fc_cleanroom.c`: `fc_update_gyro_overflow()` ставит latch только если сырой
  гироскоп выше `0.98·FSR` непрерывно ≥1625 мкс. Пока latch неактивен, начало серии хранится
  в существующем `gyro_overflow_time_us` (кодирование `time_us+1`, чтобы отличать от «нет
  серии»); при сбросе/выходе из серии поле обнуляется. Раскладка `fc_state_hash` не менялась,
  golden `hover_fc` при отсутствии переполнения не изменился.
- `src/fc_sitl/bf_host/bf_imu_model.c`: добавлен `IMU_OVERFLOW_SUSTAIN_TICKS = 13` и
  `imu_update_gyro_overflow()` — статус бита 1 гироскопа считается по сырому входу до
  AAF/UI/шума в обоих режимах модели (INTERNAL и EXTERNAL/IDEAL); пост-фильтровая проверка
  `>0.98·FSR` для гироскопа убрана, accel-статус, quantize/clamp и выходы модели не менялись.
- `src/fc_sitl/bf_host/bf_host.h`: обновлён комментарий к `bf_host_gyro_overflow_detected()`
  (устойчивый 13-тиковый триггер). Патч 0038 не менялся: он уже читает `bf_host_imu_status()`,
  поэтому BF `gyroOverflowDetected()` и `FC_STATUS_GYRO_OVERFLOW` синхронны с CR в обоих режимах IMU.
- `docs/adr/ADR-040-fc-flight-control-parity-profile.md`: добавлен раздел T-204 с обоснованием.

## 3. Регрессионные тесты

- `tests/unit/test_rc_center_throttle.c` (собирается для CR и BF): в `test_gyro_overflow` добавлены
  короткие пики 1/2/9 тиков на клампе 40 рад/с (2291.8 dps) с последующим спадом до 338 dps и
  короткий пик сразу после `fc_on_respawn()` — `FC_STATUS_GYRO_OVERFLOW` и BF internal latch
  обязаны оставаться 0; затем устойчивый спайк 1980 dps / 120 тиков по-прежнему ставит latch и
  снимается за ~50 мс.
- `tests/unit/test_fc_sitl_bf_imu_noise.c`: одиночный отсчёт 1000 рад/с больше не ставит overflow
  (T-204), устойчивое насыщение 24 тика ставит флаг; счётчики/клэмп/NaN проверки сохранены.
- `tests/unit/test_flight_control_parity.c`: новый kind `K_OVERFLOW_BOUNDARY = 10` и сценарий
  `overflow_boundary_t204` (fast + full): нормальный полёт, короткие пики 1/2/9 тиков >0.98·FSR
  (включая сразу после `fc_on_respawn`), затем реальный спайк 1980 dps / 15 мс; поле JSON
  `overflow_false_hits`, проверки `false_hits=0`, latch >50 мс, PID zero/active.
- `tests/tooling/compare_flight_parity.py`: ветка kind 10 (`overflow_false_hits=0` у CR и BF,
  hits diff ≤4, clear 40–60 мс и diff ≤2 мс, PID zero/active, строка вывода `false=...`).
- `tests/tooling/test_compare_flight_parity.py`: self-test kind 10 (pair pass + ложный boundary
  overflow ловится).

## 4. Прогоны и результаты

Сборка (Windows, clang-cl):

```powershell
cmake --build build\windows-clangcl-cleanroom --target mt_app test_fc_sitl test_fc_parity test_flight_control_parity test_rc_center_throttle --parallel 6
cmake --build build\windows-clangcl --target mt_app test_fc_sitl_bf_msp test_fc_parity test_flight_control_parity test_rc_center_throttle test_fc_sitl_bf_imu_noise --parallel 6
```

| Проверка | Команда | Результат |
|---|---|---|
| unit overflow/respawn CR | `build\windows-clangcl-cleanroom\test_rc_center_throttle.exe` | `backend=cleanroom checks=234 fails=0` |
| unit overflow/respawn BF | `build\windows-clangcl\test_rc_center_throttle.exe` | `backend=betaflight checks=1315 fails=0` |
| BF IMU-модель | `build\windows-clangcl\test_fc_sitl_bf_imu_noise.exe` | `checks=110 fails=0`, `ALL TESTS PASSED` |
| FC SITL CR | `build\windows-clangcl-cleanroom\test_fc_sitl.exe` | `checks=381 fails=0` |
| parity unit CR | `build\windows-clangcl-cleanroom\test_fc_parity.exe` | `checks=128391 fails=0` |
| parity unit BF | `build\windows-clangcl\test_fc_parity.exe` | `checks=128391 fails=0` |
| parity comparator overflow | `python tests\tooling\compare_flight_parity.py --filter overflow --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe` | `cases=4 checks_passed=32 LevelA=0 LevelB=0`; `overflow_boundary_t204 false=0/0 ovf=507/509 clear=50.0/50.1ms` |
| parity comparator fast | та же команда с `--fast` | `cases=34 checks_passed=433 LevelA=0 LevelB=0` |
| parity comparator full | та же команда без `--fast` | `cases=96 checks_passed=1231 LevelA=0 LevelB=0` |
| comparator self-test | `python tests\tooling\test_compare_flight_parity.py --script tests\tooling\compare_flight_parity.py` | `checks=23 fails=0` |
| ctest CR (релевантный набор) | см. §4.1 | см. таблицу ниже |
| ctest BF (релевантный набор) | см. §4.1 | см. таблицу ниже |
| check_deps | `python scripts\check_deps.py` | см. §4.1 |
| check_flags | `python scripts\check_flags.py --compile-commands build\windows-clangcl-cleanroom\compile_commands.json` | см. §4.1 |
| check_symbols | `python scripts\check_symbols.py --build-dir build\windows-clangcl-cleanroom --platform windows` | см. §4.1 |
| check_mojibake | `python scripts\check_mojibake.py` | см. §4.1 |

### 4.1. ctest и гейты (финальный прогон)

| Проверка | Команда | Результат |
|---|---|---|
| ctest CR (нативные) | `ctest --test-dir build\windows-clangcl-cleanroom -R "^(core_powertrain_unit\|core_physics_unit\|core_physics_refs\|fc_sitl_unit\|fc_parity_unit\|rc_center_throttle\|app_fc_defaults\|flight_control_e2e\|flight_control_parity_fast\|flight_control_parity\|flight_control_parity_compare_selftest\|headers_compile\|app_flight_log_unit\|app_flight_replay_unit\|flight_log_compare_selftest\|api_version_contract\|preset_loader\|flight_log_e2e\|flight_replay_e2e\|det_hover_fc)$" --output-on-failure` | 15/15 нативных passed (в т.ч. `flight_control_parity_fast` 6.21 с, `flight_control_parity` 19.65 с); 5 Python-целей `Not Run` из-за устаревшего пути `C:/ProgramData/miniconda3/python.exe` в кэше сборки — проверены напрямую (ниже) |
| ctest BF (нативные) | та же команда для `build\windows-clangcl` (+ `fc_sitl_bf_smoke/vspi/osd_bb/msp/imu_noise/rc_smoothing`, `det_hover_bf`) | 20/20 нативных passed (`flight_control_parity_fast` 7.92 с, `flight_control_parity` 25.13 с); 4 Python-цели `Not Run` по той же причине — проверены напрямую (ниже) |
| Python-цели CR | `python tests\tooling\test_compare_flight_parity.py --script tests\tooling\compare_flight_parity.py`; `python tests\tooling\test_flight_log_compare.py --script scripts\compare_flight_log_bb.py --fixture docs\handoff\evidence\AUDIT-006-A-001\capture.bbl --workdir <tmp>`; `python tests\tooling\test_flight_log_e2e.py --app build\windows-clangcl-cleanroom\mt_app.exe --workdir <tmp> --fc-backend cleanroom --compare-script scripts\compare_flight_log_bb.py`; `python tests\tooling\test_flight_replay_e2e.py --app build\windows-clangcl-cleanroom\mt_app.exe --workdir <tmp> --fc-backend cleanroom`; `python scripts\run_determinism.py --sim build\windows-clangcl-cleanroom\mt_sim.exe --replay tests\replays\hover_fc.mtreplay --golden tests\determinism\golden\hover_fc.hashes --workdir <tmp> --scenario hover_fc` | self-test `checks=23 fails=0`; compare self-test `PASS (33 проверки, 0 падений)`; `flight_log_e2e: PASS (cleanroom, 9124 проверки)`; `flight_replay_e2e: PASS (cleanroom, 164 проверки)`; `determinism hover_fc: OK (4801 hashes)` |
| Python-цели BF | `test_flight_log_e2e.py --app build\windows-clangcl\mt_app.exe --fc-backend betaflight`; `run_determinism.py ... hover_bf.mtreplay ... hover_bf.hashes ... hover_bf`; self-tests те же | `flight_log_e2e: PASS (betaflight, 9167 проверок)`; `determinism hover_bf: OK (4801 hashes)`; self-tests `23/0` и `33/0` |
| check_deps | `python scripts\check_deps.py` | `OK (14 модулей, граф ацикличен)`; штатные WARN о путях-заглушках `audio_synth`/`platform_fs` |
| check_flags | `python scripts\check_flags.py --compile-commands build\windows-clangcl-cleanroom\compile_commands.json` | `OK (32 детерминированных файлов, clang-cl: 32)` |
| check_symbols | `python scripts\check_symbols.py --build-dir build\windows-clangcl-cleanroom --platform windows` | `OK (9 библиотек, 78172 инструкции, 30 объектов)` |
| check_mojibake | `python scripts\check_mojibake.py` | `OK (799 файлов, бинарных пропущено: 140)` |
| py_compile / diff | `python -m py_compile tests\tooling\compare_flight_parity.py tests\tooling\test_compare_flight_parity.py tests\tooling\test_flight_log_e2e.py`; `git diff --check` | OK; diff чистый |

### 4.2. Свежие полётные логи после фикса

`output/build/261227-t204-final/{acro7,axes7}_{cleanroom,betaflight}` (gitignored; запуск
`mt_app.exe --start-flight --autotest --scenario autotest-acro|autotest-axes --frames 3000|1900
--throttle-us 1380 --preset presets/drone_7_racing.json --level levels/bando/bando.mtlvl`):

| Сессия | Строк | Overflow-прогонов | `low_peak` | Прогоны (t, длина, пик 20 мс до старта) |
|---|---:|---:|---:|---|
| `acro7_cleanroom` | 43601 | 4 | **0** | 13421 (80 мс, 2292), 16766 (69 мс, 2292), 37645 (399 мс, 1988), 40358 (79 мс, 2225) |
| `acro7_betaflight` | 43613 | 5 | **0** | 13424 (78 мс, 2292), 16776 (71 мс, 2292), 27760 (61 мс, 2292), 36009 (234 мс, 1995), 39358 (193 мс, 2005) |
| `axes7_cleanroom` | 27101 | 4 | **0** | 12266 (54 мс, 2292), 15748 (65 мс, 2292), 21767 (399 мс, 2292), 25811 (81 мс, 2292) |
| `axes7_betaflight` | 27113 | 3 | **0** | 12165 (56 мс, 2292), 15675 (65 мс, 2292), 25222 (74 мс, 2292) |

На первом крэше (CR `acro7` t≈3312 мс, `axes7` t≈6787 мс) overflow теперь отсутствует; все
оставшиеся прогоны — реальное устойчивое насыщение FSR (2292 dps / 1988–2225 dps), включая
случаи, начинающиеся на крэше при длительном вращении.

## 5. Остаточные риски / что не закрыто

- Выбранный sustain-порог 1625 мкс (13 тиков 8 кГц) откалиброван по AAF 258 Гц для входа на
  клампе 40 рад/с. Для входа, лишь слегка превышающего 0.98·FSR, CR срабатывает не позже
  фильтрованного AAF/BF-пути (раньше на единицы мс); это не влияет на реальные насыщения на
  клампе и не ослабляет порог. Однократные/короткие (≤12 тиков) контактные пики крэша больше не
  поднимают latch; устойчивые >13 тиков (>1.6 мс) по-прежнему считаются переполнением (как и
  AAF-путь BF).
- Артефакт clean-окна в T-194 `analyze_parity_acceptance_t194.py` (обрезанный хвост активного
  latch после respawn) не исправлялся, чтобы не переписывать исторические материалы T-194;
  при следующей приёмке (T-195/T-196) `low_peak` следует оценивать по полному логу/полной
  серии либо учитывать активный latch на границе окна.
- Долгосрочное хаотическое расхождение траекторий CR↔BF (F-1/T-201) и остальные пункты T-194
  вне рамок T-204; golden и `include/mt_api/*` не менялись.
