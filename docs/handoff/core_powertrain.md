# handoff: core_powertrain (Stage 1)

**Состояние:** реализован по `include/mt_api/core_powertrain.h` v2.0 в `src/core/powertrain/`:
- `pt_internal.h` — приватные хелперы; `pt_battery.c` (2-RC Тевенин, OCV, R(T,SoC), Peukert,
  гистерезис, тепло, деградация, `desc_default`); `pt_codec.c` (DShot CRC4/encode/decode, eRPM,
  EDT, GCR/wire, `pt_erpm_to_rpm`); `pt_esc.c` (Bluejay-совместимый FSM: arming 300 мс, startup,
  RUN, brake/3D, desync, fault, signal_lost, дитеринг, телеметрия); `pt_motor.c` (BLDC DC-эквивалент
  с точной экспонентой, потери, 2-узловая тепловая модель); `pt_prop.c` (полиномы C_T/C_P, H-сила,
  реверс); `pt_world.c` (`pt_validate/create/destroy/reset/step/get_out/hash/gyro_torque`, шина,
  механика, `pt_out`).

**Проверено (Windows GCC 16.2.0):** `test_core_powertrain` (113 проверок на дату T-001; актуально 300/300 — T-002-frames-fix, см. ниже: кодеки U-DSH-01..15,
GCR round-trip, eRPM, батарея, 12 негативных `pt_validate`, мотор/проп, `pt_world`/детерминизм/
`pt_hash`, bench) PASS; WASM PASS; `check_deps/flags/symbols` OK. Приняты исправления по
кросс-ревью (ADR-020): знак `torque_nm` в `pt_prop.c` (`+sign(ω)·Q`), carry-дитер Q16 в `pt_esc.c`.

**Отклонения/ограничения:**
- `pt_esc_dshot_rx` обнуляет `t_since_frame_s` на валидном кадре (detect SIGNAL_LOST); время не продвигает;
- тепловые модели батареи/мотора используют `T_amb = 25 °C` (поля среды нет в замороженных desc);
- `timing` ESC валидируется/хранится, но в `kt_eff` не вносится (нет входа в `pt_motor_step`);
- demag-метрика считается в `pt_world`; автономный `pt_esc` без мотора имеет `demag_metric=0`;
- `BRAKE`: duty=0, активный тормозной момент в мотор не передаётся;
- найденные несостыковки research/03 зафиксированы в тестах (квантование eRPM ~0.35 %, M-PROP-06 vs
  формула заголовка, нагрев мотора ~118 °C при 35 А/4 с, абсолютные V_term при постоянном SoC, j_max).

**Производительность:** `pt_step` 1,06–1,22 мкс/тик при бюджете ≤10 мкс/тик (`docs/perf/core_powertrain.md`).

**Следующий шаг:** подключение пресетов JSON через загрузчик (presets/), калибровка под Cinelog30,
при необходимости — расширение API (timing в kt_eff, torque brake) через ADR. *(Выполнено далее:
пресеты JSON подключены (T-002), калибровка 3" под Cinelog30 V3 — T-005-frames-fix, 6-й пресет
tinywhoop 75 мм — T-007-frames-fix.)*

## T-158 (2026-12-23): исправление demag-метрики и устойчивость на полном газу

  время демодуляции считалось с `V_bus - |E|`; на установившемся полном газу 5" 6S
  (ω≈3000–3230 рад/с, ~29–39 А/мотор) это давало `demag_metric≈1.9` (> порога LOW=0.95) на
  каждом тике. `demag_cut` сбрасывал `duty_target=0`, `rpm_power_slope=9` разгонял скважность
  заново — пила ~150 Гц (≈19–20 срезов/125 мс), падение тяги и потеря дифференциального
  управления; FC уходил в насыщение микшера/раскачку. Дефект физики ESC проявлялся одинаково
  в CR и BF.
- **Исправление:** в `pt_world.c` для спада тока на свободном ходу используется
  `V_bus + |E|` (ЭДС и напряжение шины направлены на спад тока); `V_bus - |E|` — напряжение
  разгона на ON-интервале. `demag_cut`/DESYNC-пороги и логика `pt_esc` не менялись.
