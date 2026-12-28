# T-216 — OSD STATS не гаснет от движения стиков в SITL (Betaflight host-HAL)

Дата: 2026-12-28
Ветка: `task/T-216-osd-stats-stick-dismiss` (база: `main` `06e1bd6`)
Область: `src/fc_sitl/patches/`, `tests/unit/test_fc_sitl_bf_osd_bb.c`.
Публичный API `include/mt_api/` не изменялся. `research/`, `docs/STATUS.md`,
`docs/ORCHESTRATOR_LOG.md`, пользовательские JSON и `output/build/261228-*` не затрагивались.

## 1. Причина

В upstream Betaflight 4.5.1 `osd.c::osdProcessStats2()` (после патча 0042 — строки
1313–1326) при активном `resumeRefreshAt` вызывается проверка:

```c
if (!ARMING_FLAG(ARMED) &&
    (IS_HI(THROTTLE) || IS_HI(PITCH) || IS_RC_MODE_ACTIVE(BOXFLIPOVERAFTERCRASH))) {
    resumeRefreshAt = currentTimeUs;
}
```

При отклонённых/движущихся стиках throttle или pitch (а также активном CRASH FLIP)
она устанавливает `resumeRefreshAt = currentTimeUs`; на следующем OSD-кадре
`osdProcessStats2()` попадает в ветку `else`, очищает экран, сбрасывает
`resumeRefreshAt = 0`, `osdStatsEnabled = false` и `stats.armed_time = 0`.
После force-disarm (crash/respawn/restart, T-212) disarm при движущихся стиках
становится видимым, поэтому экран STATS мгновенно гаснет. Патчи 0039/0040/0042 это
поведение не меняли.

## 2. Изменения

- Новый патч `src/fc_sitl/patches/0043-host-hal-osd-stats-no-stick-dismiss.patch`:
  в `src/main/osd/osd.c::osdProcessStats2()` блок закрытия STATS по
  `IS_HI(THROTTLE)` / `IS_HI(PITCH)` / `BOXFLIPOVERAFTERCRASH` обёрнут в
  `#ifndef FC_SITL_VIRTUAL_CLOCK`. В SITL (`FC_SITL_VIRTUAL_CLOCK`) проверка не
  выполняется, экран STATS остаётся видимым до 60-секундного таймаута
  `resumeRefreshAt` или следующего ARM. Ветка таймаута
  (`displayClearScreen`, `resumeRefreshAt = 0`, `osdStatsEnabled = false`,
  `stats.armed_time = 0`), логика T-215 `osdStatsPreserveOnArm`, `displayIsGrabbed`,
  `BOXOSD` и поведение non-SITL Betaflight не изменены.
- `tests/unit/test_fc_sitl_bf_osd_bb.c`:
  - helper'ы `stats_visible_now()` (строка 278) и
    `step_stats_sticks_moving()` (строка 288): серия блоков по 0.1 с (800 тиков)
    с поочерёдным отклонением throttle/pitch 1000/2000 мкс при AUX low
    (disarmed), подсчёт видимых блоков и смен `osd_seq`;
  - `test_osd_stats_sticks_do_not_dismiss()` (строка 894): после штатного
    дизарма 3 с движущихся стиков — STATS видим во всех 30 блоках, значения
    `MAX CURRENT == 5A` и `USED MAH > 0mAh` сохраняются; затем 60-секундный
    таймаут скрывает STATS, а новый ARM сбрасывает статистику (`MAX CURRENT == 2A`);
  - `test_osd_stats_stick_dismiss_force_disarm()` (строка 961): сценарий
    полёт → `fc_force_disarm` → `fc_on_respawn` → AUX low → re-arm → короткий
    полёт → дизарм; после дизарма 3 с движущихся стиков — STATS остаётся видимым,
    `MAX CURRENT == 5A` и `USED MAH > 0mAh` сохранены; новый ARM после штатного
    дизарма сбрасывает статистику (`MAX CURRENT == 2A`);
  - оба теста зарегистрированы в `main()` (строки 1467–1468). Существующие
    `test_osd_stats_current_mah`, `test_osd_stats_force_disarm_preserve` и
    `test_osd_stats_normal_disarm_resets` не изменялись и проходят.

