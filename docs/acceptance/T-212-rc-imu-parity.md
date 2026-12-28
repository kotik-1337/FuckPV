# T-212 — паритет CR↔BF: RC timing/smoothing/FF и IMU-конвейер

Дата: 2026-12-28
Ветка: `task/T-212-rc-imu-parity` (база `main` `5abd5f7`)
Новая сборка: `output/build/261228-083826-task-T-212-rc-imu-parity/windows-x64`
Baseline для сравнения: `output/build/261228-023507-main/windows-x64/replay_cr_t212e` (не изменялся)

## 1. Что сделано

### 1.1. RC timing / smoothing / feedforward

- `src/fc_sitl/fc_parity.c` / `fc_parity.h`: измеренный RX-интервал вместо жёстких 4000 мкс:
  - `fc_parity_ctrl_rx_note_frame()` измеряет delta между кадрами, clamp 950..65500 мкс,
    `rx_interval_valid`, `rx_rate_hz = 1e6 / interval`;
  - auto-cutoff smoothing и feedforward используют один и тот же измеренный
    `rx_interval_us` / `rx_rate_hz`; при невалидном интервале сброс `sample_count`;
  - фаза `rx_new` для PID приведена к BF `taskUpdateRxMain`: кадр N → задержка 3 тика
    (375 мкс при 8 кГц), метка времени — момент выдачи кадра;
  - `gyro_out` сохраняется после gyro LPF2/LPF1 для диагностики и overflow reset.
- `src/fc_sitl/fc_cleanroom.c`: виртуальный RX выдаёт кадры с `rx.rate_hz`, измерение
  интервала идёт по фактическим меткам кадров; `rx_new_pending` ставится через 3 тика.
- BF host-HAL (`patches/0041-host-hal-rc-imu-parity-diag.patch`): добавлена диагностика
  `bf_host_parity_diag_get` (текущий RX-интервал/частота/валидность, cutoffs, последняя
  метка `rx_new`, `gyroADC`/`gyroADCf`, overflow latch) и чтение новых полей из `rc.c`.
- В `fc_parity`/BF остаются прежние PID, пресеты, rates, физика и пороги overflow.

### 1.2. IMU pipeline parity

- Вынесен общий чистый модуль `src/fc_sitl/imu_model.{h,c}` (без дублирования формул):
  misalignment, turn-on bias + OU bias instability, ARW, гармоники моторов/erpm,
  frame resonance, broadband, scale error, AAF 2-го порядка (258 Гц), UI-фильтр,
  16-битная квантизация/clamp FSR, accel-пайплайн, вибрация от моторов, устойчивый
  raw overflow trigger, `set_drive`, bus jitter, сериализация состояния.
- `src/fc_sitl/bf_host/bf_imu_model.c` оставлен адаптером к общему модулю; API
  `bf_host_imu_*` сохранён. `CMakeLists.txt`: `imu_model.c` подключён в cleanroom
  `fc_sitl` и в `MT_BF_HOST_SOURCES`.
- `fc_cleanroom.c`: каждый тик 8 кГц выполняется тот же конвейер, что vSPI/gyroUpdate BF:
  FRD→BF sensor frame → `fc_imu_model` (model + `set_drive` по motor/erpm/vbat/temp) →
  `fc_round_i16` counts по FSR → калибровка `gyroZero` в counts (стартует при создании FC,
  сохраняется через DISARM/force disarm) → `gyroUnfilt`/`gyroADC` в deg/s;
  overflow latch: trigger от устойчивого статуса модели (сырой вход >0.98*FSR),
  reset по отфильтрованному `gyroADCf` <92.5% FSR дольше 50 мс.
- BF host-HAL (`fc_host.c`, патч 0041): для реалистичного IMU (`IMU_INTERNAL` + не
  `IDEAL`) калибровка `gyroStartCalibration(false)` стартует при загрузке FC, как в
  штатном `init()` и cleanroom; для `EXTERNAL`/`IDEAL` калибровка не запускается.
- `fc_state_hash` расширен состоянием общего IMU-модуля и новыми полями RX timing.

### 1.3. Replay / manifest

