# T-212 — парная проверка CR↔BF на автоматических полётных сценариях (autotest)

**Дата:** 2026-12-28  
**База:** `main` `585c86f`  
**Ветка/PR:** `task/T-212-paired-autotest-parity`, PR #235 (открыт, не слит), коммит фикса `9187cad`

## 1. Условия и сборки

- **Финальная сборка для исходной парной проверки (без изменений):**
  `output/build/261228-092021-main/windows-x64`
  - CR: `cleanroom/mt_app.exe`, SHA-256 `01D1A0A60B16E72D8F925F52244486B0676A61325886E7D8C56E748EFF263F05`
  - BF: `betaflight/mt_app.exe`, SHA-256 `97237A4C8729A22F1D9F710D78505DB05965443D86305B18BAE659C0034546F3`
  - `meta.git_commit` логов: `585c86f8bb40`.
- **Повторный прогон после фикса (ветка `task/T-212-paired-autotest-parity`):**
  - CR: `build/windows-clangcl-cleanroom/mt_app.exe`, SHA-256 `0B41EF8D1E698134C1542E43D024D68BD979335E6D68348AAD3E4C33D78056FB`
  - BF: `build/windows-clangcl/mt_app.exe`, SHA-256 `7E24ECB972FB5C8C7D7D0CBD904F97DD83877A5BE721CFBF7CD51117C497006B`
  - `meta.git_commit` в логах остался `585c86f8bb40` (инкрементальная сборка не перегенерировала version-заголовок); наличие фикса подтверждено поведением (`FC_REARM`, `armed 0→1`) и регрессионным тестом, который падает на старом BF `585c86f` и проходит на исправленном.
- **Режим:** НЕ headless, окно/GL 640×360, `--vsync 0`, `--input synthetic`, `--start-flight --autotest --no-save`, уровень `levels/bando/bando.mtlvl`.
- **Матрица:** 5 моделей × 2 сценария × 2 backend = 20 пар (40 запусков на сборку):
  - сценарии: `autotest-axes` (1900 кадров, ~27.1 с до disarm) и `autotest-acro` (3000 кадров, ~43.6 с);
  - модели/пресеты: `3"` (`drone_3_cinewhoop.json`), `5F` (`drone_5_freestyle.json`), `5R` (`drone_5_racing.json`) — `--throttle-us 1242`; `7LR` (`drone_7_longrange.json`), `7R` (`drone_7_racing.json`) — `--throttle-us 1380`;
  - имена тестов: `{axes,acro}_{3,5F,5R,7LR,7R}_bando`.
- **Команда запуска (шаблон, одинаковые входы для BF/CR):**
  ```powershell
  & "<build>\<backend>\mt_app.exe" --start-flight --autotest --input synthetic `
    --no-save --vsync 0 --width 640 --height 360 `
    --scenario autotest-axes --frames 1900 --throttle-us 1242 `
    --preset "<build>\<backend>\presets\drone_5_racing.json" `
    --level "<build>\<backend>\levels\bando\bando.mtlvl" `
    --flight-log="<out>\<test>\<backend>"
  ```
  Полная матрица запускалась временным раннером (та же логика проверок, что `scripts/run_autotest_flights.py`; в репозиторий не коммитился). Для базового `axes_5R` также проверен штатный `scripts/run_autotest_flights.py --build-root output\build\261228-092021-main\windows-x64 --out output\parity-t212-autotest-261228 --only axes_5racing_bando`.
- **Результаты/логи (вне каталогов сборок, gitignored):**
  - до фикса: `output/parity-t212-autotest-261228/` (`manifest.json` `all_ok=true`, 20 runs);
  - после фикса: `output/parity-t212-autotest-261228-fixed/` (`manifest.json` `all_ok=true`, 20 runs);
  - сравнения: `output/parity-t212-autotest-261228/compare_replay_logs.json`, `output/parity-t212-autotest-261228-fixed/compare_replay_logs.json`, `analysis_pairs.json` в каждом каталоге, `compare_flight_parity_fast.json` в каталоге после фикса.
- **Валидация логов:** во всех 80 запусках (40 до + 40 после) `rc=0`, `sessions=1`, `autotest=true`, CSV `# autotest=1`, `closed=true`, `rows_total = rows CSV > 100`, у BF есть `.bbl`, у CR `.bbl` отсутствует; `status_ok=true` и `low_peak_runs=0` во всех 20 парах до и после (`scripts/compare_replay_logs.py`).

