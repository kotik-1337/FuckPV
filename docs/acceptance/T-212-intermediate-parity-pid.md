# T-212 — промежуточная сверка паритета, методика тюнинга и PID-правки

Дата: 2026-12-27
Сборка логов PO (до T-212): `output/build/261227-185624-main/windows-x64` (`HEAD 549618a`, PID T-210)
Текущая сборка после T-212: `output/build/261227-194749-main/windows-x64` (`HEAD a1d68d2`)

## 1. Новые логи и промежуточный паритет CR↔BF

9 ручных BF-логов PO: `output/build/261227-185624-main/windows-x64/betaflight/output/logs` (`commit 549618a`):
`115752` (3"), `115939` (5F), `120048/120113/120141` (7LR), `120245` (5R), `120332/120448/120520` (7R).

CR replay: `output/build/261227-185624-main/windows-x64/replay_cr_t212/` — `manifest.json` `all_ok=true`, 9/9 OK; `compare_t212.json` — сравнение `scripts/compare_replay_logs.py`. `status_ok=true` во всех 9 парах, `low_peak=0`; начальные АКБ/RC совпали.

| Сессия | Пресет | BF crash → CR crash | Первый crash BF → CR, мс | Overflow BF → CR | pre-crash diff RMS, °/с | full diff RMS, °/с |
|---|---|---:|---:|---:|---:|---:|
| 115752 | 3" | 0 → 3 | — → 4892 | 0 → 721 | 25.10 | 185.84 |
| 115939 | 5F | 0 → 6 | — → 8342 | 0 → 1856 | 191.06 | 311.65 |
| 120048 | 7LR | 1 → 5 | 22140 → 5479 | 77 → 929 | 13.48 | 341.00 |
| 120113 | 7LR | 1 → 1 | 26422 → 24078 | 0 → 399 | 5.26 | 202.38 |
| 120141 | 7LR | 1 → 4 | 52209 → 3787 | 0 → 133 | 18.14 | 135.44 |
| 120245 | 5R | 0 → 1 | — → 15758 | 0 → 398 | 21.15 | 242.63 |
| 120332 | 7R | 0 → 4 | — → 6751 | 0 → 233 | 20.83 | 176.89 |
| 120448 | 7R | 1 → 4 | 28434 → 12301 | 0 → 129 | 19.53 | 156.09 |
| 120520 | 7R | 0 → 2 | — → 3879 | 0 → 398 | 29.41 | 218.85 |

**Вывод промежуточной сверки:**
- **Полный паритет CR↔BF по-прежнему НЕ принят:** CR раньше/чаще крэшится и получает лишний overflow; полный diff RMS `135–341 °/с`.
- **Pre-crash паритет в основном высокий** (`5.3–29.4 °/с` в 8/9 сессий), но в 5F `115939` уже `191.06 °/с` — требуется отдельное внимание; причина расхождений — остаточный численный дрейф/impact, не регрессия T-209/T-210.
- **Питание/TOK T-209:** 495 А нет; max ibat: 3" 98.25 А, 5F 194.38 А, 5R 194.94 А (лимит 195), 7LR 48.94–59.84 А (45/59.85), 7R 240.30 А (4×60). Запас 5" <0.1%; 7LR два сеанса выше continuous 45 А; 3" SoC до 0.301, 7R до 0.159–0.175 — низкий SoC усиливает просадку и отскоки.
- Impact/overflow-окна исключены из метрик PID: 7LR 22.139–22.489/26.421–26.771/52.208–52.558 с; 5R 35.114–35.229 с; 7R 28.433–28.784 с.

## 2. Отскоки/осцилляции и жалобы PO

По новым логам подтверждено:
- **3":** release rebound roll `med/max 31.5/199.5 °/с` (10.0/59.8%), pitch `27.6/142.1` (10.8/63.4%), yaw `22.9/115.9` (11.0/32.0%); settle10 yaw `327/412` мс; zero-crossings roll med/max `2/7`; step overshoot max roll/pitch/yaw `36.4/38.8/16.1%`; tracking corr roll/pitch/yaw `0.922/0.844/0.713`; моторы насыщены 37.8% всего и 86% при `rc_t≥1800`. В чистых газовых панчах (стики нейтральны) roll/pitch P2P `35–148 °/с`, насыщение 70–93%, `accZ 0.6g→4.1g`, просадка `vbat 0.87 В`, `ibat до 75 А`; `axisF≈0`, I roll/pitch не насыщен (`0%`). TPA 60% режет эффективный D на полном газе до ~0.45×.
- **5F/5R хуже после T-210:** roll/pitch rebound med/max 5F `17.9/79.0` и `12.2/193.7 °/с`, 5R `34.3/108.5` и `28.8/75.1`; tracking roll/pitch снизился (5F `0.986/0.965→0.931/0.897`, 5R `0.968/0.942→0.955/0.892`); yaw, наоборот, стал существенно лучше (5R corr `0.662→0.947`, rebound `95.7/177.9→24.2/51.8`). В T-210 у 5" менялись FF smooth/jitter/boost (`25/7/15→30/8/12`), yaw I/D.
- **7LR — хорошо; 7R — слегка пружинит:** 7R roll release med/max `14.6/99.1`, `34.4/71.5`, `15.9/88.5 °/с`; pitch `18.3/180.1`, `14.5/57.3`, `12.3/116.1`; yaw улучшен (`6.5–14.4 med / 42–68 max`); pitch reversal 7R_c `+28.9%` на `t=12389 мс`.

## 3. Методики и ПО тюнинга PID (краткий обзор)

**Инструменты:** Betaflight Configurator 10.10 / Blackbox Log Viewer; PIDtoolbox web (Step Response, Spectral Analyzer, Freq×Throttle, сравнение логов с outlier rejection); `blackbox_decode` для CSV-метрик; PID-Analyzer; встроенный Blackbox Viewer и Chirp/Autotune — это Betaflight 2026.6, не 4.5.1. PID Review (ArduPilot), Flight Log Analyzer (PX4) и Gyroflow не подходят для PID Betaflight.

**Рабочий порядок:** шум/фильтры → P:D-баланс по step response → общий P/D-гейн → I и `iterm_relax` → FF → D_MAX/D_MIN → TPA. Менять один параметр за раз; для 3"/5"/7" держать отдельные профили; сравнивать шаги при одинаковых rates/батарее/пропах.
- Мало D → overshoot/rebound; много D → быстрый buzz, нагрев, latency. D-term LPF не отключать.
- I высокий → медленный выброс/кивок через 100–300 мс; I мал → дрейф/провал на газе. `iterm_relax`: freestyle cutoff 10–15, race 20–30; GYRO против bounceback, SETPOINT точнее в поворотах.
- FF не лечит недостаток P/D: gyro раньше setpoint и overshoot в начале шага → снизить FF/`ff_boost`; gyro отстаёт → добавить FF.
- TPA — в конце; `tpa_mode=D` при D-шуме, `PD` при P-ряби; TPA выше ~40% делает квад «ватным» на газе; различать `tpa_low_*`.
- Оценка: step response overshoot/latency/rise time/bandwidth, opposite rebound peak, zero crossings, settle ±5%, D-term noise RMS, PIDsum, saturation motors/PIDsum, `|I|`/relax.
- Ориентиры: gyro noise < −30 дБ выше 50 Гц, D-term < −10 дБ; для детального спектра — 2 кГц Blackbox; 1 кГц хватает для step response; impact/взлёт/посадка вырезаются.

**Под наши симптомы:** 3" — слишком «горячая» общая петля + TPA резал D на высоком газе, насыщение моторов 86% при газе ≥1800 — это физический предел тяги/момента; снижать P/I, вернуть D через TPA, не задирать rates/FF; 5F/5R — откатить последнее изменение T-210 (FF smooth/boost) и снизить P/I + поднять D/TPA-D; 7LR/7R — 7" не переделывать, только аккуратно сохранить D на высоком газе и при необходимости per-preset override только для 7R.

**Источники:** Betaflight 4.5 Release Notes; Betaflight 4.3/4.5 Tuning Notes; Betaflight PID Tuning Guide; Betaflight Blackbox; Betaflight Iterm Relax Explained; Betaflight Feed Forward 2.0; PIDtoolbox web; Oscar Liang (Blackbox/PID tuning); UAV Tech PID Tuning Principles; Betaflight 4.5 CLI Reference; Betaflight 2026.6 Release Notes (Chirp/Autotune).

## 4. PID-тюнинг T-212 (PR #227, merge `a1d68d2`)

Синхронно изменены `src/fc_sitl/fc_parity.c` и `src/fc_sitl/bf_host/fc_parity_bf_defaults.h`:

| Класс | P (R/P/Y) | I | D | d_min | TPA | FF | FF smooth/jitter/boost |
|---|---|---|---|---|---|---|---|
| 3" | **40/42/68** | **78/82/16** | 46/52/45 | **32/36/0** | **40% @1350** | 100/105/125 | 35/9/10 |
| 5" | **41/43/56** | **76/80/18** | **42/48/35** | **32/36/0** | **45% @1350** | 120/125/120 | **25/7/15** |
| 7" | 50/52/72 | 90/95/18 | 45/50/45 | 35/40/0 | **50% @1350** | 130/135/130 | 30/8/12 |

- 3" yaw P оставлен **68** (не 64): при 64 существующий тест `r3_yaw_high_0.8 settle ≤900 мс` падал (931 мс), при 68 — 715.5/715.9 мс; `r3_yaw_high_1.0` — 827.9/828.1 мс.
- 5": дополнительно возвращены FF smooth/jitter/boost `25/7/15`, подняты D и TPA-D.
- 7": изменён только TPA `60→50%`; PID/FF/rates/фильтры/yaw не менялись; per-preset overrides не вводились.
- `iterm_relax=1/RP`, rates, фильтры не менялись; TPA семантика проверена — на полном газе эффективный D вырос до `0.60/0.55/0.50×` (было `0.40/0.35×`).
- Проверки: `test_fc_parity` 128394/0 CR/BF; smoke 234/0; `test_flight_control_e2e` 226/0 CR/BF; parity fast 37/509, full 105/1387 Level A/B 0; comparator self-test 23/0; ctest cleanroom 12/12, betaflight 13/13; T-209 limits 127.49/194.99/59.85/240.30 А; golden `hover_fc`/`hover_bf` обновлены по ADR-040; гейты OK.
- Замеры симуляций: 5" doublet_roll settle `195.6→110.4 мс`, overshoot `6.2→4.6%`; dstep_roll_p `191.5→122.6 мс`; dstep_pitch_p `179.6→122.9 мс`; 3" yaw settle `729→715.5 мс` и `848→827.9 мс`. Остаточные показатели 3" step overshoot (r3_step_roll_0.2 31.0%) требуют проверки на новых ручных логах.
- Отчёт T-212: `docs/acceptance/T-212-pid-tuning.md`.

## 5. Сборка после T-212

`output/build/261227-194749-main/windows-x64`:
- `cleanroom` и `betaflight`, `run_5_racing.cmd`/`run_7_racing.cmd` в корне `windows-x64`; `BUILD_INFO.txt` подтверждает `HEAD a1d68d2`.
- SHA-256 `mt_app.exe`: CR `574D3C0AD669707632C8B59D94F8D1FEAEB379BBD3FE41BD2919259BAB60C0F5`; BF `468FCE6D76618072E2955BFEAB2BC0CD1635C6449BF4ED428C065BB81697200E`.
- PE AMD64; `--help` exit 0; headless smoke CR/BF OK; в BF-логе `BF_PID pids=41/76/42,43/80/48,56/18/35` — новые значения T-212; golden hover_fc/hover_bf совпали с HEAD `a1d68d2`.
- Инструмент: clang-cl/lld-link 23.1.3 (LLVM 20.1.8 на машине отсутствует; в CI закреплён 20.1.8).

## 6. Что дальше

1. PO записывает новые BF-логи на сборке `output/build/261227-194749-main/windows-x64` (по каждому пресету, по возможности с сопоставимым SoC: висение + панчи газа с нейтральными стиками, release roll/pitch/yaw на разных газах, step/reversal).
2. Выполнить CR replay новых логов и сравнение `compare_replay_logs.py`; проверить release rebound/settle/zc, газовые панчи/насыщение, yaw/3" roll/pitch/5" roll/pitch/7R pitch.
3. При остаточной «пружине» — следующая итерация отдельной задачей (возможен per-preset override Racing без изменения ABI); после устранения отскоков/зелёного парного паритета — финальная приёмка полёта T-212/T-196.
