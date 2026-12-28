# T-212 — пост-фиксы: force disarm, физика/powertrain/PID, паритет и сборка

Дата: 2026-12-28
После слияния: PR #230 `592af7a`, PR #231 `c5d8297`
Windows x64-сборка: `output/build/261228-023507-main/windows-x64`

## 1. Что вошло в main

- **PR #230 (`592af7a`) — force disarm и сбросы после crash/respawn/restart:**
  - приватный `fc_force_disarm()` в CR и BF host-HAL; снятие ARM, моторы/dshot=0, `arm_lock` до AUX low, повторный ARM только по AUX low→high;
  - сброс PID/фильтров/RC-smoothing/FF/throttle/AG/TPA/overflow latch/AHRS/IMU-переходных состояний;
  - обновлены сценарии/autotest/replay и тесты; публичный ABI не менялся.
  - Отчёт: `docs/acceptance/T-212-force-disarm-reset.md`.

- **PR #231 (`c5d8297`) — физика/powertrain/PID/yaw:**
  - гиромомент учитывает инерцию ротора; **суммирование `rotor_inertia` в `J` пропеллера откачено**, т.к. именно оно ломало respawn-паритет;
  - H-сила от локальной скорости `v + ω×r` и момент `arm×F_H` в `cb_aero.c`; демпфирование скорректировано с учётом класса/инерции;
  - `r_ts_factor` применяется к R0/R1/R2 батареи, пересчитаны потери/нагрев;
  - per-preset ESC/burst-лимиты, ограничение индивидуальных моторов без общего `alpha`; обновлены пресеты 3"/5F/5R/7LR/7R (5F — IR/C-rate, 7LR — 1000KV + 7×3.5×3 под P45B 45/59.85 А, 7R — 55 А/ESC);
  - PID/FF/фильтры/anti-gravity/yaw синхронно CR/BF: 3" снижены переусиление/FF/boost, подняты D_MIN/D; 3"/7" yaw rates 65, 5" 70; 5" I 16, 7" I 20/P77/FF142; `pid_sum_limit_yaw=450`.
  - Полный ctest: cleanroom **88/88**, betaflight **97/97**; parity comparator fast `37/515`, full `105/1402`, **Level A/B fails 0**; golden перегенерированы по ADR-040; gates OK.
  - Отчёт: `docs/acceptance/T-212-physics-powertrain-fixes.md`.

## 2. Паритет на тех же старых BF-логах

Те же BF-логи сборки `214557` прогнаны через новый CR:
- выход: `output/build/261227-214557-main/windows-x64/replay_cr_t212_after/`;
- `manifest all_ok=false`: валидатор ещё ожидает старую семантику статусов (source BF `0x90` vs `0x95` в `150155`; CR unarmed-строки `0x80` после force-disarm);
- сравнение показывает, что CR чаще/раньше падает и overflow/траектории расходятся; pre-crash RMS в основном `6–33 °/с`;
- **полный паритет по этим логам не принят**: логи записаны до force-disarm, новой физики/powertrain и новых PID; корректная финальная оценка возможна только на новых BF-логах с новой сборки. Синтетический parity-компаратор при этом зелёный (Level A/B 0).

## 3. Новая Windows x64-сборка

`output/build/261228-023507-main/windows-x64` (`HEAD c5d8297`, `BUILD_INFO.txt`):
- только `windows-x64`; `cleanroom` и `betaflight`; `run_5_racing.cmd`/`run_7_racing.cmd` **отсутствуют**;
- ресурсы `levels/` (с `level.i18n.json`), `presets/` (5 `drone_*.json` + `input_profile_elrs.json`), `assets/ui/`, `assets/props/`;
- SHA-256 `mt_app.exe`: CR `0CCF894765459DB7928663ED06D6C346E3EF1DC4A7574D53CF6A49B06975BFEF`, BF `389B12C978DC0C6E2E9A090EE30008F38EC2484925659A2B3855B960B8FDAB65`;
- PE AMD64; `--help` и headless smoke CR/BF OK; BF smoke подтверждает PID 5" `41/76/46,43/80/52,60/16/48`; старые логи/настройки не переносились.

## 4. Что осталось

1. Обновить replay-валидаторы/интерпретацию статусов под force-disarm (или явно отделить legacy-логи).
2. PO записывает новые ручные BF-логи на `output/build/261228-023507-main/windows-x64`; после них CR replay/compare, проверка 3"/5F/5R/7LR/7R и yaw, затем финальная приёмка T-212.
3. Проверить, что снятые ограничения/новые PID/физика дают ожидаемые отскоки, токи и yaw на реальных новых полётах.
