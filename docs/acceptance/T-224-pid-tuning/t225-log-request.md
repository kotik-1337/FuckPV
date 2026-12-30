# T-224 → T-225: запрос логов и протокол полётной приёмки PID

**От:** T-224 (PID tuning / Dev-C / Dev-I / QA), 2026-12-31.
**Кому:** PO / QA / T-225.
**Зачем:** T-224 прогнал существующие 5 пресетов через универсальный алгоритм T-251/T-223 на
доступном наборе T-212 round5 (11 BF-сессий). Ни один кейс не получил PASS, изменения профилей
не подтверждены (см. `docs/acceptance/T-224-pid-tuning.md`). Для T-225 нужны свежие логи по
протоколу — как для baseline текущего профиля, так и для кандидата/финального тюна, а также для
проверки обобщения на unseen/гаражных конфигурациях.

## 1. Что уже есть (T-224)

- Дескрипторы `drone_descriptor_v1` (L2) для 5 пресетов:
  `docs/acceptance/T-224-pid-tuning/descriptors/drone_*.json` (сгенерированы
  `tools/pid_tune.py descriptor-from-preset` из `presets/drone_*.json`).
- Baseline-профили round4 (θ0) для воспроизводимости:
  `docs/acceptance/T-224-pid-tuning/profiles/drone_*.json`.
- Доступные BF-логи T-212 round5 (11 сессий, commit `23e171907fda`, read-only в основном
  workspace, **не в репозитории**): 3" — 4, 5R — 4, 5F/7LR/7R — по 1. В них отсутствуют
  `meta.role`, `profile_version`, `build_sha256` и `manifest.json`.

## 2. Что нужно для T-225 (на каждый дрон/кейс)

### Данные

1. **Дескриптор** `descriptor.json` уровня ≥L1 (L2 желательно): взять из
   `docs/acceptance/T-224-pid-tuning/descriptors/` и при наличии уточнить фактические поля
   (измеренная тяга `thrust_measured_n`/`thrust_curve`, инерции, IR, C-rate, температуры).
   `class`/`name` — только метки.
2. **≥3 валидные BF 4.5.1-сессии на дрон** (цель 4–5), роли `train` / `validation` / `holdout`
   (минимум одна holdout-сессия; одна сессия — одна роль), свежая батарея, `SoC_start ≥ 0.85`
   (±0.05), одинаковый профиль/прошивка на серию. Для кандидата/финального тюна — отдельные
   свежие сессии, не участвовавшие в поиске (≥1–2 на дрон).
3. На сессию: `meta.json` с полями `backend=betaflight`, `sample_rate_hz`, `tick_rate_hz`,
   `blackbox_enabled`, `closed=true`, `limit_reached=false`, `profile_version`, `git_commit`,
   `build_sha256`, `role` (`train|validation|holdout`), `soc_start`, `operator`, `date`, `battery`,
   `props`, `level`; `flight.bbl` (Data version 2, multi-block при respawn) и `flight.csv`
   (колонки `t_ms,wall_time,wall_ms,rc_a,rc_e,rc_t,rc_r,roll,pitch,yaw,armed,status,m0..m3,
   dshot0..3,vbat,ibat,cell_v_min,soc`); `manifest.json` с SHA-256 файлов и тегами манёвров.
4. Логи **не коммитить в git**; хранить в `output/` (или согласованном PO месте) и передать
   T-225 ссылку/путь + SHA-256. Для T-225 нужно указать, какие сессии `train/validation/holdout`
   и к какому профилю/коммиту относятся.

### Протокол полёта (на сессию, одинаковый для всех дронов)

1. 5 с прогрев/ховер.
2. 2–3 плавных throttle sweep `1000 → 1950 → 1000` за 2 с.
3. Изолированные roll/pitch/yaw step-pulse на низком/среднем/высоком газе: амплитуда 150–300 °/с,
   удержание ~200 мс, возврат в центр; раздельные реверсы roll↔pitch.
4. Короткий descent ~5 с.
5. 10 с агрессивного полёта.
6. Disarm.

### Обобщение (P5)

- Отдельный набор unseen/garage-конфигураций (новый дескриптор + те же логи/пайплайн, без правок
  кода): ≥3 сессии на конфигурацию по той же схеме; проверить отсутствие hard-fail и
  нерегрессию относительно собственного baseline. Для неизвестного физического режима
  (duct/не-квадро/Li-ion и т.п.) — `unvalidated_regime` и консервативный режим.

## 3. Прогон и приёмка T-225

- Запуск (на каждый дрон, из корня репозитория):
  ```bash
  python tools/pid_tune.py analyze \
    --descriptor <descriptor.json> --sessions <sessions_dir> --profile <profile.json> \
    --out <report.json> --md <report.md>
  ```
- T-225 проверяет P0–P5 на новых логах, holdout, unseen/garage и полётную оценку PO (нет
  «пружины»/отскоков/дрожания/осцилляций, ток/просадка/температура в пределах дескриптора);
  результат — `docs/acceptance/T-225-pid-final.md`. При регрессе — возврат в T-224.
- До появления свежих логов и PASS по P0–P5 профили `fc_parity.c` / `fc_parity_bf_defaults.h`
  и golden/MSP-фикстуры **не меняются** (T-224 зафиксировал это; см. также зависимость
  T-218/T-219/ADR-046 на хранилище профилей).
