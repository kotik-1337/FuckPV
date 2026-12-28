# T-215 — OSD STATS: USED MAH и MAX CURRENT (Betaflight SITL)

Дата: 2026-12-28
Ветка: `task/T-215-osd-stats-current` (база `main` `e48b992`)
Область: `src/fc_sitl/patches/`, `tests/unit/test_fc_sitl_bf_osd_bb.c`
Публичный API `include/mt_api/` не изменялся. `research/`, `docs/STATUS.md`,
`docs/ORCHESTRATOR_LOG.md`, пользовательские JSON и `output/build/261228-*` не затрагивались.

## 1. Причины

A) `USED MAH` всегда `0mAh`: в патче
`src/fc_sitl/patches/0006-battery-host-injection.patch` SITL-ветка
`currentMeterADCRefresh()` в `src/main/sensors/current.c` обновляла только
`amperageLatest`/`amperage`, но не вызывала `updateCurrentmAhDrawnState()`, поэтому
`currentMeterADCState.mahDrawnState.mAhDrawn` не накапливался. Условие компиляции
`updateCurrentmAhDrawnState()` не учитывало `FC_SITL_VIRTUAL_CLOCK`.

B) `MAX CURRENT = 0A` после дизарма: `osdResetStats()` вызывается на каждом переходе
`DISARM -> ARM` (`osdProcessStats1`, `osd.c:1220-1225`). После T-212
force-disarm/respawn/re-arm в одном полёте статистика OSD обнулялась на внутреннем
повторном ARM; последний короткий участок не давал нового максимума (>1A или idle 0.3A).

## 2. Исправления

- `src/fc_sitl/patches/0006-battery-host-injection.patch`:
  - условие компиляции `updateCurrentmAhDrawnState()` расширено:
    `#if defined(USE_ADC) || defined(USE_VIRTUAL_CURRENT_METER) || defined(FC_SITL_VIRTUAL_CLOCK)`
    (строка 28 патча; в SITL `USE_ADC` снят, `USE_VIRTUAL_CURRENT_METER` задан в
    `common_pre.h`, дополнительный guard страхует SITL без `USE_ADC`);
  - в SITL-ветке `currentMeterADCRefresh()` (`FC_SITL_VIRTUAL_CLOCK`) добавлен вызов
    `updateCurrentmAhDrawnState(&currentMeterADCState.mahDrawnState,
    currentMeterADCState.amperageLatest, lastUpdateAt)`; `UNUSED(lastUpdateAt)` убран
    (строки 40-48 патча). Battery percentage/capacity/current meter продолжает получать
    `mAhDrawn` через штатный `currentMeterADCRead()`.
- `src/fc_sitl/patches/0042-host-hal-osd-stats-preserve.patch` (новый патч):
  - `osd.c` (`osdProcessStats1`): одноразовый флаг `osdStatsPreserveOnArm`;
    на переходе в ARM при установленном флаге `osdResetStats()` пропускается и флаг
    сбрасывается. Если OSD не успел увидеть промежуточный DISARM, флаг сбрасывается
    при следующем наблюдении ARM без перехода — ложного сохранения на новом полёте нет.
  - `osd.h`: приватный hook `void osdStatsPreserveForNextArm(void);` под
    `#ifdef FC_SITL_VIRTUAL_CLOCK`.
  - `fc_host.c` (`bf_host_force_disarm`): вызывает `osdStatsPreserveForNextArm()` под
    `#ifdef USE_OSD` при внутреннем force disarm (crash/respawn/restart), поэтому
    статистика (`max_current`, `armed_time`, `min_voltage` и связанные поля) переживает
    последующий re-arm в том же полёте. Штатный `DISARM` через AUX low и новый ARM
    вызывают `osdResetStats()` как раньше.
- `tests/unit/test_fc_sitl_bf_osd_bb.c`:
  - добавлены helper'ы чтения OSD VRAM (`frame_find_label`, `frame_stat_int`,
    `wait_stats_frame`), прогрев батареи >1 с (`arm_warmed`) и тесты:
    - `test_osd_stats_current_mah()` (строка 737): полёт 2 с на 5 А → STATS после
      дизарма, `MAX CURRENT == 5A`, `USED MAH > 0mAh`;
    - `test_osd_stats_force_disarm_preserve()` (строка 765):
      полёт 5 А → `fc_force_disarm` + `fc_on_respawn` → AUX low → re-arm → короткий
      участок 0.3 А → дизарм; `MAX CURRENT == 5A` (не 0), `USED MAH > 0mAh`;
    - `test_osd_stats_normal_disarm_resets()` (строка 810):
      полёт 5 А → штатный дизарм → новый ARM и полёт 2 А → штатный дизарм;
      `MAX CURRENT == 2A` (статистика сброшена).
  - тесты зарегистрированы в `main()` (строки 1277-1279).