## 2. Найденный и исправленный дефект T-212 (rearm в autotest)

**Дефект:** в autotest-ветке `app_inject_frame_hid` (`src/app/mt_app.c`) не удерживался низкий газ на окне синтеза AUX low→high после crash/respawn, в отличие от общего HID-пути (`rearm_low_until + 800` тиков). BF требует низкий газ (mincheck) в момент AUX low→high, поэтому после crash/respawn BF оставался disarmed (`FC_REARM` отсутствовал, `armed=1` не возвращался), тогда как CR продолжал полёт:
- в логе BF `end_reason=exit` и длительность/строки на 3783 мс (axes) или 5616 мс (acro) больше; `crashes BF=1` против `CR до 22`, overflow у BF 0 против CR до 998;
- полный diff RMS после краша раздувался из-за того, что BF дальше не летел, а CR продолжал маневрировать/падать.

**Исправление (`[T-212]`, коммит `9187cad`):**
- `src/app/mt_app.c`: в autotest-ветке добавлено удержание `rc[2] = 1000u` при `ctx->force_disarm_active && ctx->sim.fc_tick < ctx->rearm_low_until + 800ull` (до конвертации RC в raw), как в общем HID-пути.
- `tests/tooling/test_flight_log_e2e.py`: headless-регрессия `autotest-axes` (800 кадров, 5R, bando): `CRASH count=1`, `RESPAWN count=1`, `FC_REARM`, `flog_saved=1`, `closed=true`, переход `armed 0→1` после respawn и событие `rearm`. Тест проходит на CR/BF после фикса и падает на старом BF `585c86f` (`FC_REARM missing`, нет перехода 0→1).
- **Проверки фикса:** сборка CR/BF PASS; ctest `flight_log_e2e`, `mt_app_e2e`, `mt_app_smoke` — CR 3/3 PASS, BF 3/3 PASS; `compare_flight_parity.py --fast` (CR↔BF) — `cases=37 checks_passed=515 n/a=0 LevelA_fails=0 LevelB_fails=0`; `check_mojibake.py` OK (828 файлов); `git diff --check` чисто. Публичные заголовки, ADR, валидаторы и пороги crash/overflow не менялись.

## 3. Парная проверка: статусы, длительности, события, RC/t_ms

Сравнение `scripts/compare_replay_logs.py` (нормализованный статус `x & 0x81`, overflow по биту `0x80`, `low_peak_runs`). В таблице `BF/CR`; RMS — diff RMS вектора гироскопа CR−BF до первого crash (всего по паре) и за всю сессию.

### 3.1 До фикса (`output/build/261228-092021-main/windows-x64`)

| Тест | Длительность BF/CR, мс | Строки BF/CR | end BF/CR | Crash BF/CR | Overflow BF/CR | pre-crash RMS, dps | full RMS, dps | status_ok |
|---|---:|---:|---|---:|---:|---:|---:|---|
| acro_3_bando | 49216/43616 | 49217/43617 | exit/disarm | 1/1 | 0/0 | 0.26 | 44.45 | true |
| acro_5F_bando | 49216/43600 | 49217/43601 | exit/disarm | 1/2 | 0/50 | 0.05 | 70.43 | true |
| acro_5R_bando | 49216/43600 | 49217/43601 | exit/disarm | 1/1 | 0/0 | 0.02 | 36.83 | true |
| acro_7LR_bando | 49216/43600 | 49217/43601 | exit/disarm | 1/22 | 0/647 | 0.02 | 397.05 | true |
| acro_7R_bando | 49216/43600 | 49217/43601 | exit/disarm | 1/20 | 0/998 | 0.01 | 406.30 | true |
| axes_3_bando | 27100/27100 | 27101/27101 | disarm/disarm | 0/0 | 0/0 | 1.11 | 1.11 | true |
| axes_5F_bando | 27100/27100 | 27101/27101 | disarm/disarm | 0/0 | 75/75 | 77.67 | 77.67 | true |
| axes_5R_bando | 30883/27100 | 30884/27101 | exit/disarm | 1/1 | 348/375 | 0.03 | 199.24 | true |
| axes_7LR_bando | 30883/30883 | 30884/30884 | exit/exit | 1/5 | 250/267 | 0.46 | 182.03 | true |
| axes_7R_bando | 30883/27100 | 30884/27101 | exit/disarm | 1/4 | 56/200 | 0.08 | 102.03 | true |

