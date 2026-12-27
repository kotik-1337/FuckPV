# T-192 — powertrain (АКБ/моторы/ESC), OSD и диагностика логов

**Дата:** 2026-12-27  
**Задача:** T-192 («Этап 2 / powertrain, OSD и диагностика логов», запрос PO 2026-12-26)  
**Ветка:** `task/T-192-powertrain-osd-logs`, база `f339a71` (`task/T-160-long-autotests`)  
**Основание:** находки T-160 — `docs/acceptance/T-160-racing-logs-powertrain-analysis.md`,
`docs/acceptance/T-160-manual-logs-analysis.md`, матрица T-188.  
**Статус:** выполнено; публичные заголовки `include/mt_api/*`, golden-реплеи и профиль управления
ADR-040 не менялись.

## 1. Калибровка АКБ: `r0/r1/r2/r_harness` и RC-ветви

### Что было не так

Модель давала эффективное сопротивление АКБ (steady, 25 °C):
- 5 Racing (6S1P 1300 мА·ч 100C): `6·(2.2+1.2+1.4) + 1.2 = 30.0 мОм`;
- 7 Racing (6S1P 2200 мА·ч 100C): `6·(1.5+0.8+1.0) + 1.0 = 20.8 мОм`.

По T-160 это в 1,3–2 раза выше типичных реальных гоночных 6S LiPo: ~12–22 мОм для 1300 мА·ч и
~8–16 мОм для 2200 мА·ч; `research/03_powertrain_battery/battery_model.md` даёт R0 ячейки
1,5–3,0 мОм (свежая LiPo; 2–4 мОм/яч. 6S 1300) и `r_harness = 1,2–2,5 мОм` (XT60 0,3–0,5 мОм +
провод 12 AWG ~1,0 мОм). Завышенное R давало лишнюю просадку и приближало OSD low battery.

### Выбранные значения (только Racing-пресеты)

| Параметр (на ячейку/сборку) | 5 Racing было → стало | 7 Racing было → стало | Обоснование |
|---|---:|---:|---|
| `r0_ohm` | 2,2 → **1,5 мОм** | 1,5 → **1,2 мОм** | свежая 100C LiPo: R0 1,5–3,0 мОм/яч. (research §1); высокотоковая 2200 — нижняя граница |
| `r1_ohm` | 1,2 → **0,75 мОм** | 0,8 → **0,55 мОм** | сохранены доли быстрой ветви (τ1 = 0,5 с) |
| `r2_ohm` | 1,4 → **0,75 мОм** | 1,0 → **0,55 мОм** | сохранены доли медленной ветви (τ2 = 20 с) |
| `c1_f` | 416,667 → **666,6667 Ф** | 625 → **909,0909 Ф** | `C1 = τ1/R1` (τ1 = 0,5 с) |
| `c2_f` | 14285,714 → **26666,667 Ф** | 20000 → **36363,636 Ф** | `C2 = τ2/R2` (τ2 = 20 с) |
| `r_harness_ohm` | 1,2 (без изменений) | 1,0 → **1,2 мОм** | XT60 0,3–0,5 + 12 AWG ~1,0 мОм (research §5/§таблица harness) |
| **R пакета (steady, 25 °C)** | 30,0 → **19,2 мОм** | 20,8 → **15,0 мОм** | в диапазоне реальных 12–22 / 8–16 мОм (T-160) |
| **R мгновенное (R0+Rharness)** | 14,4 → **10,2 мОм** | 10,0 → **8,4 мОм** | просадка под импульсом без 20‑с ветви |

`pt_battery_desc_default()` и пресеты 3"/5 freestyle/7 longrange не менялись, чтобы не затронуть
golden-реплеи и не смешивать классы; калибровка относится к Racing-пресетам, на которые указывала
T-160. Проверка расчётом по модели (`pt_step`, 8 кГц, 6S, старт с висения, полный газ DShot 2047):

