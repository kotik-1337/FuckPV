# T-212 — tick-accurate synthetic RC в autotest: попытка, метрики и откат

**Дата:** 2026-12-28
**База:** `main` `9834cd1` (после PR #235/#236)
**Ветка:** `task/T-212-tick-rc-autotest`
**Статус:** изменение кода/теста **откатано**; финальное дерево `src/app/mt_app.c` и
`tests/tooling/test_flight_log_e2e.py` не отличается от `9834cd1`. Коммит/PR не создавались.

## 1. Цель и что проверялось

Устранить покадровую квантовку synthetic RC в autotest-пути (`autotest-axes` 1900 кадров,
`autotest-acro` 3000 кадров, 3"/5F/5R/7LR/7R, bando, не headless): RC инжектируется один раз
на 60-Гц кадр (`app_inject_frame_hid`), а crash/respawn/rearm и окна `rearm_low_until` /
AUX low / низкого газа считаются по тикам FC 8 кГц. Нужно сделать окна независимыми от фазы
кадра, сохранив одинаковые входы/времена для CR/BF и не меняя физику/пороги/валидаторы/эталоны.
Точный float/округление моторного выхода BF не повторялись (отклонены ранее из-за Level A).

Проверены два варианта:

- **Вариант A (полная per-tick переоценка):** helper `app_inject_autotest_hid_tick()` вызывает
  `app_autotest_eval()` по `ctx->sim.fc_tick` на каждом FC-тике и инжектирует сэмпл с
  tick-accurate overlay (`rearm_low_until + 800`, `app_arm_forced_low`); `sim_step_tick()` вызывает
  helper перед `app_input_tick()`, `app_inject_frame_hid()` не дублирует инъекцию в тикающем кадре.
- **Вариант B (узкий overlay):** стики/ramp остаются покадровой выборкой (как в базе), но базовые
  `rc/arm` сохраняются в `app_ctx`, а overlay `force_disarm/rearm_low_until`/AUX low применяется
  на каждом FC-тике через тот же helper.

Оба варианта сохранены как эксперименты в gitignored-каталогах (код/тест откатаны):
- `output/parity-t212-tick-rc-261228/` — вариант A (`manifest.json`, `analysis_pairs.json`,
  `compare_replay_logs.json`);
- `output/parity-t212-tick-rc-v2-261228/` — вариант B (те же файлы).

## 2. База PR #235 (для сравнения)

`output/parity-t212-autotest-261228-fixed/analysis_pairs.json`: 10/10 пар совпадают по
длительности/строкам/closed/end_reason/RC/t_ms/status_ok/low_peak=0, оба backend делают `FC_REARM`.

| Пара | crash BF/CR | 1st crash BF/CR, мс | full RMS, dps |
|---|---:|---:|---:|
| acro_3 | 1/1 | 6921/6936 | 28.89 |
| acro_5F | 2/1 | 4190/4165 | 67.13 |
| acro_5R | 1/1 | 3516/3509 | 5.73 |
| acro_7LR | 5/19 | 3586/3578 | 398.83 |
| acro_7R | 12/19 | 2672/2667 | 420.22 |
| axes_3 | 0/0 | — | 1.11 |
| axes_5F | 0/0 | — | 77.67 |
| axes_5R | 1/1 | 4167/4184 | 114.05 |
| axes_7LR | 5/5 | 7826/7793 | 131.26 |
| axes_7R | 4/4 | 6247/6236 | 101.37 |

## 3. Вариант A — полная tick-accurate переоценка

Сборка CR/BF и парный прогон 20/20 (`ok=true`, `rc=0`, `closed=true`), 10/10 пар по контракту
(`status_ok=true`, `low_peak=0`, `t_ms` совпадает, `FC_REARM` у всех пар с крашами). Токи в
пределах: 5R пик ≤126.5 А (лимит 130), 7R пик 160.3 А (лимит 160.30, `within_limit=true`),
7LR 59.9 А.

| Пара | crash BF/CR | 1st crash BF/CR/Δ | full RMS | pre RMS | thrMax/>1 мкс |
|---|---|---:|---:|---:|---|
| acro_3 | 1/1 | 6913/6928/−15 | 28.89 | 0.22 | 430/30 |
| acro_5F | 2/2 | 4184/4158/+26 | 66.22 | 0.05 | 392/122 |
| acro_5R | 1/1 | 3508/3500/+8 | 7.91 | 0.01 | 392/14 |
| acro_7LR | 23/14 | 3578/3570/+8 | 252.95 | 0.02 | 630/6333 |
| acro_7R | 18/15 | 2663/2659/+4 | 394.90 | 0.01 | 630/6838 |
| axes_3 | 0/0 | — | 1.08 | 1.08 | 0/0 |
| axes_5F | 0/0 | — | 82.01 | 82.01 | 0/0 |
| axes_5R | 1/1 | 4160/4177/−17 | 127.93 | 0.02 | 242/34 |
| axes_7LR | 5/5 | 7818/7788/+30 | 113.03 | 0.44 | 630/132 |
| axes_7R | 4/4 | 6240/6225/+15 | 93.97 | 0.09 | 630/102 |

- Улучшения: full RMS `acro_7LR` 398.83→252.95, `acro_7R` 420.22→394.90, `axes_7LR`
  131.26→113.03, `axes_7R` 101.37→93.97, `acro_5F` 67.13→66.22, `axes_3` 1.11→1.08;
  меньше throttle-расхождений (`thr>1`: acro_5F 732→122, acro_7LR 11766→6333,
  acro_7R 10435→6838, axes_7LR 251→132).
- **Регрессии:** full RMS `acro_5R` 5.73→7.91, `axes_5R` 114.05→127.93, `axes_5F` 77.67→82.01;
  краши `acro_7LR` 5/19→23/14, `acro_7R` 12/19→18/15 (BF хуже), `acro_5F` 2/1→2/2;
  step overshoot у `acro_5F`/`acro_5R` 0→16.8/16.1 %; сдвиг первого impact остался 4–30 мс
  (не сократился).
- Регрессионный тест варианта A (ramp ≤10 мс на ramp-участках + окно rearm ±2 мс):
  проходил на новой сборке и падал на старом бинере (ramp 17 мс, unique 34/34/17, окно rearm
  не совпадало).

## 4. Вариант B — узкий tick-accurate overlay без смены ramp-семантики

20/20 прогонов `ok=true`, `rc=0`, `closed=true`; 10/10 `status_ok=true`, `low_peak=0`; `FC_REARM`
у пар с крашами. **Но нарушен контракт пары `acro_7R`:** BF `49216/exit` против CR
`43600/disarm` (BF краш №16 на 43352 мс, respawn 43702 мс после ключевого кадра `arm=0` на
43600 мс, AUX остаётся low, re-arm не происходит до выхода).

| Пара | crash BF/CR | 1st crash BF/CR/Δ | full RMS | pre RMS | thrMax/>1 мкс |
|---|---|---:|---:|---:|---|
| acro_3 | 1/1 | 6921/6936/−15 | 28.59 | 0.26 | 433/30 |
| acro_5F | 2/1 | 4190/4165/+25 | 66.52 | 0.05 | 392/702 |
| acro_5R | 1/1 | 3516/3509/+7 | 8.46 | 0.02 | 392/14 |
| acro_7LR | 19/21 | 3586/3578/+8 | 402.26 | 0.02 | 630/4871 |
| acro_7R | 16/18 | 2672/2667/+5 | 440.21 | 0.01 | 630/10608 |
| axes_3 | 0/0 | — | 1.11 | 1.11 | 0/0 |
| axes_5F | 0/0 | — | 77.67 | 77.67 | 0/0 |
| axes_5R | 1/1 | 4167/4184/−17 | 234.10 | 0.03 | 242/34 |
| axes_7LR | 5/5 | 7826/7793/+33 | 119.68 | 0.46 | 630/173 |
| axes_7R | 4/4 | 6247/6236/+11 | 89.58 | 0.08 | 630/89 |

- Улучшения: `axes_7R` 101.37→89.58, `axes_7LR` 131.26→119.68, `acro_3` 28.89→28.59,
  `acro_5F` 67.13→66.52.
- **Регрессии:** `acro_5R` 5.73→8.46, `acro_7LR` 398.83→402.26, `acro_7R` 420.22→440.21,
  `axes_5R` 114.05→234.10; контракт пары `acro_7R` (duration/end_reason); step overshoot
  `acro_5F`/`acro_5R` 16.7/16.1 %; сдвиг impact не изменился.
- Тест варианта B (окно низкого газа и `armed 0->1` в пределах ±2 мс от `respawn+300 мс`):
  проходил на новой сборке и падал на старом бинере (`FC_REARM missing`, нет rearm/0→1,
  low-throttle window respawn+1.0 мс).

## 5. Решение

По условию задачи при появлении регрессий изменение откатывается. Оба варианта дают улучшение
отдельных метрик `acro_7LR/7R`/`axes_7LR/7R` (A) или `axes_7LR/7R` (B), но:
- вариант A ухудшает `acro_5R`, `axes_5R`, `axes_5F`, число крашей `acro_7LR/7R` у BF и step
  overshoot `acro_5F/5R`;
- вариант B ухудшает `acro_5R`, `acro_7LR`, `acro_7R`, `axes_5R` и ломает контракт пары
  `acro_7R` по длительности/`end_reason`;
- ни один вариант не устраняет сдвиг первого impact 4–30 мс и остаточную чувствительность
  траектории bando после impact.

Изменения `src/app/mt_app.c` и `tests/tooling/test_flight_log_e2e.py` откатаны
(`git checkout --`), финальное дерево кода соответствует `9834cd1`. Коммит, push и PR не
создавались (код не изменён).

## 6. Итоговые проверки на откатанном базовом дереве

Сборка заново: `cmake --build build\windows-clangcl --target mt_app test_flight_control_parity ...`
и то же для `build\windows-clangcl-cleanroom`; также собраны тестовые цели выбранного набора.

- `python tests\tooling\compare_flight_parity.py --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe --fast` →
  `cases=37 checks_passed=515 n/a=0 LevelA_fails=0 LevelB_fails=0` (backend A/B, smoke_fails=0).
- `... --a ... --b ...` (full) →
  `cases=105 checks_passed=1402 n/a=0 LevelA_fails=0 LevelB_fails=0` (backend A/B, smoke_fails=0).
- `ctest --test-dir build\windows-clangcl -R "fc_sitl_unit|fc_parity_unit|rc_center_throttle|t212_parity|flight_control_e2e|flight_control_parity_fast|flight_control_parity_compare_selftest|fc_sitl_bf_smoke|flight_log_e2e" --output-on-failure` → **9/9 PASS**.
- `ctest --test-dir build\windows-clangcl-cleanroom -R "fc_sitl_unit|fc_parity_unit|rc_center_throttle|t212_parity|flight_control_e2e|flight_control_parity_fast|flight_control_parity_compare_selftest|flight_log_e2e" --output-on-failure` → **8/8 PASS**.
- `python scripts\check_mojibake.py` → `OK (830 файлов, бинарных пропущено: 140)`.
- `git diff --check` → чисто (exit 0).

## 7. Ограничения

- Парные прогоны выполнялись не-headless (окно/GL 640×360, `--vsync 0`, `--input synthetic`,
  `--autotest`), 20 запусков на вариант; логи и JSON лежат в gitignored `output/parity-t212-tick-rc*`.
- Точный/округлённый моторный выход BF не реализовывался (отклонён ранее по Level A).
- Физика, `fc_sitl`, `include/mt_api/`, `docs/adr/*`, пороги, валидаторы, replay и обычный
  HID-путь не менялись; `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, старые отчёты и
  пользовательские untracked JSON не трогались (их изменения в рабочем дереве существовали до
  задачи).
- Для дальнейшего продвижения нужен согласованный план PO по синхронизации autotest-стимула и/или
  квантованию моторного выхода CR/BF с пересмотром эталонов без подгонки порогов.