До фикса у 7/10 пар длительность/строки/`end_reason` не совпадали; RC-оси и `t_ms` при этом совпадали побайтно (max diff 0 мкс, кроме `acro_3` throttle 1 мкс), `status_ok=true`, `low_peak=0` у всех.

### 3.2 После фикса (`task/T-212-paired-autotest-parity`, `9187cad`)

| Тест | Длительность BF/CR, мс | Строки BF/CR | end BF/CR | Crash BF/CR | Overflow BF/CR | pre-crash RMS, dps | full RMS, dps | status_ok |
|---|---:|---:|---|---:|---:|---:|---:|---|
| acro_3_bando | 43600/43600 | 43601/43601 | disarm/disarm | 1/1 | 0/0 | 0.26 | 28.89 | true |
| acro_5F_bando | 43600/43600 | 43601/43601 | disarm/disarm | 2/1 | 0/50 | 0.05 | 67.13 | true |
| acro_5R_bando | 43600/43600 | 43601/43601 | disarm/disarm | 1/1 | 0/0 | 0.02 | 5.73 | true |
| acro_7LR_bando | 43600/43600 | 43601/43601 | disarm/disarm | 5/19 | 73/691 | 0.02 | 398.83 | true |
| acro_7R_bando | 43600/43600 | 43601/43601 | disarm/disarm | 12/19 | 264/1315 | 0.01 | 420.22 | true |
| axes_3_bando | 27100/27100 | 27101/27101 | disarm/disarm | 0/0 | 0/0 | 1.11 | 1.11 | true |
| axes_5F_bando | 27100/27100 | 27101/27101 | disarm/disarm | 0/0 | 75/75 | 77.67 | 77.67 | true |
| axes_5R_bando | 27100/27100 | 27101/27101 | disarm/disarm | 1/1 | 419/373 | 0.03 | 114.05 | true |
| axes_7LR_bando | 30883/30883 | 30884/30884 | exit/exit | 5/5 | 414/267 | 0.46 | 131.26 | true |
| axes_7R_bando | 27100/27100 | 27101/27101 | disarm/disarm | 4/4 | 244/202 | 0.08 | 101.37 | true |

После фикса:
- длительность, число строк, `closed=true` совпадают во всех 10 парах; BF и CR оба делают `FC_REARM` после respawn (в логах BF/CR появились `armed 0→1` и событие `rearm`);
- `status_ok=true` во всех 10 парах (armed/overflow контракт), `low_peak_runs=0` во всех сессиях; `armed_bit_mismatch=0`; overflow-серии имеют пик ≥0.98 FSR (не маскировались);
- **RC/t_ms:** оси roll/pitch/yaw совпадают побайтно во всех 10 парах (`axes_max_abs_diff_us=0`), `t_ms_max_diff=0`; throttle отличается только в окнах синтеза низкого газа rearm (`throttle_max_abs_diff_us` 0–630 мкс, т.к. момент crash у BF/CR отличается на 5–18 мс, и окно `rearm_low_until` привязано к своему crash); это ожидаемое следствие синтеза AUX low→high, не расхождение сценария;
- first crash BF/CR: `acro_3 6921/6936`, `acro_5F 4190/4165`, `acro_5R 3516/3509`, `acro_7LR 3586/3578`, `acro_7R 2672/2667`, `axes_5R 4167/4184`, `axes_7LR 7826/7793`, `axes_7R 6247/6236` мс — расхождение 5–18 мс (1 тик/численный дрейф до контакта);
- **Pre-crash RMS 0.01–1.11 dps** в 9/10 пар (отличный паритет до первого события). Исключение `axes_5F` (0 крашей, crash-события нет): оба борта одновременно получают impact/overflow `0x80` (75 сэмплов, 3198–3272 BF / 3225–3299 CR, сдвиг 27 мс); до 3100 мс diff RMS `0.04 dps`, первое расхождение >1 dps на 3196 мс, до первого overflow (0–3197 мс) RMS `33.17 dps` из-за 2 мс самого удара. Это impact-окно, а не ошибка PID; `pre-crash` метрика без crash-события включает удар.
- **Full RMS** после фикса: 1.11 (`axes_3`), 5.73 (`acro_5R`), 28.89 (`acro_3`), 67.13 (`acro_5F`), 77.67 (`axes_5F`), 101.37 (`axes_7R`), 114.05 (`axes_5R`), 131.26 (`axes_7LR`), 398.83 (`acro_7LR`), 420.22 (`acro_7R`). После первого impact/краша траектории расходятся хаотически; в длинных acro 7" CR получает 19 крашей против 5/12 у BF (CR чаще остаётся в контакте/падает). Это остаточный физический/численный дрейф после impact/respawn; валидаторы и пороги не ослаблялись, метрики не подгонялись.

