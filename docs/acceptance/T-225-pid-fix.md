# T-225-pid-fix — анализ новых логов и offline PID-тюнинг v2 (5 дронов)

**Дата:** 2027-01-01
**Ветка:** `task/T-225-pid-fix-log-tuning`, база `pid-fix` `bc55483`
**Зона:** PID tuning / tooling / QA (Dev-H / Dev-C)
**Статус:** алгоритм и оценщик исправлены, все 5 дронов прогнаны (baseline + полный поиск),
получены кандидаты профилей. Ни один кандидат не получил `PASS` по P0–P5: итоговые вердикты —
`inconclusive` с явными причинами (см. §5); полётные профили `src/fc_sitl/fc_parity.c`,
`fc_parity_bf_defaults.h`, `presets/drone_*.json` и golden/MSP-фикстуры **не менялись**
(интеграция — отдельная задача T-002-pid-fix). Сырые логи в git не коммитились.

## 1. Краткий вывод

- Прочитаны новые логи сборки `270101-112224-main` (коммит `01802dea1bbe`):
  11 протокольных папок → **15 полётных сегментов** и 18 папок `not_in_protocol` → **23 сегмента**.
- Новая сборка использует тот же baseline-профиль round4, что T-224 и текущие
  `fc_parity.c` / `fc_parity_bf_defaults.h`: профиль, записанный в BBL-заголовках всех
  проверенных сессий, **совпал с θ0** (P/M/I/D/FF/D_MIN/TPA/AG/фильтры/лимиты), расхождений нет.
- При первичном прогоне найдены и исправлены реальные дефекты `logio`/`metrics`/`plant`/
  `evaluator`/`pipeline` (полный список — §4), в частности: масштаб setpoint BBL (×10 при
  `high_resolution=1`), знаки setpoint в sensor frame, двойной сдвиг multi-block времени,
  отсутствие выравнивания BBL↔CSV (BBL стартует ~0.121 с после ARM), нормализация моторов BBL,
  потеря второго сегмента `flight_2.*`, OCV-просадка вместо сравнения с максимумом сессии,
  неверный микшер/авторитет offline-модели (нулевой авторитет на 0/100 % газа), 1 кГц вместо
  8 кГц петли BF, отсутствие лимита тока/anti-gravity/TPA/D_MIN/windup в оценщике,
  выбор «первых 6 с» сценария вместо активного окна, deadlock поиска при проваленных
  ограничениях baseline и исчерпание бюджета 40 оценок на первых параметрах.
- После исправлений offline-модель совпадает с логами в пределах mismatch-критериев
  (`model_log_mismatch=[]` на всех 5 дронах), конфликты дескриптора отсутствуют,
  P0/P1/P5 пройдены. Кандидаты получены для всех 5 дронов, но вердикты `inconclusive`:
  * 3": `j_improvement_insufficient` (J 6.90 → 6.829, −1.03 % при пороге 2 %);
  * 5F: `holdout_j_worse`, `j_improvement_insufficient` (J 6.90 → 6.811);
  * 7LR: `hard_constraints_failed` (holdout `H9_rebound_growth`), `holdout_j_worse`
    (J 7.60 → 7.412, −2.47 % на validation);
  * 5R: `holdout_j_worse` (J 7.60 → 7.077, −6.88 %);
  * 7R: `hard_constraints_failed` (holdout `H8_peak_growth`), `holdout_j_worse`,
    `j_improvement_insufficient` (J 6.90 → 6.801).
- Кандидаты сохранены в `docs/acceptance/T-225-pid-fix/candidates/` и как таблица дельт
  `deltas.md`/`deltas.json`; отчёты `pid_algorithm_v2` (JSON+MD, baseline и full) — в `reports/`.

## 2. Логи: инвентаризация, протокол, аномалии

