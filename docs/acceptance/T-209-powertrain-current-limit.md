# T-209 — согласование токового предела powertrain и энергетический конверт

**Дата:** 2026-12-27  
**Задача:** T-209 (P0/P1 из `docs/acceptance/T-196-flight-acceptance.md`) — согласовать
токовый предел АКБ/шины/моторов/ESC, убрать скрытые плоские плато 1.5·burst и
обеспечить конверт 7 Longrange.  
**Ветка:** `task/T-209-powertrain-current-limit`, база `main` (`834b1a2`, T-207 слит).  
**Статус:** выполнено; публичный ABI `include/mt_api/` и ADR не менялись, golden-реплеи
и профиль управления ADR-040 не менялись (`det_*` PASS).

## 1. Проблема и источник

- `pt_battery.c` обрезал только отчётный ток АКБ до `1.5·c_rate_burst·cap`
  (89.78 А у 7LR, 292.5 А у 5 Racing, 495 А у 7 Racing), тогда как моторы/ESC в
  том же тике считались по невозмущённой шине. Итог: `sum(current_a) + idle ≠ ibat`,
  скрытые плато, рассогласованные потери/нагрев/SoC.
- Ограничения тока ESC (60 А на ESC в описаниях 5/7 Racing) в модели не было.
- 7LR (6S1P P45B 4.5 А·ч, 10C/13.3C = 45/59.85 А) длительно работал на клэмпе 89.78 А.

## 2. Реализация

Публичный ABI не расширялся.

- **`src/core/powertrain/pt_internal.h:64-65`** — приватные параметры конверта:
  `PT_ESC_CURRENT_LIMIT_A = 60.0f`, `PT_BAT_BURST_WINDOW_S = 3.0f`,
  `PT_BAT_RECOVER_DIV = 4.0f`; структура диагностики `pt_world_diag` (`:71-82`)
  и приватные объявления (`:90-98`).
- **`src/core/powertrain/pt_motor.c:28`** — `pt_motor_predict_current()`: та же
  формула и порядок операций, что в `pt_motor_step()`, для согласованного
  предсказания тока мотора.
- **`src/core/powertrain/pt_battery.c:134`** — `pt_battery_q_eff()` вынесена из
  `static` для расчёта пределов `c_rate·Q_eff` в `pt_world` (поведение АКБ не
  изменено; внутренний аварийный клэмп `pt_battery_step` сохранён для прямых
  вызовов/тестов M-BAT-18, но в `pt_world` фактический ток до него не доходит).
- **`src/core/powertrain/pt_world.c:562-621`** — расчёт предельного режима:
  - `w_pred_ibus()` — ток шины мотора по предсказанию;
  - `w_esc_cap_drive()` — максимальная скважность (в т.ч. реверс), при которой
    ток ESC не превышает 60 А (квадратичное решение `A·D²+B·D=I`);
  - `w_limit_load()` — суммарный ток моторов при общем масштабе скважности `alpha`
    и индивидуальных пределах ESC.
- **`src/core/powertrain/pt_world.c:742-820`** — `pt_step`:
  1. считается `ibat_req` (запрошенный ток АКБ без ограничений) на естественной шине;
  2. если `ibat_req > limit_АКБ` и/или ток ESC > 60 А:
     - только ESC-предел: узел шины решается бисекцией по Тевенину с
       индивидуальными ограничениями ESC;
     - предел АКБ: `v_bus = v_src − r_s·i_limit` (шина по Тевенину для
       `i_limit`), общая скважность подбирается под `i_limit`; индивидуальные
       пределы ESC применяются как верхняя граница;
  3. без срабатывания лимитов расчёт бит-в-бит прежний;
  4. фактические токи моторов (`drive_eff`) дают `i_bat = idle + Σibus`; в
     `pt_battery_step` передаётся фактический ток, поэтому `ibat` в логе,
     `SoC`, потери ESC/моторов, нагрев и `pt_out.current_a[]` согласованы:
     `ibat ≈ idle + Σcurrent_a[]`.
- **`src/core/powertrain/pt_world.c:895-920`** — burst-бюджет АКБ:
  предел линейно снижается от `c_rate_burst·Q` к `c_rate_max·Q` по
  нормированному времени перегрузки (`PT_BAT_BURST_WINDOW_S = 3 с`); после
  сброса тока бюджет восстанавливается медленнее в `PT_BAT_RECOVER_DIV = 4` раза.
  Для 7LR: 59.85 → 45.0 А; для 5/7 Racing burst > предела ESC, поэтому фактическим
  ограничением на полном газе выступает явный ESC-предел 60 А/мотор.
