# T-208 — паритет крэшей, overflow и статусов CR↔BF на 12 replay-логах

**Дата:** 2026-12-27  
**Задача:** T-208 (P1 из `docs/acceptance/T-196-flight-acceptance.md`) — диагностика и выравнивание
крэшей/респавнов/overflow/статусов и траекторий CR↔BF на 12 парах ручных BF-логов.  
**Ветка:** `task/T-208-crash-overflow-status-parity`, база `main` `6a330ac` (включает T-207 и T-209).  
**Сборка:** `build/windows-clangcl-cleanroom/mt_app.exe` (cleanroom) и
`build/windows-clangcl/mt_app.exe` (Betaflight); replay-набор —
`output/build/261227-131649-main/windows-x64/replay_cr_t208/`.  
**Статус:** выполнено частично: контракт статуса и инструменты/тесты внедрены; причины
остаточного расхождения крэшей/траекторий/overflow установлены и зафиксированы, физически
неустранимые на старых BF-логах части вынесены в отдельные задачи. Публичный ABI
`include/mt_api/`, golden и ADR не менялись (`det_*` PASS).

## 1. Материалы и baseline после T-207/T-209

Команда:

```powershell
python scripts\replay_bf_log_in_cr.py `
  --cr-bin "build\windows-clangcl-cleanroom\mt_app.exe" `
  --out "output\build\261227-131649-main\windows-x64\replay_cr_t208" `
  --source-dir "output\build\261227-131649-main\windows-x64\betaflight\output\logs" `
  --timeout 300
```

Итог: **12/12 OK, `all_ok=true`** (по 35 проверок на сессию, 0 падений); RC AETR, `t_ms`,
строки, длительность, события, replay-маркеры и начальное состояние АКБ (T-207) совпадают с
источником. Новый бинарь воспроизводит 12 логов побитово детерминированно по отношению к baseline
(`replay_cr_t208_before`, 526 228 строк, отличие только в `wall_time/wall_ms`: 0 строковых
расхождений).

Метрики BF↔CR (baseline после T-207/T-209 = после T-208; изменений физики replay в T-208 нет):

| Сессия | crash BF→CR | 1-й crash BF→CR, мс | overflow сэмплов BF→CR | overflow серий BF→CR | low_peak | пик гиро BF→CR, dps | pre-crash RMS, dps | full RMS, dps | status_ok |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 20261227-062200 | 0→4 | —→11967 | 0→145 | 0→2 | 0→0 | 694.6→2291.8 | 14.53 | 125.92 | true |
| 20261227-062329 | 0→8 | —→5660 | 0→1591 | 0→8 | 0→0 | 784.9→2291.8 | 22.09 | 289.49 | true |
| 20261227-062433 | 1→1 | 39445→4136 | 0→163 | 0→2 | 0→0 | 1307.6→2291.8 | 18.84 | 219.65 | true |
| 20261227-062518 | 1→1 | 65504→5066 | 0→248 | 0→2 | 0→0 | 1458.9→2202.7 | 332.20 | 180.96 | true |
| 20261227-062636 | 0→2 | —→8375 | 0→797 | 0→2 | 0→0 | 773.0→2291.8 | 20.33 | 195.02 | true |
| 20261227-062812 | 1→1 | 16476→16415 | 63→74 | 1→1 | 0→0 | 2221.5→2291.8 | 6.68 | 89.92 | true |
| 20261227-062831 | 1→7 | 35829→11254 | 0→776 | 0→7 | 0→0 | 1163.4→2291.8 | 14.42 | 289.82 | true |
| 20261227-062910 | 0→1 | —→10364 | 0→2259 | 0→14 | 0→0 | 732.5→2291.8 | 26.60 | 503.28 | true |
| 20261227-062937 | 1→12 | 81278→12328 | 82→2532 | 1→12 | 0→0 | 2104.2→2291.8 | 20.65 | 301.16 | true |
| 20261227-063101 | 0→0 | —→— | 0→0 | 0→0 | 0→0 | 976.6→180.9 | 64.85 | 64.85 | true |
| 20261227-063112 | 1→1 | 7591→4715 | 0→398 | 0→1 | 0→0 | 1780.4→2291.8 | 17.18 | 426.12 | true |
| 20261227-063121 | 1→2 | 40260→7899 | 0→0 | 0→0 | 0→0 | 636.9→1555.9 | 21.84 | 194.66 | true |

`low_peak_runs=0` у всех BF и CR: каждая overflow-серия CR содержит реальный пик выше порога
T-204 (0.98·FSR = 1960 dps = 34.21 рад/с) в своих сэмплах или на входе серии, то есть это не
ложный `low_peak`-latch. В `062518` до первого `crash` (5066 мс) есть жёсткий контакт на 4670 мс
(гироскоп CR 38.4 рад/с), не превысивший `crash_energy_j`: он входит в окно `pre-crash RMS=332.2`.

## 2. Причины (диагностика)