Источник (read-only): `output/build/270101-112224-main/windows-x64/output/logs` (в `.gitignore`,
не коммитится). Метаданные: `backend=betaflight`, `sample_rate_hz=1000`, `tick_rate_hz=8000`,
`app_version=0.1.0`, `git_commit=01802dea1bbe`, `closed=true`, `limit_reached=false`;
отсутствуют `role`, `profile_version`, `build_sha256`, `manifest.json`; `preset` указывает на
`presets/drone_*.json` (имя пресета = дрон). `01802dea1bbe` — предок `bc55483`; `git diff`
между ними по `fc_parity.c`/`fc_parity_bf_defaults.h`/`presets/`/T-224 профилям/tooling пуст.

| Дрон | Папок | Сегментов (полётов) | Роли (train / validation / holdout) |
|---|---:|---:|---|
| 3" cinewhoop | 3 | 3 | 101310 / 101414 / 101140 |
| 5" freestyle | 2 | 3 | 102706-s1 / 102706-s2 / 101545 |
| 7" longrange | 2 | 3 | 103456-s1 / 103248 / 103456-s2 |
| 5" racing | 2 | 3 | 103957-s2 / 103957-s1 / 103702 |
| 7" racing | 2 | 3 | 104542-s1 / 104355 / 104542-s2 |

- Роли назначены **детерминированно по длительности armed-полёта** (самый длинный сегмент —
  validation, второй — holdout, оставшийся — train); метрики качества/кандидаты при этом
  не использовались. Роли зафиксированы в `log_inventory.json` (и в `roles.json` временного
  входа пайплайна вне git).
- 5 папок имеют 2 сегмента (`flight.csv` + `flight_2.csv`, `end_reason=restart` у первого);
  второй сегмент — отдельный полёт с `t_ms_origin=ARM`. Ранее `logio` его терял.
- Протокол не строгий: часть сессий неполные/с авариями (таблица ниже, подробности —
  `not_in_protocol.json`, `summary.json`, `reports/*-baseline.{json,md}`).
  - 3": все 3 полёта завершены `disarm`, без crash/overflow; длительности 60.4–83.7 с,
    богатые step/release-события (62–93 события на сессию).
  - 5F: `101545` — `exit_flight` после crash/respawn, 348 overflow-строк (0.43 %);
    `102706-s1` — `restart`, газ ограничен ≤1544 мкс (неполная протокольная сессия);
    `102706-s2` — полный `disarm`, 93.4 с.
  - 7LR: `103456-s1` — `restart`, 12.5 с, только throttle sweep (0 step/release-событий);
    `103248` — 119 с, multi-block BBL (блоки с разрывом ~6.2 с в crash/respawn), `disarm`;
    `103456-s2` — 61.6 с, `disarm`.
  - 5R: `103957-s1` — `restart`, crash/respawn, overflow 71 строка; `103957-s2` — 64.4 с,
    `disarm`; `103702` — 83.8 с, `disarm`.
  - 7R: `104542-s1` — `restart`, 19.1 с, газ ≤1756 мкс; `104355` — 96.6 с, `disarm`;
    `104542-s2` — 71.6 с, `disarm`.
- `not_in_protocol` (18 папок, 23 сегмента; только диагностика/обобщение, в baseline-роли не
  смешивались): 3" — 5/5, 5F — 4/6, 7LR — 3/5, 5R — 4/5, 7R — 2/2 (папок/сегментов).
  Много crash/respawn/overflow; медианные step OS 27–45 %, rebound 9–35 %,
  top_sat_high 0.74–0.99, I/PID-sum near-limit до 0.012/0.053, overflow-строк 169–1625
  на дрон (см. §6).

## 3. Воспроизводимый вход и провенанс

- Вход пайплайна подготовлен во временном каталоге (вне git:
  `C:\Users\Kot\AppData\Local\Temp\gigatool\t225\inputs\<drone>`): `descriptor.json` (L2 из
  T-224), `profile.json` (baseline round4 T-224), `sessions/` (hardlink-копии исходных файлов
  без изменения) + `sessions/roles.json`. Исходные логи не изменялись.