- **Диагностика (без ABI/CSV/meta):** приватные поля `pt_world` (`pt_world.c:26-35`),
  `pt_world_get_diag()` (`:499`), `pt_world_get_diag_raw()` (`:515`), мост
  `cp_world_get_powertrain_diag()` (`src/core/physics/cp_world_battery.h:30-48`,
  `src/core/physics/cp_world.c:306-327`), лог-строка приложения
  `mt_app: POWERTRAIN_LIMIT ibat_req_max=... bat_limit=... bat_limit_ticks=...
  bat_limit_time=... burst_used=... esc_limit=60.00 esc_limit_ticks=...
  esc_limit_time=... esc_current_max=...` (`src/app/mt_app.c`, конец
  `app_flight_log_end_active`). `pt_hash` не расширялся (как состояние отсечки T-203);
  поля `pt_out`, формат `flight.csv`/`meta.json` не менялись.

### 2.1. Пресеты и ESC

- `presets/drone_7_longrange.json` менять не потребовалось: в нём уже
  `c_rate_max=10C`, `c_rate_burst=13.3C`, `cap=4.5 А·ч` (45/59.85 А); конверт
  обеспечен моделью.
- 5/7 Racing: в описаниях пресетов указан 4-в-1 ESC 60 А; модель ограничивает
  60 А на каждый ESC (240 А на квад). Для 3" cinewhoop / 5" freestyle / 7LR
  порог 60 А/ESC выше фактических токов и на устойчивые режимы не влияет.
- Пресеты и golden не изменялись.

### 2.2. Сценарий e2e крэша

`src/app/mt_app.c` (сценарии `flight-log-cycle-crash`/`flight-log-early-crash`):
короткий импульс полного газа 75 мс при новом согласованном пределе не набирал
`crash_energy_j`; импульс скорректирован на 100 мс, начало для cycle-crash — 2.75 с
(крэш/респавн остаются после материализации лога ≥3 с). Тестовый сценарий не
обходит лимиты powertrain.

## 3. Замеры до/после (полный газ, статический стенд 5 с; `tests/unit/test_powertrain_current_limit.c`)

| Пресет | До: max ibat / max Σмоторов / tail, А | После: max ibat / max Σмоторов / tail, А | Ограничения после |
|---|---:|---:|---|
| 3" cinewhoop | 185.77 / 185.47 / 56.91 | **127.49** / 127.19 / 56.93 | burst 127.5 А (336 тиков) |
| 5" freestyle | 292.50 / 438.14 / 119.13 | **194.99** / 194.69 / 119.31 | burst 195 А (679 тиков) |
| 5" Racing | 292.50 / 535.81 / 143.07 | **194.99** / 194.69 / 141.03 | burst 195 А; ESC 60 А не достигнут (max motor 48.67) |
| 7" Longrange | 89.78 / 315.00 / 89.78 | **59.85** / 59.55 / **45.00** | burst 59.85 А → 45 А за 3 с; 47 915 тиков, 5.99 с |
| 7" Racing | 495.00 / 814.30 / 232.86 | **240.30** / 240.00 / 240.17 | ESC 4×60 А (38 797 тиков, 4.85 с), max motor 60.00 |

7LR по времени (до: 89.78 А плато): после — 0.1 с 59.41 А, 0.5 с 57.43 А,
1 с 54.95 А, 2 с 50.00 А, 3 с 45.05 А, 5 с 45.00 А; `ibat_req_max=234.1 А`;
`max_ibat=59.85` (burst ≤60), длительный 45.0 А; отказа от 89.78 А нет.
`sum(current_a)+idle == ibat` проверяется каждый тик (расхождение <0.05 А).

Headless e2e (320 кадров, полный газ; `flight_log_e2e`):
- 5 Racing: max 194.98 А, steady mean 116.81 А (T-192 ориентир ~122 А),
  tail 114.95 А, min cell 3.708 В;
- 7 Longrange: max 59.85 А, steady/tail 45.00 А, min cell 3.596 В (sel 3.646 В);
- 7 Racing: max 240.30 А, steady mean 181.61 А (T-192 диапазон 120–260 А),
  min cell 3.653 В;
- 3" cinewhoop: max 127.49 А, steady mean 27.44 А, min cell 3.620 В.
`POWERTRAIN_LIMIT` присутствует в stdout каждого прогона.