- `scripts/replay_bf_log_in_cr.py`: по умолчанию выбирает свежий
  `output/build/*/windows-x64/cleanroom/mt_app.exe` (а не `build/...`), печатает путь и
  SHA-256, записывает `cr_bin` и `cr_bin_sha256` в `manifest.json`.
- Новый replay: `output/build/261228-083826-task-T-212-rc-imu-parity/windows-x64/replay_cr_t212f/`.
  Manifest: `all_ok=true`, 9/9 сессий; использован бинарник
  `output/.../cleanroom/mt_app.exe` SHA-256
  `928089638731a9efbe27793fb1c2bfe706c5291b2abc800f7d9fe226059f15dc`.

## 2. Unit-тесты и регресс

- `test_t212_parity` (новый, `tests/unit/test_t212_parity.c`):
  - RC timing: 4000 мкс → 250 Гц, auto cutoff 93 Гц; 4200 мкс → 238.1 Гц, cutoff 89 Гц;
    FF scaling ratio в допуске; фаза `rx_new` = кадр + 375 мкс; моторный фронт в допуске;
  - IMU: `gyroUnfilt` совпадает с эталоном общего `imu_model.c`:
    - cleanroom: max |CR − ref| = `0.000215 dps`, `checks=96107 fails=0`;
    - betaflight: max |BF − ref| = `0.000016 dps`, `checks=96107 fails=0`;
  - overflow: latch по устойчивому сырому >0.98*FSR и reset после >50 мс ниже 0.925*FSR.
- `tests/unit/test_fc_parity.c`: добавлен `test_t212_rc_timing_parity` (4000/4200 мкс);
  обе сборки: `checks=128406 fails=0`.
- Релевантный ctest:
  - cleanroom: 10/10 passed (`fc_sitl_unit`, `fc_parity_unit`, `rc_center_throttle`,
    `t212_parity`, `flight_control_e2e`, `flight_control_parity_fast`,
    `flight_control_parity`, `flight_control_parity_compare_selftest`; 2 compare skipped);
  - betaflight: 13/13 passed (тот же набор + `fc_sitl_bf_smoke`,
    `fc_sitl_bf_imu_noise`, `fc_sitl_bf_rc_smoothing`; 2 compare skipped).

## 3. Replay 9 BF-логов: до/после

Команда: `scripts/replay_bf_log_in_cr.py` (новый CR `mt_app.exe` из output-сборки) +
`scripts/compare_replay_logs.py --source-dir output/build/261228-023507-main/windows-x64/betaflight/output/logs`.
Baseline — `replay_cr_t212e/compare.json`; новый — `replay_cr_t212f/compare.json`.

| Сессия | Пресет | crash BF→CR (до) | crash BF→CR (после) | 1-й crash, мс (до→после) | overflow BF→CR (до→после) | pre-crash RMS, dps (до→после) | full RMS, dps (до→после) |
|---|---|---:|---:|---:|---:|---:|---:|
| 20261228-003541 | 3" cinewhoop | 1→2 | 1→5 | 13779→6192 / 13779→6189 | 349→1757 / 349→1071 | 6.10→6.53 | 384.18→319.95 |
| 20261228-003631 | 3" cinewhoop | 0→4 | 0→0 | —→4842 / —→— | 0→646 / 0→138 | 15.08→161.27* | 266.05→161.27 |
| 20261228-003743 | 3" cinewhoop | 0→3 | 0→3 | —→8011 / —→8276 | 129→460 / 129→449 | 14.07→14.93 | 283.14→323.97 |
| 20261228-003817 | 5" freestyle | 1→3 | 1→3 | 29118→9148 / 29118→9146 | 348→694 / 348→488 | 19.50→19.58 | 272.72→251.79 |
| 20261228-003916 | 5" freestyle | 1→7 | 1→4 | 35282→5317 / 35282→5306 | 348→1118 / 348→2872 | 23.67→23.80 | 367.66→450.29 |
| 20261228-003958 | 7" longrange | 3→5 | 3→1 | 6314→4545 / 6314→4549 | 59→697 / 59→0 | 26.41→26.36 | 249.21→199.05 |
| 20261228-004130 | 5" racing | 3→8 | 3→2 | 25282→7577 / 25282→7549 | 698→1206 / 698→394 | 26.45→26.53 | 324.38→261.60 |
| 20261228-004243 | 5" racing | 1→2 | 1→5 | 20868→9163 / 20868→9172 | 348→349 / 348→1093 | 14.54→14.63 | 339.43→414.76 |
| 20261228-004311 | 7" racing | 4→8 | 4→8 | 8965→4771 / 8965→4759 | 753→761 / 753→351 | 17.89→17.87 | 311.05→281.88 |