1. **Старые BF-логи сняты на физике до T-209.** Во всех 12 BF-логах
   `git_commit=46d6b6266b11` (main до T-209), тогда как replay на текущем `main` использует
   согласованный токовый предел T-209 (7LR 45/59.85 А, 5/7 Racing 4×60 А ESC и др.).
   Пресеты и уровень идентичны (SHA-256 совпали), но на 7LR/5R/7R ограничение тока меняет тягу и
   траекторию относительно записанного BF-полёта: например, `062433` (7LR) на старом логе
   BF летит 39.4 с до крэша, а CR на новой физике теряет высоту на импульсе газа и касается земли
   на 4136 мс. Это структурная причина расхождения траекторий/крэшей против этих логов.
2. **Остаточные численные различия cleanroom FC ↔ Betaflight 4.5.1.** До крэша совпадают
   `t_ms`/RC/начальное состояние, но моторный отклик на фронте газа отличается на ~1–2 мс
   (BF int16 PWM, CRSF-квантование/тайминг кадров, округления PID/фильтров; уже отмечено в
   T-201). На предкрэшевых окнах diff RMS 6.7–26.6 dps (кроме `062518` с контактом на 4670 мс и
   `063101` с отсечкой АКБ) — далее хаотическое усиление приводит к разным временам крэшей.
3. **Начальное состояние.** В `flight.csv`/`meta.json` BF-лога нет позы/ориентации/скорости/
   истории моторов: первая строка даёт только АКБ (восстановлена T-207), гироскоп ≈0 и моторы
   0.00→0.07 (у CR строка `t=0` уже 0.07 — сдвиг фазы логирования ARM-тике на 1 строку, не
   влияющий на RC-таймлайн). Дополнительного начального состояния для восстановления в логе нет.
4. **Гиро-импульс 40 рад/с и overflow.** 40 рад/с (2291.8 dps) — общий для CR/BF кламп
   `max_rate_rad_s=40` в `src/core/body/cb_integrator.c:335` при контактном импульсе крэша;
   это не дефект overflow-логики CR. T-204 уже игнорирует короткие (≤12 тиков 8 кГц) контактные
   пики; на текущем `main` latch ставится только при устойчивом превышении >0.98·FSR (13 отсчётов
   = 1625 мкс). В BF-логах тот же кламп виден на крэшах `062812` (−38.7 рад/с) и `062937`
   (34.99 рад/с) — и там BF честно даёт `0x95` (63 и 82 сэмпла). В CR число overflow-сэмплов
   пропорционально числу/длительности крэшей: `062812` — 1 серия, 74 против 63 у BF (то же
   событие); дополнительные серии в остальных сессиях — это их собственные крэши CR.
   Попытка сдвинуть порог CR на 1 тик (13 vs 14) проверена и откачена: она меняла физику после
   latch, увеличивала число крэшей/overflow и не входила в контракт T-204/ADR-040.
5. **Статусные биты.** BF-бэкенд выставляет capability-биты `0x04` (BLACKBOX_ACTIVE) и `0x10`
   (MSP_CONNECTED): база `0x15`, overflow `0x95`; cleanroom их не имеет (MSP/Blackbox — заглушки):
   база `0x01`, overflow `0x81`. Это разные представления одного контракта, а не разный overflow.

## 3. Реализация T-208

Публичный ABI `include/mt_api/` не менялся; ADR не требовался; golden не менялись.

- **`src/app/app_flight_replay.h` / `app_flight_replay.c`** — приватный контракт статуса
  `app_flight_replay_status_normalize()` (`status & 0x81`), `app_flight_replay_status_has_overflow()`
  (бит `0x80`), `app_flight_replay_status_equivalent()` (сравнение ARMED|GYRO_OVERFLOW с
  игнорированием capability-битов, без маскирования overflow).
- **`scripts/replay_bf_log_in_cr.py`** — в manifest добавлен `status_contract` и по каждой сессии
  `source_status`/`cr_status`: raw/normalized гистограммы, overflow по биту `0x80`, серии overflow,
  literal `0x95`/`0x81`, проверка совпадения бита ARMED с колонкой `armed`, запрет literal `0x95`
  у CR и эквивалентность BF `0x95` ↔ CR `0x81`; 35 проверок на сессию, 12/12 PASS.
- **`scripts/compare_replay_logs.py`** — новый инструмент сравнения пар BF↔CR: crash/respawn и
  времена, overflow samples/runs/low_peak_runs, sat fraction, статус по контракту, diff RMS и
  корреляции траектории до первого крэша/за сессию; JSON-вывод и таблица.
- **`tests/unit/test_app_flight_replay.c`** — 14 новых проверок контракта статуса (0x15/0x01/0x95/
  0x81/0x10; эквивалентность; защита от маскирования 0x95 vs 0x15 и 0x81 vs 0x01).
- **`tests/tooling/test_compare_replay_logs.py`** + ctest `replay_log_compare_selftest` — 27 проверок
  на синтетических BF/CR логах (0x95↔0x81, overflow не маскируется, crash/respawn, overflow runs,
  low_peak_runs, sat fraction, pre/full RMS, поиск через manifest).