| Пресет | ibat 1 с | ibat 3 с | ibat 5 с (steady) | U/яч 5 с | мин. U/яч (переходный пик) |
|---|---:|---:|---:|---:|---:|
| 5 Racing (стало) | 141,2 А | 128,9 А | **122,2 А** (94C < 100C) | **3,75 В** | 3,677 В (0,01 с) |
| 7 Racing (стало) | 230,2 А | 208,4 А | **197,4 А** (89,7C < 100C) | **3,68 В** | 3,482 В (0,01 с, ~10 мс) |

## 2. Ток/ESC/винт 7 Racing

- Аналитическая оценка T-160 (281 А / 3,23 В/яч, ~70 А/мотор) считалась по идеальному `D=1` и
  R_total без динамики ESC/back-EMF/RC-ветвей и оказалась завышенной. Полная модель powertrain на
  откалиброванной АКБ даёт установившийся полный газ **~197–208 А суммарно (~49–52 А/мотор)**,
  что попадает в указанный T-160 реалистичный диапазон 180–240 А и ниже длительного лимита ESC 60 А.
- Кратковременно (первые ~1 с после сброса) ток достигает ~230 А (104,6C) — чуть выше
  `c_rate_max = 100C` (220 А), затем снижается ниже 220 А; это корректно помечается флагом
  длительной перегрузки (см. §3), а не «вечным» превышением.
- Винт 7×4×3 (`ct/cp`) и мотор 2807 1500KV (`r_phase = 0,04 Ом`) не менялись: расчётная тяга/ток
  согласуются с классом, а причина завышенных цифр T-160 — аналитическое приближение и завышенный
  IR АКБ, а не параметры винта/мотора.
- Аварийный клэмп модели `1,5·burst` (495 А для 7 Racing) на шаге полного газа даёт кратковременный
  (единицы–десятки мс) провал до ~3,48 В/яч; он фильтруется LPF напряжения Betaflight
  (`vbatDisplayLpfPeriod = 30`) и не является устойчивым low battery (steady > 3,5 В/яч, критический
  порог 3,3 В/яч не достигается). E2E-тест проверяет это на 7 Racing (см. §6).

## 3. `pt_battery_step`: `c_rate_max` и `c_rate_burst` раздельно

- Введён внутренний бит `PT_BAT_FLAG_OVERCONTINUOUS (1u << 4)` в `src/core/powertrain/pt_internal.h`
  (без изменения публичного `include/mt_api/core_powertrain.h`; бит зарезервирован в
  `pt_battery_out.flags` для будущего append-only ADR).
- `pt_battery_step`:
  - `OVERCONTINUOUS` — при `I > c_rate_max · Q_eff` (длительная перегрузка, строгое `>`);
  - `OVERCURRENT` (`PT_BAT_FLAG_OVERCURRENT`, публичный) — при `I > c_rate_burst · Q_eff`;
  - аварийный клэмп — `I <= 1,5 · c_rate_burst · Q_eff` (как раньше);
  - страховка: если в старом пресете `c_rate_max > c_rate_burst`, `i_cont` ограничивается burst.
- `pt_validate` (в `pt_world.c`): добавлена проверка `c_rate_burst >= c_rate_max` (равенство допустимо);
  все существующие пресеты условию удовлетворяют.
- Тесты (`test_core_powertrain.c`, M-BAT-18, V13): границы ровно 100C (130 А — без флагов),
  130,5 А (только `OVERCONTINUOUS`), ровно 150C (195 А — без `OVERCURRENT`), 195,5 А (оба флага),
  400 А (клэмп 292,5 А + `OVERCURRENT`), `burst == max` (флаг при >max), валидация `burst < max`.
  Итог: `test_core_powertrain` — 132 проверки / 0 падений.

## 4. Пороги OSD 3,5/3,3 В/яч и cutoff модели 3,0 В/яч

- Betaflight 4.5.1 (`third_party/betaflight/src/main/sensors/battery.c:109–110`, `battery.h:35,50–51`):
  `vbatwarningcellvoltage = 350` (3,50 В/яч), `vbatmincellvoltage = 330` (3,30 В/яч).