## 4. Тесты и гейты

- Новый unit-тест `tests/unit/test_powertrain_current_limit.c`, ctest-цель
  `powertrain_current_limit_unit` (`CMakeLists.txt`): 81 проверка, 0 падений.
  Покрыты все 5 пресетов, инвариант согласованности, отсутствие плато 1.5·burst,
  ESC 60 А отдельно от АКБ, лимит АКБ 30/50 А отдельно от ESC, асимметрия моторов,
  ступенька/восстановление burst-бюджета, детерминизм выхода/hash/диагностики.
- Расширен `tests/tooling/test_flight_log_e2e.py`: добавлены headless-проверки
  3"/5R/7LR, ограничение max ibat 7 Racing ≤4×60 А, диагностика
  `POWERTRAIN_LIMIT`.
- Cleanroom (`build/windows-clangcl-cleanroom`):
  - `test_core_powertrain.exe` — 177 проверок, 0 падений; bench 4.77 мкс/тик;
  - `test_powertrain_current_limit.exe` — 81/0;
  - `test_core_physics.exe` 89/0, `test_core_physics_refs` 52/0,
    `test_presets` 239/0, `test_replay_battery_restore` 17/0,
    `test_app_flight_log` 11638/0, `test_app_flight_replay` 80/0;
  - `test_flight_control_parity --fast` — 37 кейсов/141 проверка, 0 падений;
  - `ctest -R "^(app_presets_unit|encoding_hygiene_test|powertrain_current_limit_unit|
    core_powertrain_unit|preset_loader|flight_log_e2e|replay_battery_restore_unit|
    core_physics_unit)$"` — 8/8 PASS;
  - `det_hover`, `det_step`, `det_terminal`, `det_crash`, `det_hover_fc` — PASS
    (golden не менялись);
  - полный `ctest -LE slow` (83 теста): 80 PASS, 1 `Not Run` (`app_presets_unit`
    до полной сборки), 1 FAIL `encoding_hygiene_test` (временная порча кодировки
    `mt_app.c` при правке, исправлена восстановлением из git и повторной правкой;
    повторный прогон PASS), 1 FAIL `render_stress_scene_test` —
    `bench fps 42.09 >= 60` на GeForce 9600 GT (нерендельная производительность
    среды, к powertrain не относится); после полной сборки `app_presets_unit` PASS.
- Betaflight (`build/windows-clangcl`, `MT_FC_BACKEND=betaflight`): собраны
  `mt_app`, `test_powertrain_current_limit`, `test_core_powertrain`, `test_presets`,
  `test_app_flight_log`, `test_flight_control_parity`; ctest
  `core_powertrain_unit|powertrain_current_limit_unit|preset_loader|app_flight_log_unit`
  — 4/4 PASS.
- Гейты: `check_deps.py` — OK (14 модулей, граф ацикличен);
  `check_mojibake.py` — OK (810 файлов); `check_flags.py` — OK (32 файла);
  `check_symbols.py` — OK (9 библиотек, 79675 инструкций); `git diff --check` — чисто;
  `py_compile` — OK.

## 5. Ограничения и остатки

- `PT_ESC_CURRENT_LIMIT_A=60` и окно burst 3 с — параметры модели/конверта
  (без новых полей в публичном `pt_desc`/пресетах, чтобы не менять ABI/схему JSON);
  при появлении паспортных значений ESC/АКБ класса их можно вынести в append-only
  ADR.
- `pt_battery_step` напрямую по-прежнему содержит аварийный клэмп 1.5·burst
  (используется unit-тестом M-BAT-18); в `pt_world` он не срабатывает, т.к.
  фактический ток ограничен конвертом (≤ burst) и передаётся в АКБ уже
  согласованным.
- Диагностика доступна через приватный hook/лог-строку; CSV-колонки и `meta.json`
  не расширялись (сохранена совместимость схемы/тестов T-192/T-200/T-207).
- Статический стенд даёт для 5/7 Racing несколько больший ток, чем полётные
  ориентиры T-192 (нет набегающего потока); в headless-полёте 5R 116.8 А,
  7R 181.6 А (диапазон T-192 120–260 А) — значения сохранены в допустимых пределах.
- Сценарии крэша e2e (`mt_app.c`) скорректированы по длительности импульса из-за
  физически корректного ограничения тока; это не обход лимитов powertrain.
