# T-203 (F-3): ложная просадка `cell_v_min=2.865 В/яч` в CR 7 Racing `023804`

Дата: 2026-12-27. Ветка: `fix/T-203-cell-vmin-cutoff` (от `main` 8e7e0e0).

## 1. Диагноз

### 1.1. Разбор эпизода в ручном CR-логе `023804`

Лог: `output/build/261227-090551-main/windows-x64/cleanroom/output/logs/20261227-023804`
(`drone_7_racing.json`, уровень `bando`, 82 224 мс, 82 225 строк, 1 крэш/1 respawn на 23.9 с).

- Ниже 3.0 В/яч: **9062 сэмпла**, t = **66 550…78 707 мс**; **все 9062 строки имеют `ibat=0.00`**.
- Минимум: t=78 636 мс, `cell_v_min=2.865 В/яч` (`vbat=17.19 В`, `soc=0.020`),
  при этом `ibat=0.00 А`, `rc_t≈1997 мкс`, моторы `m0..m3≈0.985..1.000`
  (`dshot≈2010..2047`).
- Строк с `ibat=0` всего 9111 (первая — 66 482 мс, последняя — 78 707 мс);
  **64 серии** `ibat=0`, максимальная — 3206 мс.
- `soc` за полёт снизился с 1.000 до 0.014: за 82 с при среднем токе ~110–130 А
  батарея 6S 2200 мА·ч действительно разряжена (физический предел), это не ошибка лога.

### 1.2. Причины (модель АКБ/cutoff/шина)

1. **Напряжение считалось по до-отсечному току при нулевом фактическом токе.**
   В `pt_battery_step()` `v_terminal_v`/`cell_v_min`/`p_w` вычислялись с запрошенным
   током `i` (`v_term = ocv - i*(r0+r_harness) - v_rc`), затем при отсечке
   `i_eff=0`, `out->i_a=0`, но `out->v_terminal_v = v_term` оставался «загруженным».
   Поэтому при `ibat=0` лог/OSD показывали 2.865 В/яч вместо напряжения покоя
   `OCV - v_rc` (~3.15 В/яч в этом эпизоде). Это и есть ложная глубокая просадка.
2. **Отсечка без 50 мс фильтра и гистерезиса**, предусмотренных
   `research/03_powertrain_battery/battery_model.md §10`
   (`V_cell < v_cutoff_cell` 50 мс → CUTOFF; восстановление
   `V_cell > cutoff+0.2 В` 1 с). В результате отсечка дребезжала (64 серии),
   продолжала медленно расходовать SoC и не была «жёсткой».
3. **Шина не обесточивалась при отсечке.** `pt_world` продолжал подавать на ESC/моторы
   напряжение от батареи, которая уже не отдавала ток (`ibat=0`, моторы ~1.0,
   тяга без энергии АКБ). Это нарушало баланс энергии и объясняло «моторы ~1.0
   при ibat=0».

Пороги OSD (3.5/3.3 В/яч) и модели (cutoff 3.0, v_min 2.5 В/яч, иерархия T-192)
не менялись — исправлен расчёт и логика отсечки, а не пороги.

## 2. Исправление

Production-код (BF и CR используют общий `core_powertrain`/`core_physics`):

- `include/mt_api/core_powertrain.h`, ADR-044 (`docs/adr/ADR-044-battery-cutoff-state.md`):
  append-only поля в конец `pt_battery`: `cutoff_active`, `_pad_cut[3]`,
  `cutoff_timer_s`, `cutoff_recover_s`. Сигнатуры, `PT_API_VERSION` и раскладки
  остальных структур не менялись.