- Модель АКБ: `v_cutoff_cell = 3,00 В/яч` (жёсткая отсечка тока), `v_min_cell = 2,50 В/яч`.
- **Согласованная иерархия (зафиксирована в коде и отчёте):**
  `WARN 3,50 > CRIT 3,30 > CUTOFF 3,00 > MIN 2,50 В/яч`. WARN/CRIT — advisory-предупреждения
  OSD (как в BF), CUTOFF — аварийное прекращение разряда в модели; противоречия нет.
- Cleanroom OSD (`fc_cleanroom.c`, `fc_osd_render`) теперь показывает в строке батареи
  ` LOW` при `U/яч < 3,50 В` и ` CRIT` при `U/яч < 3,30 В` (внутри safe area, при `22,2 В / 6S`
  строка не меняется — существующие OSD/UI тесты и golden не затронуты). Тест
  `test_fc_sitl.c::test_osd_battery_thresholds` проверяет границы 3,50 / 3,49 / 3,30 / 3,29 В/яч.
- **7 Racing «low battery сразу на полной батарее при полном газе»:** после калибровки IR
  установившееся напряжение на полном газу > 3,5 В/яч (steady 3,68–3,71 В/яч), устойчивого
  предупреждения нет; остаётся только кратковременный (~10 мс) провал на фронте полного газа,
  который фильтруется LPF напряжения BF и объяснён аварийным клэмпом тока (см. §2).

## 5. `flight.csv` / `meta.json`: `vbat`, `ibat`, `cell_v_min`, `soc`

- `APP_FLIGHT_LOG_COLUMNS` дополнены колонками `vbat,ibat,cell_v_min,soc` (после `dshot3`);
  `app_flight_log_row` — полями `vbat/ibat/cell_v_min/soc`; формат — additive, `format_version`
  оставлена 1 (существующие читатели по заголовку/по имени колонки работают и для старых, и для
  новых логов).
- `app_flight_log_fill_row` (`mt_app.c`) заполняет: `vbat = st.vbat_v`, `ibat = st.ibat_a`,
  `cell_v_min = st.vbat_v / cells_series`, `soc = st.soc`.
- `meta.json`: добавлены сводные поля `"vbat"`, `"ibat"`, `"cell_v_min"`, `"soc"` (последнее
  значение / минимум ячейки за полёт; `null`, если строк не было) и единицы в `units`; `columns`
  обновляется автоматически.
- `scripts/compare_flight_log_bb.py` принимает и новый (24 колонки), и старый (20 колонок) заголовок —
  старые логи T-160 сравнивать не сломано. Скрипты `analyze_*.py` читают колонки по имени и лишние
  колонки игнорируют; чужие незакоммиченные `analyze_manual_logs.py`/`analyze_racing_logs.py` не
  изменялись и не коммитились.
- Тесты: `test_app_flight_log.c` (значения строки + meta + units), `test_flight_log_compare.py`
  (новая фикстура CSV), `test_flight_log_e2e.py` (диапазоны/монотонность SoC/связь `cell_v_min =
  vbat/6`/meta-поля, детерминизм повторного прогона).

## 6. Сброс `crash_count`/`respawn_count` на новый полёт

- `mt_app.c::app_flight_log_on_tick`: на rising edge ARM (`armed_now && !flog_arm_prev`) счётчики
  `crash_count` и `respawn_count` обнуляются (общий код для cleanroom и Betaflight), поэтому события
  `event=crash count=N` / `event=respawn count=N` нумеруются с 1 в каждом полёте ARM→DISARM.
- Добавлен детерминированный сценарий `flight-log-cycle-crash` (два полёта в одном процессе: ARM,
  импульс газа на ~3 с, падение/крэш/автореспавн, DISARM; затем второй полёт).
- E2E `test_flight_log_e2e.py` (п. 11b): проверяет два сохранённых полёта, в каждом CSV есть
  `event=crash count=1` и `event=respawn count=1`, в stdout `CRASH count=1` ×2 и `RESPAWN count=1` ×2,
  нет `count=2`; `FLIGHT_LOG_END reason=disarm saved=1` ×2.

## 7. Проверки (команды и результаты)

Сборки и тесты (Windows, clang-cl, Debug; cleanroom и betaflight):