## 3. Проверки (Windows x64 BF, clang-cl, `build/windows-clangcl`)

Чистая переподготовка BF и применение всего патч-сета (включая 0006 и 0042):

- `cmake --preset windows-clangcl -DBF_PREPARE_FORCE=ON` → PASS, все патчи применены
  (0001…0041, 0042), stamp записан; `fc_sitl_bf` пересобран (111 объектов).
- `cmake --build build/windows-clangcl --target mt_app test_fc_sitl_bf_osd_bb test_fc_sitl_bf_smoke test_fc_sitl_bf_msp test_fc_sitl_bf_osd_upload test_flight_control_e2e -j 4`
  → PASS (MT_WERROR=ON).

CTest (Windows x64, BF):

- `ctest --test-dir build/windows-clangcl --output-on-failure -R "^(fc_sitl_bf_osd_bb|fc_sitl_bf_smoke|fc_sitl_bf_msp|fc_sitl_bf_osd_upload|flight_control_e2e)$" -j 1`
  → 5/5 PASS (`flight_control_e2e` 1.93s, `fc_sitl_bf_smoke` 0.74s,
  `fc_sitl_bf_osd_bb` 0.70s `checks=264 fails=0`, `fc_sitl_bf_msp` 0.16s,
  `fc_sitl_bf_osd_upload` 0.23s).
- `ctest --test-dir build/windows-clangcl --output-on-failure -R "^(mt_app_smoke|mt_app_e2e|flight_log_e2e)$" -j 1`
  → 3/3 PASS (`mt_app_e2e` 131.25s, `mt_app_smoke` 8.39s, `flight_log_e2e` 36.60s).
- `ctest --test-dir build/windows-clangcl --output-on-failure -R "^(render_golden_test|flight_control_parity_fast|app_flight_log_unit|flight_log_compare_selftest)$" -j 1`
  → 4/4 PASS (`render_golden_test` 98.58s, `flight_control_parity_fast` 9.87s,
  `app_flight_log_unit` 0.17s, `flight_log_compare_selftest` 1.27s).

Гейты:

- `python scripts/check_deps.py --root . --modules modules.json` → OK (13 модулей,
  ациклический граф; предупреждения о путях `audio_synth`/`platform_fs` — штатные).
- `python scripts/check_flags.py --compile-commands build/windows-clangcl/compile_commands.json`
  → OK (143 детерминированных файла, clang-cl).
- `python scripts/check_symbols.py --build-dir build/windows-clangcl --platform windows`
  → OK (10 библиотек, 151485 инструкций).
- `python scripts/check_mojibake.py --root .` → OK (824 файла, бинарных пропущено 139).
- `git diff --check` → PASS (замечаний нет).

WASM (проверка совместимости патч-сета):

- `cmake --preset wasm-release -DBF_PREPARE_FORCE=ON` → PASS (все патчи применены).
- `cmake --build build/wasm-release --target test_fc_sitl_bf_osd_bb -j 4` → PASS.
- `ctest --test-dir build/wasm-release --output-on-failure -R "^fc_sitl_bf_osd_bb$"`
  → 1/1 PASS (1.20s).

## 4. Остатки и ограничения

- `osdUpdateStats()` в Betaflight использует `value = getAmperage() / 100;` —
  целочисленное усечение centiamps → амперы. На пиковых токах <1 А (например, idle 0.3 А)
  `MAX CURRENT` штатно покажет `0A`. Это поведение upstream Betaflight, не отдельный
  дефект SITL-патча; не менялось, чтобы не нарушать паритет OSD-формата/ADR-040.
  При желании продукта показывать округлённый или десятый ампер — отдельная задача/ADR.
- Проверка выполнена на Windows x64 (BF clang-cl) и WASM; Linux/ARM64 в этой сессии
  не собирались.
- `mt_app_e2e`/`flight_log_e2e` проходили на уже существующих сценариях; новых
  пользовательских логов/полётов не добавлялось.