- `logio` поддерживает multi-segment: сегмент получает id `<folder>-sN`, per-segment
  `end_reason`/`closed`/rows/duration из `segments_detail`; `roles.json` (или `meta.role`/
  `meta.segment_roles`) задаёт роли; источник роли фиксируется в отчёте (`role_source`).
- Проверка baseline-профиля: из BBL-заголовка извлекается снимок профиля (PID/D_MIN/FF/TPA/
  AG/фильтры/лимиты) и сверяется с θ0 (`provenance.profile_header_check`). На всех 5 дронах
  `matched=true`; расхождений с T-224/`fc_parity.c` нет.
- Провенанс сессий: SHA-256 дескрипторов/профилей/файлов логов и список ролей —
  `log_inventory.json`; предупреждения о недостающих полях meta (`missing_profile_version`,
  `missing_build_sha256`, `missing_manifest`) сохранены в `sessions.items[].provenance_warnings`.

## 4. Найденные дефекты алгоритма/оценщика и исправления

Версии: `pid_algorithm_v2`, детекторы `pid_detectors_v2.2`, модель растения `pid_plant_v2.2`,
оценщик `pid_offline_model_v2.2`, загрузчик `pid_logio_v2.2`. Классовых ветвлений нет,
только Python stdlib, пороги PASS/ограничений не ослаблялись.

### 4.1. Загрузка/нормализация логов (`tools/pid_tuning/logio.py`)

1. **Setpoint BBL не масштабировался** при `blackbox_high_resolution=1`: реальные BBL хранят
   `setpoint` в °/с × 10 (и `rcCommand` — мкс × 10). Без `/10` step OS был ~0 %, tracking RMS
   ~1000 °/с. Исправлено делением на `10^high_res`.
2. **Знак setpoint**: BBL setpoint хранится в BF sensor frame, как и `gyroADC`; знаки
   pitch/yaw не применялись (`gyro_sign=(1,-1,-1)`). Теперь к setpoint применяется тот же
   `gyro_sign`; `sign_correction` на реальных логах стал `[1,1,1]`.
3. **Multi-block BBL**: время блока сдвигалось дважды (внутри блока и добавлением длительности
   блока), из-за чего 119-секундная сессия 7LR превращалась в 173 с. Теперь используется общая
   абсолютная шкала времени FC с сохранением разрывов между блоками (при откате часов —
   монотонный сдвиг).
4. **Выравнивание BBL↔CSV**: BBL стартует примерно через 0.121 с после ARM (CSV `t_ms` от
   ARM). Добавлена детерминированная оценка сдвига по корреляции |gyro| (поиск по сетке,
   затем уточнение); на всех реальных сессиях получено `bbl_csv_offset_s=0.121`. Каналы BBL
   интерполируются на сетку CSV с учётом разрывов (вне покрытия/в разрывах — NaN, без
   линейной интерполяции через пропуски); строки с NaN setpoint исключаются из clean-сегментов.
5. **Моторы BBL**: было `(pwm - minthrottle)/(maxthrottle - minthrottle)` (0..1), а контракт
   CSV `motor_cmd` = `(pwm - 1000)/1000` (idle 1070 мкс → 0.07). Из-за ошибки `bottom_sat`
   считался по idle как по нулю. Исправлено на `(pwm-1000)/1000` с порядком BF→контракт
   FR,RL,FL,RR; проверено регрессией против CSV (slope 0.00100, intercept −0.9985).
6. **Multi-segment**: `flight_2.csv/.bbl` игнорировались. Теперь `load_sessions_dir` разворачивает
   сегменты в отдельные сессии (`<folder>-sN`), поддерживает `roles.json`, per-segment
   `end_reason`/`closed`/provenance и предупреждения.
7. **Провенанс**: добавлено извлечение профиля из BBL-заголовка и сверка с θ0.

### 4.2. Метрики и физика (`metrics.py`, `plant.py`)

