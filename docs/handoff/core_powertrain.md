# handoff: core_powertrain (Stage 1)

**Состояние:** реализован по `include/mt_api/core_powertrain.h` v2.0 в `src/core/powertrain/`:
- `pt_internal.h` — приватные хелперы; `pt_battery.c` (2-RC Тевенин, OCV, R(T,SoC), Peukert,
  гистерезис, тепло, деградация, `desc_default`); `pt_codec.c` (DShot CRC4/encode/decode, eRPM,
  EDT, GCR/wire, `pt_erpm_to_rpm`); `pt_esc.c` (Bluejay-совместимый FSM: arming 300 мс, startup,
  RUN, brake/3D, desync, fault, signal_lost, дитеринг, телеметрия); `pt_motor.c` (BLDC DC-эквивалент
  с точной экспонентой, потери, 2-узловая тепловая модель); `pt_prop.c` (полиномы C_T/C_P, H-сила,
  реверс); `pt_world.c` (`pt_validate/create/destroy/reset/step/get_out/hash/gyro_torque`, шина,
  механика, `pt_out`).

**Проверено (Windows GCC 16.2.0):** `test_core_powertrain` (113 проверок: кодеки U-DSH-01..15,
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
при необходимости — расширение API (timing в kt_eff, torque brake) через ADR.

## T-158 (2026-12-23): исправление demag-метрики и устойчивость на полном газу

- **Причина раскачки на полном газу (roll/pitch/yaw, cleanroom и Betaflight):** в `pt_world.c`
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