`*` В `003631` baseline CR падал на 4842 мс, поэтому pre-crash окно было коротким;
после исправлений CR не падает (0 крашей), окно pre-crash — вся сессия, поэтому RMS
161.27 не сопоставим напрямую с 15.08. `status_ok=true` и `low_peak_runs=0` во всех
парах до/после.

Первое расхождение моторных команд (max |CR−BF| по m0..m3, порог 0.05):
`003541` 1152→1152 мс, `003631` 732→732, `003743` 1472→1443, `003817` 1292→1279,
`003916` 1324→1311, `003958` 2191→2205, `004130` 888→898, `004243` 1143→2866,
`004311` 655→639. Максимальное расхождение моторов осталось 1.000 во всех сессиях,
кроме `003631` (1.000→0.930). В CSV BF/CR нет столбцов attitude/quaternion и метрики
`g5`, поэтому Δatt/g5 на этих логах не вычислялись.

### Вывод по паритету (без маскировки остатка)

- Заявленные дефекты RC/IMU-трактов устранены на уровне общего кода и unit-тестов:
  измеренный RX-интервал/фаза `rx_new`, одинаковый auto-cutoff/FF, общий IMU-пайплайн
  (AAF/UI/quantize/clamp/вибрации/overflow trigger/reset), единая калибровка при загрузке.
- На старых 9 BF-логах полный полётный паритет **не принят**: результаты смешанные.
  Улучшились `full RMS` в 6/9 сессий, число крашей в `003631` (4→0), `003958` (5→1),
  `004130` (8→2), `003916` (7→4); но в `003541`, `004243` крашей стало больше,
  pre-crash RMS в основном остался на уровне 6–27 dps (кроме `003631`, где окно иное).
  Остаточное расхождение — численный дрейф/impact и различия траектории; оно не
  маскировалось и требует отдельных задач по физике/impact-окнам.
- Эти BF-логи записаны до добавления boot-калибровки в BF host-HAL; для финальной
  оценки паритета нужны новые парные BF-логи на сборке с патчем 0041.

## 4. Сборка и гейты

- Собраны cleanroom и betaflight (`mt_app.exe`, `mt_sim.exe`), ресурсы скопированы в
  новый output-каталог; старый `output/build/261228-023507-main` не перезаписывался.
- SHA-256 `mt_app.exe`:
  - cleanroom: `928089638731a9efbe27793fb1c2bfe706c5291b2abc800f7d9fe226059f15dc`
    (совпадает с `build/windows-clangcl-cleanroom/mt_app.exe`);
  - betaflight: `df391fa5bcf2eeaf74d65db8a5447e346edab3b1d584b5ee2652ff68c2f121ac`
    (совпадает с `build/windows-clangcl/mt_app.exe`).
- Патч `0041-host-hal-rc-imu-parity-diag.patch` проверен `git apply --check` на
  исходных файлах BF (rc.c, rc.h, fc_host.c) — exit 0.
- Гейты:
  - `check_deps.py`: OK (14 модулей, граф ацикличен; 2 предупреждения о пропущенных
    необязательных путях audio_synth/platform_fs);
  - `check_flags.py`: cleanroom OK (33 файла, clang-cl), betaflight OK (143 файла);
  - `check_symbols.py`: cleanroom OK (9 библиотек, 85399 инструкций), betaflight OK
    (10 библиотек, 151416 инструкций);
  - `check_mojibake.py`: OK (822 файла, 140 бинарных пропущено);
  - `git diff --check`: чисто (только предупреждение Git о LF→CRLF для
    `bf_imu_model.c`, не ошибка).