8. **Просадка АКБ**: `sag_p99` считалась относительно максимума напряжения сессии, т.е.
   смешивала IR-просадку с расходом SoC (на 6S сессиях давало 3–4 В вместо ~1.2–1.8 В) и
   вызывала ложные `descriptor_conflict_sag`. Теперь при наличии `soc` и OCV-кривой дескриптора
   просадка считается как `OCV(SoC)·S − vbat` (с проверкой согласованности по низким токам;
   для синтетики/без SoC — fallback на максимум сессии). В `plant` добавлено
   `r_dynamic_ohm` (середина между DC `r0` и переходным `r0+r1+r2`) для cross-check по `ibat_p99`;
   на реальных логах конфликтов нет.
9. **NaN/сегменты**: `soc`/`cell_v_min` сохраняются в сегментах; строки с NaN setpoint
   исключаются из clean; PSD quiet-окна не считают NaN «тихими»; PID-sum/I пропускают
   строки с NaN PID-термов; `combine_metrics` переносит `sag_reference`.

### 4.3. Offline-оценщик (`evaluator.py`, `config.py`)

10. **Микшер/авторитет**: прежний `headroom = 2·min(thr, 1−thr)` давал нулевой авторитет при
    0 % и 100 % газа (в логах газ часто 2000 мкс) → гироскоп «стоял», I-term накапливался до
    limit, затем срыв в автоколебания (tracking corr −0.79, rebound 92 %). Реализован микшер BF
    4.5.1 (scaled PID sums, airmode-off scaling 0.5+thr, нормализация range, throttle shift,
    clamp моторов) и проекция фактических моторов обратно на оси.
11. **Частота петли**: дискретный расчёт на 1 кГц не соответствовал 8 кГц BF и был неустойчив;
    добавлены субшаги на `tick_rate_hz` (до 8) с фильтрами gyro/Dterm на частоте субшага,
    выходные массивы — на сетке лога (1 кГц).
12. **Лимит тока**: модель выдавала 514 А на 7R (лог: 160 А, ограничение ESC/АКБ) →
    `model_log_mismatch`. Ток ограничивается `i_limit_burst` из дескриптора; расчёт по среднему
    мотору; просадка — по `r_total`.
13. **Не моделировались**: `iterm_windup_pct` (dyn_ci), yaw-множитель I ×2.5, TPA по
    breakpoint/low-rate (BF semantics), anti-gravity (`gain`/`p_gain`/`cutoff`, P-boost и
    I-accelerator при изменении газа), D_MIN-модуляция D. Всё добавлено; `d_min` теперь влияет
    на оценку (раньше был в поиске, но игнорировался).
14. **Сценарий**: `build_scenario` брал первые 6 с сессии (часто ховер/дизарм/конец полёта).
    Теперь выбирается детерминированное непрерывное armed-окно максимальной активности
    (`|Δsetpoint| + 0.5·|Δthrottle|`), не пересекающее разрывы/дизарм.

### 4.4. Пайплайн/поиск (`pipeline.py`)

15. **Дефициты**: считались по train вместо validation (research §5.7); теперь validation с
    fallback на train; `physically_limited` использует validation-метрики.
16. **Authority**: максимальная мгновенная производная setpoint давала ложные ratios (5.47–8.35
    из-за единичных сэмплов); используется p99.5 по armed-строкам с конечным setpoint
    (raw_max сохранён в отчёте).
17. **Deadlock ограничений**: если baseline сам нарушает hard-constraint, координатный спуск
    отклонял все кандидаты, даже улучшающие нарушение. Добавлен `_fails_acceptable`: новый
    код fail запрещён, по общим fail-кодам нарушение не должно расти; абсолютные пороги и
    финальный PASS не изменены (PASS по-прежнему требует 0 fail).
18. **Бюджет поиска**: 40 оценок тратились на линейный поиск первых параметров (P_D/D_MIN_TPA),
    семейства FF/I_relax/AG не исследовались. Добавлен детерминированный coarse-проход по
    границам ±bound (первая улучшающая сторона принимается) с последующим fine-проходом
    оставшимся бюджетом; границы всегда считаются от θ0; `max_evals` остался ≤40.