- `src/core/powertrain/pt_battery.c`:
  - отсечка по `v_cutoff_cell`: 50 мс подряд ниже порога (по напряжению под
    запрошенной нагрузкой); `V_cell < v_min_cell` — мгновенно;
  - удержание отсечки и восстановление только после `V_cell(покой) >
    v_cutoff_cell + 0.2 В` в течение 1 с;
  - `v_terminal_v`, `cell_v_min`, `p_w` считаются по фактическому току `i_eff`
    (0 при отсечке), поэтому `vbat/cell_v_min` согласованы с `ibat`;
  - `pt_battery_reset()` сбрасывает состояние отсечки; `pt_respawn_reset()` T-202
    сохраняет его вместе с остальным состоянием АКБ.
- `src/core/powertrain/pt_world.c`:
  - при активной отсечке внутренняя шина ESC/моторов (`w->v_bus_v`) = 0 →
    ESC brownout, моторы не создают тягу без энергии; `pt_out.vbat_v` остаётся
    напряжением покоя батареи из `pt_battery_out`.

Golden-реплеи без отсечки не затронуты; формат `flight.csv` и `meta.json` не менялись.

## 3. Тесты

- `tests/unit/test_core_powertrain.c`:
  - `M-BAT-15` обновлён под 50 мс фильтр (нет отсечки раньше 49 мс; на событии
    отсечки `i_a=0`, `v_terminal_v = v_ocv_v - v_rc_v`, `cell_v_min` — покой);
  - новый `test_battery_cutoff_t203()`: 7 Racing АКБ (T-192 IR), SoC 3 %,
    остаточные RC-ветви 0.25+0.25 В, запрос 120 А — воспроизведение условий 023804:
    проверяются 50 мс debounce, отсутствие `cell_v_min < 3.0` при `ibat=0`,
    `vbat = OCV - Vrc`, `p_w=0`, удержание отсечки 5 с без дребезга и без
    расхода SoC (SoC заморожен), отсутствие значения ~2.865 В/яч при `ibat=0`;
    мгновенная отсечка по `v_min`; гистерезис восстановления 0.9 с → удержание,
    >1 с → снятие; при отсечке в `pt_world` ESC brownout и тяга ~0.
- `tests/tooling/test_flight_log_e2e.py`, п. 2d: детерминированный длинный полёт
  7 Racing (полный газ, 2400 кадров, ~39 с) в обеих сборках: при `ibat<=0.01`
  нет `cell_v_min < 3.0`, `vbat > 18 В` (напряжение покоя), `cell_v_min=vbat/6`,
  SoC не растёт, есть cutoff-строки с моторами >0.5.
- Существующие тесты OSD-порогов (`test_fc_sitl.c::test_osd_battery_thresholds`)
  и e2e-пороги T-192 проходят без изменения допусков.

## 4. Прогоны и результаты

Сборка (Windows, clang-cl, incremental полная пересборка затронутых целей):

```powershell
cmake --build build\windows-clangcl-cleanroom --parallel 6
cmake --build build\windows-clangcl --parallel 6
```