- **Проверки:** `test_core_powertrain` 123/0 (новый `test_full_throttle_demag`: полный газ 2047,
  2 с, `max_demag=0.406<0.95`, `min_duty=1.000`, `spread=0.0000`, ESC в RUN, fault=0);
  `test_flight_control_e2e` 215/0 CR и BF; `test_flight_log_e2e` 2844 CR / 2864 BF (новый блок
  полного газа stage4 2000 мкс: окно 0.8–1.35 с — CR rms roll/pitch/yaw 0.0008/0.0010/0.0011
  рад/с, BF 0.0011/0.0011/0.0009, моторы 1.000/0.998, respawns/crashes/nan=0);
  `ctest -LE slow -j4`: CR 69/69 (2 SKIP), BF 78/78 (2 SKIP). Golden `hover`, `step`,
  `hover_fc`, `hover_bf` перегенерированы по ADR-040 (double-gen + 3 replay, см.
  `docs/perf/mt_sim.md`).

## T-002-frames-fix (2027-01-02): исправления AUDIT-001-frames-fix (A-001, A-003, A-005, A-006, A-008, A-009, A-010)

- **A-001 (MAJOR) — arming ESC только по валидным DShot-кадрам** (`pt_esc.c`, `pt_world.c`):
  `pt_esc_step` накапливает `t_arm_zero_s` только в тике, где был валидный кадр от
  `pt_esc_dshot_rx` (`t_since_frame_s==0 && frames_ok>0`); при `throttle_cmd>=48` таймер
  сбрасывается; таймаут `dshot_timeout_ms`/`SIGNAL_LOST` сбрасывает `armed` и `t_arm_zero_s`.
  При потере кадров одного мотора он disarmed, остальные продолжают работать; первый кадр >48
  после тишины/потери не запускает мотор; re-arm — только после 300 мс валидных нулевых
  кадров. `pt_respawn_reset` выставляет `t_since_frame_s=dt`, чтобы сброс не имитировал
  принятый кадр. Тесты `test_esc_arming_a001`: standalone `pt_esc`, мир без кадров, частичная
  маска `dshot_valid=0x0E`, `SIGNAL_LOST→recovery` и первый кадр >48 после потери.