19. **Провенанс/роли**: отчёт содержит `role_source`, `segment_index`, `end_reason`,
    `bbl_csv_offset_s`, `provenance.profile_header_check`, `logio_version`.

### 4.5. Тесты

`tests/tooling/test_pid_tuning.py` расширен с 145 до 163 проверок: BBL high-res (gyro/setpoint/rc/
моторы), multi-segment + `roles.json`, OCV-просадка и fallback, выбор активного окна сценария,
допустимость улучшения при проваленном baseline, сверка профиля с BBL-заголовком.

## 5. Результаты по 5 дронам

Метрики baseline — по реальным логам validation-сессии; метрики кандидата — по offline-модели
(не полёт!). Все `model_log_mismatch=[]`, `profile_header_check.matched=true`,
descriptor-конфликтов нет, P0/P1/P5 — PASS.

| Дрон | Вердикт / причины | J val (base→cand) | Δ параметров (baseline→кандидат) |
|---|---|---:|---|
| 3" cinewhoop | `inconclusive`: `j_improvement_insufficient` | 6.90 → 6.829 (−1.03 %) | P0 45→51.75, P1 48→55.2, D1 70→59.5, I1 64→70.4, I2 14→12.6, D_MIN1 58→56.55 |
| 5" freestyle | `inconclusive`: `holdout_j_worse`, `j_improvement_insufficient` | 6.90 → 6.811 (−1.29 %) | P0 36→41.4, P1 38→38.95, FF0 104→119.6, I0 66→59.4, D_MIN0 42→46.2, AG 60→51 |
| 7" longrange | `inconclusive`: `hard_constraints_failed` (`H9_rebound_growth` на holdout 10.61→11.63 %), `holdout_j_worse` | 7.60 → 7.412 (−2.47 %) | P0 50→57.5, P1 52→59.8, FF0 130→110.5, I0 90→81, AG 65→55.25, D_MIN0 37→36.075, TPA 32→32.5 |
| 5" racing | `inconclusive`: `holdout_j_worse` | 7.60 → 7.077 (−6.88 %) | P0 34→36.55, P1 36→41.4, P2 56→64.4, D0 56→47.6, FF0 100→85, I0 62→68.2, AG 55→63.25, gyro_lpf1_max 500→400, dterm_lpf1_max 150→135 |
| 7" racing | `inconclusive`: `hard_constraints_failed` (`H8_peak_growth` на holdout 83.95→86.27), `holdout_j_worse`, `j_improvement_insufficient` | 6.90 → 6.801 (−1.44 %) | P0 47→48.175, P1 49→56.35, D1 60→51, FF0 108→124.2, FF1 112→128.8, I1 82→90.2, I2 18→16.2, D_MIN1 46→42.55, AG 45→51.75 |

Baseline validation (логи) и candidate validation (модель) — ключевые метрики:

| Дрон | Логи val: step OS %, rebound %, track RMS, satHigh, I near, sag В, Ipeak А | Модель cand val: OS %, rebound %, track RMS, satHigh, I near, sag В, Ipeak А |
|---|---|---|
| 3" | 45.0 / 28.0 / 43.4 / 0.965 / 0.0087 / 1.24 / 118.8 | 50.0 / 47.2 / 15.7 / 0.950 / 0 / 1.075 / 71.5 |
| 5F | 51.6 / 25.4 / 41.2 / 0.900 / 0.0044 / 1.33 / 116.9 | 40.6 / 20.5 / 11.0 / 0.763 / 0 / 1.193 / 117.0 |
| 7LR | 32.2 / 15.3 / 58.8 / 0.917 / 0.0169 / 3.97 / 59.9 | 41.9 / 20.3 / 25.1 / 0.949 / 0 / 3.319 / 59.9 |
| 5R | 45.4 / 14.9 / 49.1 / 0.910 / 0.0024 / 1.61 / 129.9 | 57.0 / 5.7 / 14.5 / 0.786 / 0 / 1.321 / 130.0 |
| 7R | 42.0 / 27.1 / 36.3 / 0.981 / 0 / 1.78 / 160.0 | 74.4 / 12.8 / 14.9 / 0.916 / 0 / 1.344 / 160.0 |