## 4. Токи, насыщение моторов и лимиты 5R/7R

Метрики по armed-строкам CSV; `mean active` = `rc_t > 1100 мкс`, `mean pre-crash` = до первого краша; `sat` = доля armed-строк, где `min(m) <= 0.02` или `max(m) >= 0.98`. В autotest-сценариях газ не поднимается выше 1492 мкс (3/5) / 1630 мкс (7), поэтому сэмплов `rc_t >= 1800` нет (`sat_hi = 0`), и проверка полного газа/лимитов опирается на пики тока и существующие лимиты T-209.

После фикса (BF/CR):

| Тест | Модель | Ibat peak BF/CR, А | Mean armed BF/CR, А | Mean active BF/CR, А | Mean pre-crash BF/CR, А | Sat BF/CR, % | Лимит теста (peak/steady), А | В пределах |
|---|---|---:|---:|---:|---:|---:|---:|---|
| acro_3 | 3" | 73.12/74.17 | 14.14/14.23 | 14.80/14.87 | 7.87/7.90 | 10.0/10.0 | 127.49/57.41 | да |
| acro_5F | 5F | 116.99/110.71 | 35.93/36.12 | 37.64/37.67 | 15.34/15.41 | 14.2/14.0 | 116.99/58.50 | да (peak=limit) |
| acro_5R | 5R | 126.10/126.91 | 44.30/44.57 | 46.36/46.48 | 20.79/20.92 | 14.0/14.0 | 130.00/91.00 | да |
| acro_7LR | 7LR | 59.85/59.85 | 35.73/33.09 | 36.63/34.26 | 23.68/23.81 | 53.5/11.9 | 59.85/45.00 | да (peak=limit) |
| acro_7R | 7R | 160.30/160.30 | 65.40/66.37 | 67.53/69.02 | 68.61/68.86 | 12.7/13.8 | 160.30/154.00 | да (peak=limit) |
| axes_3 | 3" | 29.99/30.15 | 9.27/9.99 | 10.29/10.69 | 9.27/9.99 | 7.0/7.0 | 127.49/57.41 | да |
| axes_5F | 5F | 116.99/116.97 | 22.55/24.78 | 25.13/26.47 | 22.55/24.78 | 0.0/0.0 | 116.99/58.50 | да (peak≈limit) |
| axes_5R | 5R | 109.56/111.57 | 24.96/25.95 | 27.86/27.30 | 4.99/5.02 | 7.8/7.9 | 130.00/91.00 | да |
| axes_7LR | 7LR | 59.85/59.85 | 11.79/11.89 | 11.92/11.98 | 9.93/9.99 | 0.1/0.1 | 59.85/45.00 | да (peak=limit) |
| axes_7R | 7R | 147.45/146.96 | 30.97/31.17 | 31.53/31.73 | 26.44/26.58 | 0.2/0.2 | 160.30/154.00 | да |