```powershell
cmake --build build\windows-clangcl-cleanroom --config Debug --target test_core_powertrain test_app_flight_log test_fc_sitl test_presets mt_app
cmake --build build\windows-clangcl --config Debug --target test_core_powertrain test_app_flight_log test_fc_sitl test_presets mt_app

### cleanroom
.\build\windows-clangcl-cleanroom\test_core_powertrain.exe   # checks=132 fails=0
.\build\windows-clangcl-cleanroom\test_app_flight_log.exe    # PASS (6110 проверок, 0 падений)
.\build\windows-clangcl-cleanroom\test_fc_sitl.exe           # checks=379 fails=0
.\build\windows-clangcl-cleanroom\test_presets.exe           # checks=239 fails=0
ctest --test-dir build\windows-clangcl-cleanroom -R "core_powertrain_unit|fc_sitl_unit|app_flight_log|preset|flight_log_compare_selftest|flight_log_e2e" --output-on-failure
# 6/6 passed (flight_log_e2e: PASS cleanroom, 9088 проверок)
ctest --test-dir build\windows-clangcl-cleanroom -R "det_hover_fc|replay_v1_v2|fc_parity|fc_sitl_unit|mt_app_smoke" --output-on-failure
# 5/5 passed (det_hover_fc PASS; golden не менялись)

### betaflight
.\build\windows-clangcl\test_core_powertrain.exe             # checks=132 fails=0
.\build\windows-clangcl\test_app_flight_log.exe              # PASS (6110 проверок, 0 падений)
.\build\windows-clangcl\test_fc_sitl.exe                     # stub: checks=4 fails=0
.\build\windows-clangcl\test_presets.exe                     # checks=239 fails=0
ctest --test-dir build\windows-clangcl -R "flight_log_e2e|flight_log_compare_selftest" --output-on-failure
# 2/2 passed (flight_log_e2e: PASS betaflight)
ctest --test-dir build\windows-clangcl -R "det_hover_bf|fc_sitl_bf_osd_bb|fc_parity|mt_app_smoke" --output-on-failure
# 4/4 passed (det_hover_bf PASS; fc_sitl_bf_osd_bb PASS)

# Статические гейты
python scripts\check_deps.py                                 # OK (14 модулей)
python scripts\check_flags.py --compile-commands build\windows-clangcl-cleanroom\compile_commands.json  # OK (32 файла)
python scripts\check_symbols.py --build-dir build\windows-clangcl-cleanroom --platform windows  # OK (9 библиотек, 77801 инструкций)
python scripts\check_mojibake.py                             # OK (777 файлов)
python -m py_compile scripts\compare_flight_log_bb.py tests\tooling\test_flight_log_e2e.py tests\tooling\test_flight_log_compare.py
git diff --check -- <файлы T-192>                            # чисто
```

E2E 7 Racing (в `flight_log_e2e`, `--start-flight --input synthetic --throttle-us 2000 --preset
presets/drone_7_racing.json`): steady `ibat` в диапазоне 120–260 А, steady `cell_v_min > 3,50 В/яч`,
минимум за весь полёт `> 3,30 В/яч` — **PASS** на cleanroom и betaflight.

## 8. Границы и остатки

- `docs/STATUS.md` и `docs/ORCHESTRATOR_LOG.md` не изменялись (обновляет оркестратор); пользовательские
  файлы (`input_profile_custom.json`, `settings_*.json`, чужие `scripts/analyze_*.py`,
  `docs/acceptance/T-160-*`) не коммитились.
- ADR-040 и матрица T-188 не требуют изменений: профиль управления, публичный ABI и golden не
  затронуты; для публичного экспонирования флага `OVERCONTINUOUS` потребуется отдельный append-only
  ADR (сейчас бит внутренний, `pt_internal.h`).
- Вне рамок T-192: события `crash`/`respawn` в первые < 3 с полёта (до материализации сессии лога)
  по-прежнему не буферизуются в CSV (проверка T-192 выполняет крэш после 3 с); калибровка
  не-Racing пресетов и стендовая проверка IR — после MVP/отдельной задачей.