Что это значит: кандидаты — рабочие гипотезы для T-002/re-fly, а не подтверждённый тюн.
Основные препятствия подтверждению: (а) offline-модель по-прежнему даёт заметно меньший
tracking RMS и другую форму rebound/step, чем реальные логи (хотя формально проходит
`model_log_mismatch`); (б) holdout-сценарий (другое окно/сессия) реагирует на кандидата
иначе, чем validation — на 4/5 дронов J на holdout хуже, у 7LR/7R возникают hard-fail
H9/H8; (в) на 3"/5F/7R выигрыш J на validation меньше требуемых 2 %; (г) 5R validation
содержит реальный узкополосный пик 17.58 Гц (PSD ratio 10007, prominence 51; тихие окна),
которого модель не воспроизводит.

## 6. `not_in_protocol`: диагностика симптомов (не смешивалось с baseline)

| Дрон | Папок/сегментов | Длит., с | Overflow-строк | Сессий с аномалиями | Step OS мед., % | Rebound мед., % | Track RMS мед. | satHigh мед. | I near мед. | PID-sum near мед. | sag мед., В |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 3" | 5/5 | 214.0 | 169 | 3 | 38.3 | 9.1 | 33.9 | 0.969 | 0.0117 | 0.024 | 1.54 |
| 5F | 4/6 | 177.3 | 883 | 5 | 45.1 | 11.6 | 62.0 | 0.754 | 0 | 0.012 | 1.47 |
| 7LR | 3/5 | 162.6 | 696 | 5 | 31.4 | 10.3 | 54.2 | 0.742 | 0.0067 | 0.037 | 3.69 |
| 5R | 4/5 | 144.0 | 1625 | 5 | 40.3 | 24.9 | 54.7 | 0.766 | 0 | 0.014 | 1.80 |
| 7R | 2/2 | 152.2 | 479 | 2 | 27.3 | 35.0 | 81.5 | 0.987 | 0.0043 | 0.053 | 5.20 |

Симптомы PO (отскоки/осцилляции/дёргания при резком газе) подтверждаются: высокие step OS
(27–52 %), rebound (9–35 %), высокая доля насыщения моторов на высоком газе (0.74–0.99),
частые overflow/аномалии, у 5R — выраженный пик 17.6 Гц в тихих окнах, у 7LR/7R — заметное
I-насыщение (до 1.7 %). Все эти метрики — baseline-симптомы; кандидаты на реальных логах
не проверены (нужен re-fly).

## 7. «max current: 0A» и телеметрия после дизарма (факты для T-003-pid-fix)

Проверены все 38 CSV-сегментов (29 сессий: 11 протокольных + 18 not_in_protocol):
- строк с `ibat == 0` — **0** (и в armed, и во всех строках); сессий с максимальным током 0 —
  **0**; во всех сессиях максимум тока > 0 (0.3…160 А);