- **A-003 (MINOR) — жёсткий потолок `max_erpm`** (`pt_esc.c`): в RUN при
  `|erpm| > max_erpm` `duty_target` не растёт и дополнительно ограничивается
  `duty_applied * (max_erpm / |erpm|)`; после возврата под потолок ограничение снимается
  (рост — по `rpm_power_slope`). Тест `test_max_erpm_a003`: при `max_erpm=120000` eRPM
  удерживается ≤+5 %, скважность <1, тяга ниже, ESC остаётся RUN без fault.
  **Влияние на 3" пресет:** `presets/drone_3_cinewhoop.json` имеет `max_erpm=250000`, но
  ранее фактически уходил к ~326–329k eRPM; теперь полный газ упирается в потолок:
  установившийся eRPM ~250k, ток ~28 А, скважность ~0.5 — 3" станет ещё медленнее до
  перекалибровки пресета (на момент T-002 `presets/` не менялся; выполнено в T-004-frames-fix
  (PR #315) и T-005-frames-fix (PR #319): 3" перекалиброван под Cinelog30 V3, `max_erpm`
  250000 согласован в `presets/drone_3_cinewhoop.json`; T-007-frames-fix добавил tinywhoop
  75 мм — всего 6 пресетов). Ожидание
  `powertrain_current_limit_unit` (3cine) обновлено под потолок с добавлением проверок
  `|erpm| <= 1.05*max_erpm` и `duty < 0.99`.
- **A-005 (MINOR) — перегрев АКБ в физике** (`pt_battery.c`): множитель
  `1 + 0.02*(T - temp_max_c)` при `T > temp_max_c` перенесён в `r_ts_factor` (единый для
  R0/R1/R2, `pt_battery_r0_pack`, `pt_battery_step`, RC-ветвей и тепла); из
  `pt_battery_r_total` убран дубль. Arrhenius-база по-прежнему снижает R с ростом T, но
  относительно той же температуры без перегрева R выше (×1.5 при 95 °C при пороге 70 °C),
  просадка глубже, мощность ниже. Тест `test_battery_overtemp_a005`: флаг `OVERTEMP` на
  пороге/выше, ×1.5 `r0_pack` при 95 °C, рост `v_rc`/просадки и падение `p_w` относительно
  идентичной АКБ с отключённым порогом (`temp_max_c=200`).
- **A-006 (MINOR) — `turtle_mode`** (`pt_world.c`): при `turtle_mode[i]=1` и
  `esc.direction ∈ {BIDIR, BIDIR_REVERSED}` валидный кадр DShot в диапазоне 48..2047
  преобразуется `cmd' = 48 + 2047 - cmd` (инверсия знака `throttle_norm`, §5.3
  `bluejay_emulation.md`); команды <48 и направления NORMAL/REVERSED не затрагиваются;
  публичный заголовок не менялся. Тест `test_turtle_mode_a006`: прямой и реверсивный
  spin/thrust, реверс на ходу за 0.8 с, игнорирование флага для NORMAL (выход и хеш
  совпадают).
- **A-008 (MINOR) — канонический `pt_hash`** (`pt_world.c`): добавлены `duty_target`,
  `last_cmd`, `cmd_repeat`, мутируемые `esc.desc.{direction, edt_enable,
  bidirectional_telemetry}`, `bat.{cutoff_timer_s, cutoff_recover_s, cutoff_active}`,
  `esc.edt_phase`, `w->err_count` (R14); буфер 512 Б. Тест `test_hash_sensitivity_a008`
  проверяет чувствительность к каждому полю и восстановление хеша. **Golden:** изменение
  раскладки хеша меняет `cp_state_hash` всех сценариев; 6 golden и replay-манифесты
  перегенерированы по ADR-040 §6 / `docs/perf/mt_sim.md` (двойная генерация replay
  байт-в-байт + 3 replay байт-в-байт, платформа `windows-gcc-local`), заголовки replay
  (кроме manifest/final/CRC) не менялись; хеши/CRC — в `docs/perf/core_powertrain.md`.
- **A-009 (MINOR) — coast при отсечке АКБ** (`pt_motor.c`, `pt_world.c`, `pt_internal.h`):
  при активной отсечке шина `v_bus=0`, скважность ESC принудительно 0
  (`duty_target/applied=0`), ESC уходит в штатный brownout FAULT (`v_bus < v_brownout_v`);
  моторы считаются приватным `pt_motor_coast_step`: ток/медные потери/электрический момент
  = 0, остаются железо, механика и тепло; механика (проп/трение) даёт выбег. Выход:
  `ibat_a=0`, `power_w=0`, `vbat_v` — конечное напряжение покоя АКБ, активны флаги
  `PT_OUT_FLAG_BAT_CUTOFF`/`PT_BAT_FLAG_CUTOFF`. Тест
  `test_battery_cutoff_coast_a009`: переход в отсечку на вращающихся моторах, `current_a≈0`,
  `motor_torque_nm≈0`, `duty=0`, ESC FAULT/BROWNOUT, прирост температуры обмотки <2 °C за
  0.25 с, выбег rpm. Существующий T-203 обновлён по времени выбега (порог тяги прежний
  <0.05 Н).
- **A-010 (MINOR) — энергобаланс/тепло мотора** (`pt_motor.c`, `pt_world.c`,
  `pt_internal.h`): `derate = pt_motor_derate(desc, t_bell_c)`; `ke` и `kt_eff` оба
  масштабируются потоком магнитов; `pt_motor_predict_current`, демод-метрика, алгебра шины
  и `w_esc_cap_drive` используют тот же де-рейт; `p_mech_loss` добавлен в тепловой узел
  колокола (`motor_thermal_step`). Тест `test_motor_energy_derate_a010`: при 130→118 °C
  `kt_eff/ke` снижены по де-рейту, `predict_current` совпадает с шагом, энергобаланс
  `v_term*i = torque*ω + P_cu` <1 %, колокол с трением греется сильнее при том же ω и
  нулевом токе.
- **Проверки:** `test_core_powertrain` 300/300; полный `ctest -LE slow -j4` 104/104
  (1 штатный skip `mt_app_gl_smoke`); `ctest -L slow` 3/3 (`level_bando_test`,
  `level_race_ring_test_slow`, `flight_control_parity`); `replay_v1_v2` и все 6 `det_*`
  PASS на новых golden; гейты `check_deps` OK (13 модулей, WARN platform_fs),
  `check_flags` OK (144 clang-cl), `check_symbols` OK (10 библиотек, 154757 инструкций),
  `check_mojibake` OK (1094 файла), `git diff --check` чисто.
- **Открытые вопросы/ограничения:** A-003 закрыт в T-005-frames-fix (PR #319): 3" пресет
  перекалиброван под Cinelog30 V3, `max_erpm=250000` согласован в
  `presets/drone_3_cinewhoop.json` (T-004-frames-fix — PR #315); T-007-frames-fix добавил
  `presets/drone_tinywhoop_75.json` (6 пресетов); A-006 реализован в `pt_world` через инверсию
  DShot-команды для BIDIR* (поля `turtle_mode` в замороженном `pt_esc` нет), для
  NORMAL/REVERSED флаг игнорируется; A-009 сохраняет ESC FAULT/BROWNOUT на обесточенной
  шине как штатную защиту (моторы не RUN, а coast); `docs/perf/mt_sim.md` не изменялся.

## T-002-esc_simulation_bluejay (2027-01-02): достоверная модель Bluejay v0.21

- **Модель (`pt_esc.c`, `pt_internal.h`, `pt_world.c`, `pt_motor.c`):** добавлен приватный
  sidecar `pt_esc_ext` на каждый ESC (`pt_esc_cfg` — raw-layout 208 Б, дефолты v0.21.0,
  флаги/таймеры, EDT-планировщик 8 шагов, очередь событий до 8). Реализованы DShot-команды
  1..21, arming по 10 тикам T2 (0.321 с) валидных нулевых кадров, glitch-фильтр 100 мс,
  startup/initial-run/stall-retry, RPM protection и high-RPM лимитер (`rpm_power_slope`),
  демодуляция и demag cut, температурная ADC-шкала Bluejay (база 49 для 2S+, 92 для 1S,
  9 отсч./10 °C) и `temp_prot_c`, brake/3D и `brake_on_stop` (новый
  `pt_motor_brake_step`), телеметрия, маяк, стартовая мелодия и очередь событий писков.
  В `pt_world.c` — выбор режима мотора coast/drive/brake, потери/тепло ESC; `pt_esc`
  сохраняет упрощённый автономный путь для совместимости публичного ABI.
- **Скважность:** `esc_apply_duty_ext` пишет целую часть кода 8/9/10-битного ШИМ (без
  округления вверх), чтобы фактическая скважность не превышала лимит ESC/АКБ; dithering в
  Bluejay v0.21 не реализован.
- **Приватный мост (`src/core/physics/cp_world_esc.h`, `cp_world.c`, без изменения
  `include/mt_api/`):** POD `cp_esc_cfg` (208 Б, побитово равен `pt_esc_cfg`), `cp_esc_event`
  (tick, esc_index, kind, tone_id, strength, freq_hz, duration_ms), `cp_esc_event_kind`:
  `NONE=0, BEEP=1, STARTUP_MELODY=2, F1_SHORT=3, F2_SHORT=4, BEACON=5, SIGNAL_LOST=6,
  MOTOR_STALLED=7, SAVE_SETTINGS=8`; функции:
  `cp_world_esc_cfg_default(out)`, `cp_world_set_esc_cfg(w, esc_index, cfg)`,
  `cp_world_get_esc_cfg(w, esc_index, out)`, `cp_world_poll_esc_event(w, out)` (1/0/−1),
  `cp_world_clear_esc_events(w)`. `esc_index=-1` применяет ко всем ESC; невалидные
  настройки отклоняются (возврат −1) без частичного применения; вызов только между тиками.
  События — детерминированная FIFO-очередь фиксированного размера (64 в мире), в `pt_hash`
  не входят; `pt_world.clear`/reset очищают очередь. `pt_hash` расширен настройками и
  состоянием `pt_esc_ext` (буфер 2048 Б).
- **Тесты:** новый `tests/unit/test_core_powertrain_bluejay.c` (234 проверки: дефолты,
  команды/arming/глитчи, startup/stall, RPM/demag, EDT, температура, brake/3D, маяк,
  мелодия/события, хеш-чувствительность и двойной прогон); в `test_core_physics.c` добавлен
  `test_esc_bridge` (дефолты, 4 события мелодии, clear без изменения `cp_state_hash`,
  set/get roundtrip, невалидный индекс/cfg, `esc_index=-1`), HV3 порог `0.17`, ESC0
  `startup_power_min=20`; `test_core_powertrain` 300/300; `test_powertrain_current_limit`
  87/87; `test_core_physics` 125/125. `tests/unit/test_core_powertrain.c` и
  `test_powertrain_current_limit.c` переведены на время arming 0.34 с (10 тиков T2), A-001 —
  100 мс глитча. `tests/tooling/test_flight_log_e2e.py`: для 5 Racing steady-окно очищено
  от переходного процесса после re-arm (800 мс), допуск приведён к реальному полётному току
  ~137 А (125..150 А; статически на стенде ~170 А); для 7LR settle после re-arm увеличен до
  1000 мс (частичное восстановление burst-бюджета АКБ на disarm, transient >45 А длится
  ~0,9 с). Это изменение тестового инструмента вне зоны core — осознанное, с сохранением
  проверок лимитов/канала; 3cine-окно не ослаблялось.
- **Golden/replay (ADR-040):** двойная генерация replay и 3 replay байт-в-байт совпали
  (`windows-gcc-local`, `--hash-every 100`); новые финалы: `free_fall`
  `0x8868a76436da40fa` (crc `0xfe453d7d`, hashes `2F1941E2…6764`), `hover`
  `0xe7188b1bdd26c545` (crc `0x96c85d74`, hashes `CB1CC082…2537`, replay SHA `094327D9…24C77`),
  `step` `0xbdc1698369323116` (crc `0xc509f0fd`, hashes `99860A0C…794B`, replay SHA
  `5BD02DA9…3E3E`), `terminal` `0x2afc338cad36a806` (crc `0x005af999`, hashes `DB096CE0…4631`),
  `crash` `0xea93d0bec9938a9e` (crc `0x081b78a6`, hashes `3957D448…0217`), `hover_bf`
  `0x9a9548cf73507f7b` (crc `0x2e0731ad`, hashes `74ADA16A…22E4`); полные SHA-256 — в
  `docs/perf/core_powertrain.md` §T-002-esc_simulation_bluejay. Прежние финалы: `0xe2330cbc…`,
  `0x00ffe912…`, `0x6f96984e…`, `0xc6e0a7c0…`, `0x5797a9ca…`, `0x3df5f957…`.
- **Проверки:** сборка `windows-headless-nosdl`, unit/ctest, детерминизм, `check_deps`,
  `check_flags`, `check_symbols`, `check_mojibake`, `git diff --check` — см. отчёт PR/итог
  задачи; `encoding_hygiene_test` PASS; `flight_log_e2e` PASS (9393 проверки, 0 FAIL).
- **Открытые вопросы/ограничения:** в `test_flight_log_e2e.py` изменены только окна
  установления и допуск 5 Racing; поведение ESC при полном газе в полёте определяется
  набегающим потоком; dithering Bluejay v0.21 не реализован (ШИМ-код — целая часть);
  события писков — выходной канал, не влияющий на хеш/физику.
