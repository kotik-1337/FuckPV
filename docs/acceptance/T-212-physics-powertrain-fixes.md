# T-212 — Physics/powertrain parity fixes

Ветка: `task/T-212-physics-powertrain`; база: `main` `592af7a`.

## Цель

Довести изменения физики, powertrain, профилей и сценариев T-212 до паритета CR↔BF без
ослабления порогов: устранить respawn-расхождения, синхронизировать ARM после force disarm,
перегенерировать golden по ADR-040 и получить зелёные полные ctest.

## Что сделано

### Физика и powertrain

- `src/core/body/cb_aero.c`, `src/core/body/cb_integrator.c` — новые H-сила роторов и
  демпфирование сохранены; временный откат этих файлов к HEAD не устранял respawn-fails.
- `src/core/powertrain/pt_world.c` — сохранены per-preset лимиты ESC/burst, offset-снижение
  общей скважности при пределе АКБ (`w_limit_load_offset`), удаление Rds из DC-уравнения
  мотора, учёт ротора мотора в гиромоменте и обновлённый `pt_hash`.
- Бисекция выявила регрессию respawn в добавлении `rotor_inertia_kgm2` в суммарный момент
  инерции `J` пропеллера: с ним `--fast --filter respawn` давал 8 Level A fails, без него —
  0. Добавление `J` откачено; гиромомент с ротором мотора оставлен (изолированно PASS).
- `src/core/powertrain/pt_battery.c` — множитель `ts` для R1/R2 сохранён.
- `src/core/physics/cp_world.c`, `cp_world_battery.h`, `pt_internal.h` — приватные хуки
  per-preset лимитов; `src/app/mt_preset.*`, `mt_app.c`, `mt_sim_main.c` применяют лимиты.
- Пресеты: добавлены `powertrain_limits`; обновлены 5" Freestyle (батарея 45C/90C, R0/R1/R2,
  таймконстанты) и 7" Long-Range (2807 1000KV, 7×3.5×3); обновления 3"/5R/7R сохранены.
- `tests/unit/test_flight_control_parity.c`: `base_us` racing 5"/7" = 1205/1190 мкс;
  `FP_HOVER_BASE_US` = 1234 мкс (при 1233 у CR был вертикальный дрейф `dv=-0.554 м`;
  после изменения CR `+0.018`, BF `+0.022` при пределе 0.2 м).

### Синхронизация ARM CR↔BF

- В `src/fc_sitl/patches/0040-host-hal-force-disarm-reset.patch` перенесена
  детерминированная обработка BOXARM/AUX1 (`host_sync_arm_switch`): на том же тике
  обновляются `rcData[4]`, mode-mask и `tryArm()`; гейтинг только после force disarm
  (`host_force_disarm_rearm`), штатный первый ARM не затрагивается.
- Патч-сет проверен чистым применением с нуля (temp-копия submodule) и переподготовкой
  `build/windows-clangcl/bf-src` с `BF_PREPARE_FORCE=ON`.

### Приложение и тесты

- `src/app/mt_app.c`: на окне re-arm после crash/respawn синтетический газ удерживается low
  (BF требует низкий газ для ARM; иначе full-throttle сценарии оставались disarmed).
  Длительность импульса в `flight-log-*-crash` увеличена до 1200 тиков: при новой батарее
  45C/90C и лимитах прежние 800 тиков не набирали энергию удара; теперь cycle-crash даёт
  два полёта с одним crash/respawn в каждом, early-crash — crash ~2.47 с и respawn ~2.82 с.
- `tests/tooling/test_mt_app.py`: ожидание BF PID обновлено на `41/76/46`; для e2e
  `select-start` (7" Long-Range) задан газ 1300 мкс вместо 5"-hover 1242.
- `tests/unit/test_fc_sitl_bf_smoke.c`: ожидания 3"/7" PG round-trip и facade приведены к
  текущему профилю T-212.
- `tests/unit/test_mt_app.py`/`test_fc_sitl_bf_smoke.c` проверены повторным запуском.

### Golden и replay

Перегенерированы все 7 затронутых сценариев по ADR-040: каждая replay-генерация выполнена
дважды (байт-идентично), затем по три replay-прогона (байт-идентичные hashes):
`free_fall` (`0x6e038d871a04332b`), `hover` (`0x29fd7376feeef6fb`),
`step` (`0xc9df2b7ccdac0a8a`), `terminal` (`0x58bb18b3ae61bdae`),
`crash` (`0x9b83d016cc28c2ad`), `hover_fc` (`0x97808753ecb13589`),
`hover_bf` (`0xdf9efeb2846bc4b0`).

## Проверки

- `compare_flight_parity.py --fast`: `37` сценариев, `515` checks, `LevelA_fails=0`, `LevelB_fails=0`.
- Полный `compare_flight_parity.py` (без `--fast`): `105` сценариев, `1402` checks,
  `LevelA_fails=0`, `LevelB_fails=0`.
- Полный ctest cleanroom: `100% tests passed, 88/88`; skipped `flight_control_parity_compare_fast`
  и `flight_control_parity_compare` (штатно без peer); `CLEANROOM_RC=0`.
- Полный ctest betaflight: `100% tests passed, 97/97`; skipped те же две compare-цели;
  `BF_RC=0`.
- Determinism: cleanroom 7/7 PASS, betaflight 7/7 PASS.
- Гейты: `check_deps OK (14 модулей, граф ацикличен)`; `check_flags OK` (142 и 32
  детерминированных файла, clang-cl); `check_symbols OK` (BF: 10 библиотек, 150828 инструкций;
  cleanroom: 9 библиотек, 80204 инструкции); `check_mojibake OK (820 файлов, бинарных 140)`;
  `git diff --check` чист.

## Ограничения

- Из-за регрессии respawn откачено только добавление `rotor_inertia_kgm2` в суммарный `J`
  пропеллера; остальные изменения T-212 сохранены.
- Локально проверены Windows-сборки `clang-cl`; Linux/WASM-прогоны не выполнялись.
- В полном ctest две compare-цели пропущены штатно (нет peer-сборки в ctest-конфигурации);
  отдельный прямой прогон компаратора выполнен для обоих режимов и дал 0 fails.