## 3. Проверки (Windows x64 BF, clang-cl, `build/windows-clangcl`)

Чистая применимость патч-сета и пересборка BF:

- Копия `third_party/betaflight` во временный каталог +
  `python scripts/betaflight_patchset.py --src-dir <tmp>/bf-check-t216 --patch-dir src/fc_sitl/patches`
  → PASS, применены все патчи `0001…0043` включительно.
- `cmake --preset windows-clangcl -DBF_PREPARE_FORCE=ON` → PASS: `bf-src`
  пересоздан, применены `0001…0043`, stamp записан.
- `cmake --build build/windows-clangcl --target mt_app test_fc_sitl_bf_osd_bb test_fc_sitl_bf_smoke test_fc_sitl_bf_msp test_fc_sitl_bf_osd_upload test_flight_control_e2e -j 4`
  → PASS (`fc_sitl_bf` пересобран, 110 объектов; `mt_app.exe` и тесты собраны,
  `MT_WERROR=ON`).

CTest (Windows x64, BF):

- `ctest --test-dir build/windows-clangcl --output-on-failure -R "^(fc_sitl_bf_osd_bb|fc_sitl_bf_smoke|fc_sitl_bf_msp|fc_sitl_bf_osd_upload|flight_control_e2e)$" -j 1`
  → 5/5 PASS (`fc_sitl_bf_osd_bb` 1.39 s, `fc_sitl_bf_smoke` 0.76 s,
  `fc_sitl_bf_msp` 0.16 s, `fc_sitl_bf_osd_upload` 0.22 s,
  `flight_control_e2e` 1.93 s).
- Прямой запуск `build\windows-clangcl\test_fc_sitl_bf_osd_bb.exe` →
  `checks=293 fails=0`, `ALL TESTS PASSED`.
- `ctest --test-dir build/windows-clangcl --output-on-failure -R "^(mt_app_smoke|mt_app_e2e|flight_log_e2e|det_hover_bf)$" -j 1`
  → 4/4 PASS (`mt_app_e2e` 134.88 s, `mt_app_smoke` 8.42 s,
  `flight_log_e2e` 36.50 s, `det_hover_bf` 1.81 s).

Гейты:

- `python scripts/check_deps.py --root . --modules modules.json` → OK (13 модулей,
  ациклический граф; штатные предупреждения о путях `audio_synth`/`platform_fs`).
- `python scripts/check_flags.py --compile-commands build/windows-clangcl/compile_commands.json`
  → OK (143 детерминированных файла, clang-cl).
- `python scripts/check_symbols.py --build-dir build/windows-clangcl --platform windows`
  → OK (10 библиотек, 151461 инструкция).
- `python scripts/check_mojibake.py --root .` → OK (826 файлов, бинарных
  пропущено 139).
- `git diff --check` → PASS.

Golden-файлы не изменялись (в диффе только патч, тест и этот отчёт);
`det_hover_bf` проходит без перегенерации.

## 4. Ограничения

- Проверка выполнена только на Windows x64 BF (`windows-clangcl`); Linux, ARM64 и
  WASM в этой сессии не пересобирались.
- Проверка `BOXFLIPOVERAFTERCRASH` отдельным тестом не выполнялась: в дефолтной
  SITL-конфигурации этот режим не включён; тот же `#ifndef FC_SITL_VIRTUAL_CLOCK`
  отключает и его закрытие STATS в SITL, non-SITL поведение сохранено.
- 60-секундный таймаут проверяется ускоренным simulated-time прогоном (примерно
  488 000 тиков при 8 кГц), а не реальным временем.
- В обычном Betaflight (non-SITL) «dismiss stats by sticks» сохранён без изменений.

## Refs

T-216; T-215; T-212; ADR-040 (golden не менялись); PR #243.
