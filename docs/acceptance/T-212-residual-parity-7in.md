# T-212 — остаточный паритет CR↔BF после первого impact/respawn (7")

**Дата:** 2026-12-28
**База:** `main` `36c16f2` (после PR #235)
**Ветка:** `task/T-212-residual-parity-7in`
**Изменения кода:** нет (экспериментальная правка FC проверена и откачена; см. §3).

## 1. Условия и исходные данные

Исходные парные логи (не изменялись):
`output/parity-t212-autotest-261228-fixed/` — не-headless окно/GL, synthetic input, `--autotest`,
bando, сценарии `autotest-axes` (1900 кадров) и `autotest-acro` (3000 кадров), пресеты 3"/5F/5R/7LR/7R.
Сборки на момент исходных логов: `build/windows-clangcl` (BF) и
`build/windows-clangcl-cleanroom` (CR), `meta.git_commit=585c86f8bb40`.
Базовые 10/10 пар по длительности/строкам/closed/end_reason/RC/t_ms/status_ok/low_peak=0 сохранены.

Экспериментальные прогоны после проверяемой правки BF-выхода моторов:
- `output/parity-t212-autotest-261228-exactmotor/` — точный `host_motor_float` (20 прогонов);
- `output/parity-t212-autotest-261228-round/` — округление `host_motor_float` до 1 мкс (20 прогонов).
Оба каталога gitignored; раннер — временный скрипт по логике `scripts/run_autotest_flights.py`.

## 2. Что найдено в логах (до/после первого impact)

### 2.1. Первое расхождение — время impact, а не attitude/gyro/RC до удара

До первого краша RC-оси, статусы, `t_ms`, строки и моторы совпадают с высокой точностью
(pre-crash RMS гироскопа 0.01–1.1 dps для всех пар, кроме `axes_5F` с impact-окном 77.67 dps).
Однако первый impact приходится на разные тики:

| Пара | 1-й crash BF/CR, мс | Δ, мс | 1-й rearm BF/CR, мс | Δ rearm, мс | pre-RMS, dps | full RMS, dps |
|---|---:|---:|---:|---:|---:|---:|
| acro_3 | 6921 / 6936 | −15 | 7583 / 7599 | −16 | 0.26 | 28.89 |
| acro_5F | 4189 / 4164 | +25 | 4849 / 4816 | +33 | 0.05 | 67.13 |
| acro_5R | 3515 / 3508 | +7 | 4166 / 4166 | 0 | 0.02 | 5.73 |
| acro_7LR | 3585 / 3577 | +8 | 4249 / 4233 | +16 | 0.02 | 398.83 |
| acro_7R | 2671 / 2666 | +5 | 3333 / 3333 | 0 | 0.01 | 420.22 |
| axes_3 | — | — | — | — | 1.11 | 1.11 |
| axes_5F | — | — | — | — | 77.67 | 77.67 |
| axes_5R | 4166 / 4183 | −17 | 4833 / 4849 | −16 | 0.03 | 114.05 |
| axes_7LR | 7825 / 7792 | +33 | 8483 / 8449 | +34 | 0.46 | 131.26 |
| axes_7R | 6246 / 6235 | +11 | 6899 / 6899 | 0 | 0.08 | 101.37 |

Причина миллисекундного сдвига impact: микродрейф замкнутого контура до удара.
Обнаружен конкретный систематический вклад — **усечение моторного выхода BF**:
`src/fc_sitl/fc_betaflight.c` (старый код) брал `c->hs.motor_pwm` (`int16_t`, floor от
`value - idlePulse`) и умножал на 0.001, тогда как CR отдаёт непрерывный float `motor_cmd`.
В логах до первого краша среднее `CR − BF` по моторам составляло **+0.00079…+0.00105**
(acro_7LR +0.00079, acro_7R +0.00105, axes_7LR +0.00084, axes_7R +0.00084, acro_3 +0.00095,
acro_5R +0.00097), при разбросе до ±0.003. Это ~0.5–1 мкс на мотор (~0.2–0.4% тяги),
что за 3–8 с полёта интегрируется в сантиметровый дрейф и сдвигает контакт с геометрией
bando на 5–33 мс. В `bf_host` уже есть точный `bf_host_motor_float_get()` (T-131), но фасад
его не использовал.

### 2.2. После respawn главный вклад — рассинхрон rearm/AUX/low-throttle окна

Синтетический RC в `mt_app` инжектируется **один раз на кадр** (`app_inject_frame_hid`,
`APP_FRAME_NS_DEFAULT = 1/60 с`; шаг ~133 тика 8 кГц), а crash/respawn/rearm считаются по
тикам FC. `rearm_low_until` задаётся от тика respawn (`s->fc_tick + 2400`, `src/app/mt_app.c:2679`),
поэтому у CR/BF окно AUX low / throttle 1000 оказывается на разных кадрах, когда respawn
различается на 5–33 мс. Наблюдаемые окна несовпадения RC — **только throttle**
(`rc_a/e/r` разница 0, `rc_t` до 380–630 мкс), длительностью 16–34 мс на каждый rearm, и
длиннее после расхождения числа крашей.

Ключевые доказательства:
- `acro_7R` первый respawn: rearm обоих 3333 мс (совпал), RC-окна несовпадения нет;
  RMS CR↔BF на 3360–3980 мс = **0.074 dps**, на 3360–8500 мс = **0.853 dps** (до 2-го краша
  8521/8555, т.е. спустя 5.2 с полёта).
- `acro_5R`: rearm обоих 4166 мс, RC diff нет, full RMS = **5.73 dps** (минимальный из пар).
- `acro_7LR`: первый rearm BF 4249 / CR 4233 (сдвиг 16 мс), RC diff 4250–4266 (530 мкс throttle);
  на окне 4270–4660 мс RMS при выравнивании по времени: same-time **33.34 dps**, CR(t−16)↔BF(t)
  **1.52 dps**. То есть траектории почти совпадают, но сдвинуты на 16 мс из-за rearm.
- `axes_7LR`: сдвиг rearm 34 мс (RC diff 7800–7833, 380 мкс throttle); на 8500–10780 мс
  same-time RMS 3.78 dps, CR(t−34)↔BF(t) — **1.72 dps**.
- `acro_3`: сдвиг rearm 16 мс; на 7620–43600 мс same-time 21.21 dps, CR(t+16)↔BF(t) — **4.59 dps**.

После первого impact дальнейшая чувствительность фундаментальна: разница траекторий
в закрытом контуре и контакт с геометрией bando усиливают микросдвиг в другое время
следующего impact (например, `acro_7R` при совпавшем первом rearm всё равно расходится
после второго краша 11235/11251 и далее 12/19 крашей; `acro_7LR` — 5/19).
Ни IMU/RC timing, ни PID/FF/AG/TPA/фильтры, ни физика/аэродинамика/коллизии/impact-детали,
ни powertrain/ESC-лимиты не дают отдельного дефекта после первого impact:
напряжение/ток до удара совпадают (Δvbat ≤0.01 В, Δibat в пределах шума), лимиты 5R≤130 А
(пик в экспериментальных логах 126.9 А) и 7R≤160 А (пик 160.3 А) не нарушены,
overflow/status/low_peak соответствуют контракту.

## 3. Экспериментальная правка BF-мотора (не принята)

Проверены два варианта в `src/fc_sitl/fc_betaflight.c` на базе `bf_host_motor_float_get()`:
1. **Точный float** `exact * 0.001f` вместо усечённого int16.
2. **Округление** `round(exact)` до 1 мкс (`(int16_t)(exact + 0.5f) * 0.001f`) без floor-смещения.

Метрики парных autotest-логов (full RMS, dps; краши BF/CR):

| Пара | Исходно full RMS | Точный float full RMS (краши) | Округление full RMS (краши) | Δ 1-го краша: исходно → exact → round, мс |
|---|---:|---:|---:|---:|
| acro_3 | 28.89 | 25.24 (1/1) | 24.34 (1/1) | −15 → −10 → −8 |
| acro_5F | 67.13 | 61.05 (2/1) | 58.75 (2/1) | +25 → +15 → +12 |
| acro_5R | 5.73 | 1.98 (1/1) | 1.94 (1/1) | +7 → +4 → +3 |
| acro_7LR | 398.83 | 378.09 (16/19) | 381.96 (17/19) | +8 → +5 → +4 |
| acro_7R | 420.22 | 417.38 (12/19) | 414.22 (12/19) | +5 → +3 → +3 |
| axes_3 | 1.11 | 0.73 (0/0) | 0.90 (0/0) | — |
| axes_5F | 77.67 | 32.85 (0/0) | 36.36 (0/0) | — |
| axes_5R | 114.05 | 96.51 (1/1) | 99.12 (1/1) | −17 → −3 → −4 |
| axes_7LR | 131.26 | 88.83 (5/5) | 86.89 (5/5) | +33 → +25 → +25 |
| axes_7R | 101.37 | 96.18 (4/4) | 94.52 (4/4) | +11 → +5 → +6 |

Правка уменьшает pre-crash сдвиг моторов и full RMS во всех парах (кроме околонулевого
изменения числа крашей), но **не принята**: full-компаратор CR↔BF даёт Level A регрессию
из-за чувствительности к 1 счёту DShot/1 мкс квантованию мотора:
- точный float: `FAIL [A] center_neutral_air: drift 5s - CR dh/dv=0.000/0.020, BF=0.000/0.310
  (предел 0.2 м)` — BF вертикальный дрейф за 5 с 0.310 м > 0.2 м;
- округление: `FAIL [A] r5_respawn5_yaw_0.2: respawn motor_spread -
  resp_motor_spread=0.0685/0.0372 d=0.0313 > 0.03`.
Пороги/валидаторы/метрики не ослаблялись; после отката base full-компаратор снова
`cases=105 checks_passed=1402 LevelA_fails=0 LevelB_fails=0`, fast —
`cases=37 checks_passed=515 LevelA_fails=0 LevelB_fails=0`.

## 4. Выводы и ограничения

- Конкретный остаточный дефект найден: систематическое усечение BF PWM (`int16`) против
  float CR на ~0.5–1 мкс/мотор, интегрирующееся в сдвиг первого impact 5–33 мс; плюс
  рассинхронизация rearm/AUX/low-throttle из-за 60-Гц инжекции synthetic RC и тикового
  crash/respawn (окна 16–34 мс, только throttle).
- В рамках T-212 безопасное исправление без ослабления Level A не найдено: изменение
  моторного квантования ломает `center_neutral_air`/`r5_respawn5_yaw`; изменение тайминга
  synthetic RC/rearm меняет семантику autotest-сценария и не устраняет фундаментальную
  чувствительность траектории в bando после impact (разные времена impact → разная фаза
  манёвров; при совпавших rearm CR↔BF сходятся до 0.07–0.9 dps, при сдвиге 16–34 мс
  расходятся до 30+ dps и до 19 крашей).
- Нужна отдельная задача/решение PO по синхронизации autotest-стимула (например, инъекция
  на тик/общая временная сетка crash-respawn-rearm) и/или согласованному квантованию
  моторного выхода CR/BF с пересмотром эталонов `center_neutral_air`/`respawn5` без
  подгонки порогов. Физика/пороги/валидаторы в этой задаче не менялись; `docs/STATUS.md`,
  `docs/ORCHESTRATOR_LOG.md`, `include/mt_api/`, `docs/adr/*`, старые отчёты и untracked JSON
  не трогались.

### Команды проверки (base после отката)

```powershell
cmake --build build\windows-clangcl --target test_flight_control_parity test_fc_sitl_bf_smoke mt_app -j 4
cmake --build build\windows-clangcl-cleanroom --target test_flight_control_parity mt_app -j 4
python tests\tooling\compare_flight_parity.py --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe --fast
python tests\tooling\compare_flight_parity.py --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe
ctest --test-dir build\windows-clangcl -R "fc_sitl_unit|fc_parity_unit|rc_center_throttle|t212_parity|flight_control_e2e|flight_control_parity_fast|flight_control_parity_compare_selftest|fc_sitl_bf_smoke" --output-on-failure
ctest --test-dir build\windows-clangcl-cleanroom -R "fc_sitl_unit|fc_parity_unit|rc_center_throttle|t212_parity|flight_control_e2e|flight_control_parity_fast|flight_control_parity_compare_selftest" --output-on-failure
python scripts\check_deps.py --root . --modules modules.json
python scripts\check_flags.py --compile-commands build\windows-clangcl\compile_commands.json
python scripts\check_flags.py --compile-commands build\windows-clangcl-cleanroom\compile_commands.json
python scripts\check_symbols.py --build-dir build\windows-clangcl --platform windows
python scripts\check_symbols.py --build-dir build\windows-clangcl-cleanroom --platform windows
python scripts\check_mojibake.py
git diff --check
```

Результаты: full comparator 105/1402 LevelA/B=0; fast 37/515 LevelA/B=0; ctest BF 8/8 и CR 7/7
(выбранный набор) PASS; `check_deps: OK`; `check_flags: OK` (143 и 33 файла);
`check_symbols: OK` (151369 и 85418 инструкций); `check_mojibake: OK` (829 файлов);
`git diff --check` чисто.