- в **22** сессиях (сегментах) после дизарма `ibat` не обнуляется (остаётся последним
  значением, напр. 16.6 А на 3", 58.5 А на 5F, 159.95 А на 7R) — телеметрия «заморожена»;
- **15** сегментов заканчиваются без строки дизарма (`armed=1` в последней строке; причины
  `restart`/`exit_flight`/обрыв по лимиту строк), т.е. `armed`-строка не всегда фиксирует
  disarm.
Признаков именно «max current: 0A» в самих CSV нет; факт — некорректная/замороженная
`ibat`/`vbat` после дизарма и отсутствие disarm-строки в части сессий. Это относится к
T-003-pid-fix, а не к алгоритму тюнинга.

## 8. Ограничения и открытые вопросы

1. **Кандидаты не подтверждены полётом**: все вердикты `inconclusive`; требуется re-fly
   кандидатов (≥3 сессии на дрон, свежая батарея) и повторный `analyze` на новых логах
   (T-225-pid-final / T-002-pid-fix). Профили `fc_parity.*`/пресеты не менялись сознательно.
2. **Offline-модель** — упрощение: не моделирует полную 2-ступенчатую фильтрацию/шум
   SITL/RPM-фильтры/винтовые возмущения и реальный пик 17.6 Гц (5R); tracking RMS модели
   11–25 °/с против 36–59 °/с в логах. Рекомендация: либо калибровать модель по baseline-логам
   (fit alpha_max/демпфирование/шум), либо валидировать кандидатов через реальный BF SITL/re-fly;
   в текущем виде модель годится для ранжирования, но не для PASS.
3. **Holdout**: на 4/5 дронов J на holdout хуже, у 7LR/7R — hard-fail; вероятно, кандидаты
   переобучены на одно validation-окно. Рекомендация: multi-window validation (несколько окон
   одной validation-сессии) и/или проверка устойчивости кандидата к смене окна/сессии до
   финального выбора; без использования holdout в поиске.
4. **Неполные сессии**: `103456-s1` (7LR) — только sweep; `102706-s1` (5F) — низкий газ;
   `104542-s1` (7R) — низкий газ. Роли назначены по длительности; train для 7LR не содержит
   step-событий (дефициты считаются по validation — исправлено).
5. **Масштаб/провенанс**: в meta нет `role`/`profile_version`/`build_sha256`/`manifest.json`;
   провенанс подтверждён по BBL-заголовкам (совпадение θ0) и `git_commit`, но для будущих
   серий просьба заполнять эти поля (см. T-224 t225-log-request.md).
6. **P6** (интеграция профилей) — pending (T-002-pid-fix); golden/MSP-фикстуры не трогались.

## 9. Выполненные проверки

- `python tests/tooling/test_pid_tuning.py --repo-root . --tool tools/pid_tune.py --workdir <tmp>`
  — **163 проверки, 0 fail** (время 117,5 с на Windows/Python 3.12.4).
- `python tools/pid_tune.py analyze` — baseline (`--search none`) и full для всех 5 дронов;
  отчёты в `reports/`; `model_log_mismatch=[]`, `profile_header_check.matched=true`.
- Детерминизм JSON при `PYTHONHASHSEED=1` и `PYTHONHASHSEED=987`: `analyze --search none` для 3"
  дал одинаковый SHA-256 `7fc780d17946292214fd33f8bfd2ebec4a4dd2440c75963c11194a235b7bd821`.
- `python tools/check_mojibake.py` — OK; `git diff --check` — OK.
- C-код не менялся; сборка/ctest не требовались (см. ограничения задачи).

## 10. Артефакты

- `docs/acceptance/T-225-pid-fix.md` — этот документ.
- `docs/acceptance/T-225-pid-fix/summary.json` — вердикты, критерии, J, дефициты, метрики,
  сессии, провенанс.
- `docs/acceptance/T-225-pid-fix/log_inventory.json` — инвентаризация/роли/SHA-256 логов и
  провенанс дескрипторов/профилей.
- `docs/acceptance/T-225-pid-fix/not_in_protocol.json` — диагностика 18 сессий вне протокола.
- `docs/acceptance/T-225-pid-fix/candidates/drone_*.json` — 5 кандидатов профиля (полный BF
  профиль; unconfirmed).
- `docs/acceptance/T-225-pid-fix/deltas.md` / `deltas.json` — таблица дельт baseline→кандидат.
- `docs/acceptance/T-225-pid-fix/reports/<preset>-{baseline,full}.{json,md}` — отчёты
  `pid_algorithm_v2`.
- `tools/pid_tuning/*`, `tools/pid_tune.py` (версии v2.2), `tests/tooling/test_pid_tuning.py`.
- Обновлены `docs/handoff/pid_tuning.md` (раздел T-225-pid-fix) и `docs/perf/pid_tuning.md`.