- **`tests/tooling/test_flight_replay_e2e.py`** — e2e-проверки статуса CR-лога: ARMED=armed,
  normalized ∈ {0x00,0x01,0x81}, literal 0x95 = 0, overflow по биту 0x80 == literal 0x81.
- **`CMakeLists.txt`** — регистрация ctest `replay_log_compare_selftest`.

## 4. Проверки

| Проверка | Команда | Результат |
|---|---|---|
| Replay 12 BF-логов | `scripts\replay_bf_log_in_cr.py ... --out replay_cr_t208` | 12/12 OK, `all_ok=true`, 35 проверок/сессия, 0 падений |
| Сравнение BF↔CR | `scripts\compare_replay_logs.py ... --out replay_cr_t208\compare.json` | 12 пар, `status_contract_ok=true` |
| Детерминизм replay | сравнение строк с `replay_cr_t208_before` (без `wall_*`) | 12/12, 0 расхождений (526 228 строк) |
| Unit replay CR | `build\windows-clangcl-cleanroom\test_app_flight_replay.exe` | PASS (94 проверки, 0 падений) |
| Unit replay BF | `build\windows-clangcl\test_app_flight_replay.exe` | PASS (94 проверки, 0 падений) |
| Overflow unit CR | `build\windows-clangcl-cleanroom\test_rc_center_throttle.exe` | PASS (234/0) |
| Overflow unit BF | `build\windows-clangcl\test_rc_center_throttle.exe` | PASS (1315/0) |
| Compare self-test | `python tests\tooling\test_compare_replay_logs.py --script scripts\compare_replay_logs.py` | PASS (27 checks) |
| Replay e2e CR | `python tests\tooling\test_flight_replay_e2e.py --app build\windows-clangcl-cleanroom\mt_app.exe --workdir ... --fc-backend cleanroom` | PASS (216 проверок) |
| ctest cleanroom rel.+golden | `ctest --test-dir build\windows-clangcl-cleanroom -R "app_flight_replay_unit\|replay_log_compare_selftest\|rc_center_throttle_unit\|flight_replay_e2e\|det_hover\|det_step\|det_terminal\|det_crash\|det_hover_fc"` | 8/8 PASS |
| ctest BF rel. | `ctest --test-dir build\windows-clangcl -R "app_flight_replay_unit\|replay_log_compare_selftest\|rc_center_throttle_unit\|core_powertrain_unit\|preset_loader"` | 4/4 PASS |
| Полный ctest cleanroom | `ctest --test-dir build\windows-clangcl-cleanroom -LE slow -j 4` | 83/84 PASS; 1 skip (`flight_control_parity_compare_fast` без peer); 1 FAIL `render_stress_scene_test` (FPS 54.58<60 на GeForce 9600 GT — нерендельная производительность среды, как в T-209) |
| Gates | `check_deps.py`, `check_flags.py`, `check_symbols.py`, `check_mojibake.py`, `py_compile`, `git diff --check` | OK: deps 14 модулей; flags 32 файла clang-cl; symbols 9 библиотек/79675 инструкций; mojibake 812 файлов; py_compile OK; diff чисто |

## 5. Что осталось / отдельные задачи

- **Физический паритет против старых BF-логов (pre-T-209) не достижим** без перегенерации парных
  BF-логов на текущей физике (T-209) либо сравнения на одинаковом билде/FC: предлагается отдельная
  задача «парные BF↔CR replay-логи после T-209 + replay в BF/эталонном билде» (вне T-208).
- **Долгосрочное хаотическое расхождение** CR↔BF из-за остаточных численных различий FC (T-201,
  T-208 п.2): для парной проверки PID/yaw после T-195/T-207/T-208 — задача T-210 (уже в плане).
- **Контактный кламп 40 рад/с на крэше** — свойство общей физики (`cb_integrator.c:335`), а не
  overflow-логики; T-204 сохраняет реальные overflow, `low_peak_runs=0`. Если PO потребует убрать
  «нефизический» гиро-импульс на крэше, это отдельное изменение модели контактов/крэша с ADR-040
  и пересмотром golden; маскировать overflow в FC или считать literal `0x95` нельзя.
- **Статусные capability-биты** (BLACKBOX/MSP) у cleanroom остаются честно 0; сравнение ведётся
  по нормализованному контракту `0x81` и биту `0x80`. Если потребуется literal-совпадение логов,
  нужен отдельный контракт логирования/настройки cleanroom FC.

## 6. Артефакты

- `output/build/261227-131649-main/windows-x64/replay_cr_t208/` — 12 CR replay-сессий,
  `manifest.json` (`all_ok=true`, `status_contract`), `compare.json`.
- `output/build/261227-131649-main/windows-x64/replay_cr_t208_before/` — baseline до изменений
  T-208 (после T-207/T-209).
- Исходные BF-логи: `output/build/261227-131649-main/windows-x64/betaflight/output/logs/`
  (не изменялись; SHA-256 проверены manifest).