- Токи BF/CR до первого краша почти совпадают (разница ~0.01–0.15 А), включая 5F/5R/7LR/7R;
- лимиты 5R/7R после round3: 5R peak 130.00 А (continuous ~91), 7R peak 160.30 А (continuous ~154); в парных прогонах максимум 5R `126.91 А` (acro CR), 7R `160.30 А` (acro BF/CR), превышений/плато 495 А нет; 7LR пик 59.85 А на лимите burst, 5F 116.99 А на лимите;
- до фикса пики BF были ниже (BF не летел после краша), после фикса BF снова проходит весь сценарий, поэтому его интегральные токи/насыщение приблизились к CR (например, `acro_7LR` sat BF `0→53.5%`, `axes_7R` peak BF `46.6→147.45 А`); CR-значения почти не изменились.

## 5. Отскоки (release rebound / step overshoot)

Методика: valid = armed & !overflow & |gyro| < 800 dps & вне интервалов crash→respawn; release rebound — после устойчивого отклонения стика ≥150 мкс и отпускания <50 мкс: Vref = max|gyro| за 300 мс до отпускания, rebound = max gyro противоположного знака за 500 мс после; step overshoot — импульс стика |откл|≥100 мкс ≥150 мс, setpoint восстановлен из rates профиля (ACTUAL, `rc_rate=7`, rates 3"/5"/7" из `fc_parity.c`), `max(0, (peak gyro − peak setpoint)/peak setpoint)`. В скобках `n` — число событий; значения `med/max`; `0` без событий/перерегулирования.

После фикса, BF / CR:

| Тест | Rebound roll med/max (n), dps | Rebound pitch med/max (n), dps | Rebound yaw med/max (n), dps | Step roll med/max (n), % | Step pitch med/max (n), % | Step yaw med/max (n), % |
|---|---|---|---|---|---|---|
| acro_3 | 619.0/619.0 (1) / 617.7/617.7 (1) | 0 / 0 | 0 / 0 | 0/2.9 (11) / 0/3.0 (11) | 0/0 (10) / 0/0 (10) | 0/0 (8) / 0/0 (8) |
| acro_5F | 0 / 5.6/5.6 (1) | 0 / 0 | 0 / 0 | 0/0 (10) / 0/0 (11) | 0/0 (11) / 0/0 (11) | 0/0 (8) / 0/0 (8) |
| acro_5R | 0 / 0 | 0 / 0 | 0 / 0 | 0/0 (11) / 0/0 (11) | 0/0 (11) / 0/0 (11) | 0/0 (8) / 0/0 (8) |
| acro_7LR | 0 / 3.6/302.9 (4) | 3.8/3.8 (1) / 28.5/292.8 (2) | 0 / 341.2/482.9 (4) | 0/0 (10) / 1.6/3.6 (3) | 0/0 (9) / 0/0 (2) | 0/0 (6) / 1.5/8.3 (5) |
| acro_7R | 6.7/562.0 (6) / 16.4/566.5 (5) | 5.9/566.2 (4) / 14.8/448.7 (3) | 41.7/557.2 (6) / 432.7/569.8 (4) | 1.5/6.4 (6) / 3.8/3.9 (4) | 0/0 (3) / 0/0 (1) | 0.7/13.2 (4) / 0.7/13.4 (3) |
| axes_3 | 0 / 0 | 0 / 0 | 0 / 0 | 0/0 (5) / 0/0 (5) | 0/0 (2) / 0/0 (2) | 0/0 (6) / 0/0 (6) |
| axes_5F | 0 / 0 | 0 / 0 | 0 / 0 | 0/457.7 (5) / 0/117.3 (5) | 0/0 (2) / 0/0 (2) | 0/0 (6) / 0/0 (6) |
| axes_5R | 0 / 0 | 0 / 0 | 0 / 0 | 0/4.3 (5) / 0/4.4 (5) | 0/0 (1) / 0/0 (1) | 0/0 (6) / 0/0 (6) |
| axes_7LR | 0 / 0 | 0 / 0 | 0 / 0 | 7.1/69.4 (5) / 7.3/80.4 (5) | 0/0 (1) / 0/0 (1) | 8.6/15.2 (4) / 8.1/15.2 (4) |
| axes_7R | 0 / 0 | 0 / 0 | 0 / 0 | 3.2/33.5 (5) / 3.1/33.1 (5) | 0/0 (2) / 0/0 (2) | 8.0/28.8 (4) / 7.7/28.9 (4) |

**Ограничения метрик отскоков в autotest:** сценарии содержат рамповые стики и агрессивные манёвры в `bando` с крашами/impact; поэтому clean-release события редки, а максимумы `acro_7LR/7R` и `axes_5F` (сотни dps/% ) приходятся на окрестности impact/крашей, а не на чистый отклик контура; медианы и парные значения совпадают лучше (например, `acro_5R` step 0/0 у обоих, `axes_7R` step roll 3.2/3.1%, yaw 8.0/7.7%). Для точной оценки тюнинга использован существующий тестовый компаратор `compare_flight_parity.py --fast` на исправленных сборках: `r3_step_roll_0.2` overshoot `16.9/16.7%`, `r5_step_roll_0.2` `14.1/13.4%`, `r7_step_roll_0.2` `18.7/17.3%`, `r3_step_yaw_0.4` `15.6/15.6%`, `step_yaw_p_0.2` `18.8/18.9%`, `step_roll_p_0.2` `13.3/12.7%`, `r3_step_pitch_0.2` `0/0%`; итог `37 cases / 515 checks / Level A 0 / Level B 0`.

## 6. Выводы

1. **Дефект T-212 найден и устранён:** autotest-сценарии не удерживали низкий газ на окне rearm для BF; BF оставался disarmed после crash/respawn, CR — нет. Исправление в `src/app/mt_app.c` + регрессионный тест `tests/tooling/test_flight_log_e2e.py`, PR #235 (не слит).
2. **После фикса одинаковость прогонов:** 10/10 пар совпали по длительности, строкам, `closed=true`, `end_reason`, RC-осям и `t_ms`; нормализованные статусы и overflow-контракт валидны (`status_ok=true`, `low_peak=0`), BF/CR оба выполняют `FC_REARM`; throttle отличается только в окне синтеза rearm из-за сдвига crash на 5–18 мс.
3. **Pre-crash паритет высокий:** 0.01–1.11 dps RMS в 9/10 пар по всем моделям 3"/5F/5R/7LR/7R; в `axes_5F` до impact/overflow 0.04 dps, а `pre-crash 77.67 dps` — артефакт impact-окна без crash-события (оба overflow 75 сэмплов, сдвиг 27 мс).
4. **Полный паритет не принят:** после первого impact/краша траектории расходятся (full RMS 67–420 dps; CR чаще падает в длинных `acro_7LR/7R`: 19 против 5/12). Причина — остаточный численный/физический дрейф после impact/respawn, а не маскировка или пороги; валидаторы crash/overflow, пороги и метрики не подгонялись.
5. **Токи/лимиты:** пики и средние токи BF/CR до первого краша совпадают; 5R ≤126.91 А (лимит 130.00), 7R ≤160.30 А (лимит 160.30), 7LR ≤59.85 А, 5F ≤116.99 А; 495 А и скрытых плато нет; насыщение моторов в парных запусках симметричное (различия в основном из-за разного числа крашей/участков).
6. **Отскоки/overshoot:** в autotest-логах чистые release-события разрежены и зашумлены impact; существующий parity-компаратор подтверждает overshoot в пределах Level A (0 нарушений) и низкие значения step overshoot; для дальнейшего тюнинга нужны ручные логи PO с чистыми отпусканиями стиков на сборке с фиксом.

### Ограничения

- После фикса использованы инкрементально собранные `build/windows-clangcl*` (ветка `9187cad`), а не пересобранный `output/build/...` (каталоги `output/build/261228-*` по условию не изменялись); `meta.git_commit` в этих логах — `585c86f8bb40` из старого version-заголовка.
- Временные раннер матрицы и анализатор метрик не коммитились; их результаты сохранены в `output/parity-t212-autotest-261228*/` (gitignored).
- В `autotest-*` нет чистых отпусканий стика и полного газа ≥1800 мкс; release rebound/step overshoot по логам следует читать с учётом impact-окон, а sat_hi/полный газ проверяются тестами T-209/ручными логами.