| Проверка | Команда | Результат |
|---|---|---|
| unit powertrain CR | `build\windows-clangcl-cleanroom\test_core_powertrain.exe` | `checks=177 fails=0`, ALL TESTS PASSED |
| unit powertrain BF | `build\windows-clangcl\test_core_powertrain.exe` | `checks=177 fails=0`, ALL TESTS PASSED |
| ctest CR (релевантный набор) | `ctest --test-dir build\windows-clangcl-cleanroom -R "^(core_powertrain_unit|core_physics_unit|core_physics_refs|fc_sitl_unit|fc_parity_unit|flight_control_parity_fast|flight_control_parity|flight_control_parity_compare_selftest|headers_compile|app_flight_log_unit|app_flight_replay_unit|flight_log_compare_selftest|preset_loader|flight_log_e2e|flight_replay_e2e)$" --output-on-failure` | 15/15 passed (`flight_log_e2e` 17.22 с, `flight_replay_e2e` 3.76 с) |
| ctest BF (релевантный набор) | та же команда для `build\windows-clangcl` (без `flight_replay_e2e`) | 14/14 passed (`flight_log_e2e` 21.07 с) |
| e2e логов CR | `python tests\tooling\test_flight_log_e2e.py --app build\windows-clangcl-cleanroom\mt_app.exe --workdir <tmp> --fc-backend cleanroom --compare-script scripts\compare_flight_log_bb.py` | PASS (cleanroom, 9124 проверки) |
| e2e логов BF | та же команда с `build\windows-clangcl\mt_app.exe` и `--fc-backend betaflight` | PASS (betaflight, 9167 проверок) |
| parity comparator fast | `python tests\tooling\compare_flight_parity.py --fast --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe` | `cases=33 checks_passed=426 n/a=0 LevelA_fails=0 LevelB_fails=0` |
| parity comparator full | та же команда без `--fast` | `cases=95 checks_passed=1224 n/a=0 LevelA_fails=0 LevelB_fails=0` |
| check_deps | `python scripts\check_deps.py` | OK (14 модулей, граф ацикличен; WARN о путях-заглушках audio_synth/platform_fs штатные) |
| check_flags | `python scripts\check_flags.py --compile-commands build\windows-clangcl-cleanroom\compile_commands.json` | OK (32 файла, clang-cl: 32) |
| check_symbols | `python scripts\check_symbols.py --build-dir build\windows-clangcl-cleanroom --platform windows` | OK (9 библиотек, 78157 инструкций, 30 объектов) |
| check_mojibake | `python scripts\check_mojibake.py` | OK (797 файлов, бинарных пропущено: 140) |
| py_compile | `python -m py_compile tests\tooling\test_flight_log_e2e.py` | OK |
| diff check | `git diff --check` | чисто |

Фиксирующие длинные прогоны 7 Racing (полный газ, `--frames 2400`):

| Backend | Строк | Cutoff-строк (`ibat=0`, моторы>0.5) | Первая отсечка | `cell_v_min` на отсечке | Строк `cell<3.0` при `ibat=0` | Строк `cell<3.0` с током | Мин. `cell_v_min` (под нагрузкой) |
|---|---:|---:|---:|---:|---:|---:|---:|
| cleanroom | 39 217 | 2 893 | 36 156 мс | 3.232 В/яч | **0** | 152 | 2.873 В/яч |
| betaflight | 39 211 | 3 163 | 33 582 мс | 3.277 В/яч | **0** | 173 | 2.859 В/яч |

На отсечке `ibat=0`, напряжение покоя > cutoff; просадки ниже 3.0 при нулевом токе нет.

## 5. Остаточные риски / что не закрыто

- Сам ручной лог `023804` не перезаписывался (требует ручного полёта); условия
  воспроизведены детерминированным unit-тестом и длинным e2e-полётом.
- Гистерезис восстановления по research §10 (`V_cell > cutoff+0.2 В` 1 с) при
  остановленной нагрузке даёт повторные попытки включения примерно раз в 1 с, пока
  напряжение покоя выше 3.2 В/яч; во время каждой попытки 50 мс фильтра напряжение
  под нагрузкой может кратковременно опускаться ниже 3.0 В/яч (это реальная
  нагрузочная просадка с `ibat>0`, а не ложная при `ibat=0`). После опускания
  напряжения покоя ниже 3.2 В/яч отсечка держится постоянно.
- При отсечке ESC получает brownout и моторы останавливаются (осознанное
  исправление баланса энергии); полёты без отсечки (golden, parity, e2e 320 кадров)
  не меняются. Если PO потребует иное поведение «пустой батареи» (например,
  удержание тяги/иной failsafe), это отдельное продуктовое решение.
- `ADR-044` (append-only поля `pt_battery`) ожидает ревью оркестратора.
- F-3 закрывает именно ложную просадку `cell_v_min` при `ibat=0`; хаотическое
  расхождение траекторий CR↔BF (F-1/T-201) и прочие остатки T-194 остаются вне рамок.
