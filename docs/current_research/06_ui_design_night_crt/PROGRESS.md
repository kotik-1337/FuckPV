# PROGRESS — 06_ui_design_night_crt (завершение 2026-12-18: TODO 1–3, A6, PID-таблица, review)

**Статус:** ресёрч завершён — `report.md` **review** (ждут приёмки PO/оркестратора).
TODO 1–3, A6 `previews/`, исправление PID-таблицы и обновление отчёта закрыты.
**Ветка:** `research/06-ui-design-night-crt` (PR #78, draft; **не сливать**).
**Рабочая папка:** `docs/current_research/06_ui_design_night_crt/`.
**PR:** https://github.com/kotik-1337/FuckPV/pull/78 (docs-only; обновлён этим раундом).
**Решение PO:** дизайн `night-crt-osd`, шрифт `IBM Plex Sans`; T-074 **не начинать** до приёмки
ресёрча и отдельного указания PO.

---

## 1. Что сделано в этом раунде (2026-12-18, завершение)

### TODO 1 — Калибровка пульта и привязки
- Изучены практики FPV-симуляторов и конфигураторов (VelociDrone, Liftoff, DRL Sim, Uncrashed,
  FPV SkyDive, Betaflight Configurator, RealFlight; источники с URL и датой обращения — `report.md`
  §11): общий паттерн «устройство → оси → центр → края → deadzone/trim/invert → проверка/сохранение»,
  Betaflight `Auto` в Modes (переключить тумблер → захват AUX), Receiver-бары/`rxrange`/центр
  тримом, VelociDrone `ASSIGN STICKS`/`CALIBRATE` (Zero/Dead Zone/Sensitivity/Invert),
  Liftoff `Calibrate → Start Calibration` и опция джойстика в OSD.
- Новый экран **`CALIBRATION`** (RU/EN): 6 шагов (устройство → центр → края/углы 4/4 → газ
  мин/макс → deadzone/trim/endpoints → проверка/сохранение), прогресс 3/6, live-индикаторы
  стиков и 4 полосы каналов (`min / center / max`, live-маркер), подсказка/ошибка, таймаут шага
  20 с и повтор, отмена без сохранения, кнопки Далее/Назад/Повтор/Отмена; проверка дрейфа центра.
- Новый экран **`BINDINGS`** (RU/EN): таблица функций с AUX/диапазоном/этапом (MVP: ARM, PREARM,
  ANGLE/HORIZON; post-MVP: FLIP/TURTLE, BEEPER, VTX PIT, BLACKBOX, свободный AUX), панель
  автоопределения тумблера: «нажмите переключатель», захват канала/направления по фронту
  (удержание 0.3 с), ожидание 4 с/10 с, таймаут 10 с без изменения привязки, конфликт →
  подтверждение замены; AUX1 (ARM) не используется меню.
- Обновлены `SETTINGS_INPUT` (режим стиков MODE 2, мастер калибровки, привязки функций, trim/
  endpoints) и `SETTINGS_A11Y` (опция «Индикаторы стиков»). Компоненты — `COMPONENTS 3/3`.
- Рекомендации для `ui_layer`/`platform_hid` в `report.md` §4.6/§10: использовать существующие
  `hid_poll_raw`, `hid_calibration_*`, `hid_eval_switches`, `hid_profile`, `hid_set_profile`;
  расширение событий/настроек — append-only по ADR, API `ui_layer.h` не меняется.

### TODO 2 — Индикаторы стиков
- В `FLIGHT` добавлены два квадрата 84×84 вирт. px (42×42 физ. на 640×360) в нижних углах safe
  area (x=64 / right=64, y=512…632), вне рамки OSD 192…1088; крест/рамка 2 px, deadzone 12×12
  (15 %), точка 8×8, метки газа min/mid/max, подписи `L · ГАЗ/РЫСК` / `R · КРЕН/ТАНГАЖ`,
  статус `ARMED · MODE 2` / `ARMED · 47%`.
- Mode 2 по умолчанию (левый — газ/рыск, правый — крен/тангаж), Mode 1/3/4 описаны и показаны
  в компонентах (swap осей); состояния ARM (cyan/amber/ok) и DISARM (dim, `line/line2`);
  ретро-стиль без свечения/блюра/градиентов; опция вкл/выкл в `SETTINGS_A11Y` (по умолч. ВКЛ),
  режим стиков в `SETTINGS_INPUT`.
- Компоненты: `COMPONENTS 3/3` (индикатор Mode 2, ARM/DISARM/Mode 1, правила deadzone/точек).

### TODO 3 — Скроллбары
- Спроектирован общий компонент: трек 16 вирт. px (8 физ. на 640×360), ползунок ≥ 24 вирт. px
  (12 физ.), стрелки ↑/↓ 16×16, отступ контента 22 px; при помещении контента скрыт, при
  переполнении трек виден всегда; колесо — 1 строка, PgUp/PgDn — страница, ↑↓ — фокус; состояния
  idle (`dim` 6.06:1), hover (`ok` 11.28:1), active (`amber` 11.8:1), disabled (`line2`);
  без скруглений/градиентов.
- Новый экран **`SCROLLBARS`** (RU/EN): список настроек 16 строк (видно 9, прокрутка), модалка
  выбора пресета с переполнением (активный ползунок), состояния/правила; компоненты в
  `COMPONENTS 3/3`.
- Контраст добавлен в `colors/contrast.py` (`scroll_ui_3`, `stick_ui_3` — PASS).

### PID-таблица
- Причина дефекта: вложенный `.pcell > .pcell.sel` (двойная ширина выбранной ячейки) и
  центрирование; исправлено на единую левую сетку `130 + 4×92` px, padding 10 px, выбранная
  ячейка выравнивается по левому краю, вертикальные границы ячеек — `1px dotted var(--line)`
  (как строки). Проверено на 640×360/1280×720/1920×1080 RU/EN, выбранная и обычные ячейки;
  компактный вариант — в `COMPONENTS 3/3`. Заодно устранены обрезания/наложения нижних подписей
  `PID_RATES` на 1920×1080 и длинных подписей FLIGHT.

### A6 — `previews/`
- Добавлены 13 PNG (551 854 Б) в `previews/`: MAIN, FLIGHT, SETTINGS_INPUT, CALIBRATION (RU/EN),
  BINDINGS, SCROLLBARS, PID_RATES (RU/EN) на 640×360 и 1280×720; описание и команда съёмки —
  `previews/README.md`.

### Отчёт, README, артефакты
- `report.md` переписан/дополнен по `TEMPLATE-report.md`, статус **review**: новые разделы
  §3.4–3.8 (альтернативы), §4.6–4.10 (калибровка/биндинги, стики, скроллбары, PID-таблица,
  post-MVP-границы), §5 (формулы), §6–8 (данные/бюджеты/детерминизм), обновлены §2, §9, §10,
  §11 (проверенное vs оценки, веб-источники с URL и датой 2026-12-18), приложения A–D.
- `README.md` обновлён (новые экраны, previews, счётчики 120 снимков / 170 глифов).
- `atlas/coverage_report.{json,md}`, `colors/contrast_report.{json,md}` перегенерированы.
- Атлас не перегенерировался: новых глифов не потребовалось (использовано 170 из 191 встроенных
  глифов; TTF в репозитории отсутствует).
- Post-MVP-идеи (экран rates с кривыми газа/рейтов и вращаемой 3D-моделью квадрокоптера; такая
  же модель в мастере калибровки) сознательно **не реализовывались** и отмечены в `report.md`
  §4.10/§10; кандидаты в бэклог.

---

## 2. TODO-статус (все пункты закрыты)

| # | Пункт | Статус | Комментарий |
|---|---|---|---|
| 1 | Калибровка пульта (мастер, биндинги, автоопределение тумблера) | **DONE** | экраны `CALIBRATION`/`BINDINGS`, `SETTINGS_INPUT/A11Y`, `COMPONENTS 3/3`; источники и рекомендации — `report.md` §3.4–3.5, §4.6, §10 |
| 2 | Индикаторы стиков (квадраты с крестиками/точками) | **DONE** | `FLIGHT`, `COMPONENTS 3/3`; Mode 2/1, ARM/DISARM, deadzone, опция A11Y; `report.md` §3.6, §4.7 |
| 3 | Скроллбары для маленьких окон | **DONE** | экран `SCROLLBARS`, `COMPONENTS 3/3`, состояния/контраст; `report.md` §3.7, §4.8 |
| 4 | Сглаживание шрифтов (640×360) | **DONE** | grayscale-AA хинтованные страйки 8/12/16/18/24, 1:1 физ. px, выбор по масштабу; `atlas-text.js` v2; отчёт §3.1/§4.3 |
| 5 | Й/Ё и диакритика/выносные | **DONE** | ячейки по bbox, baseline от ascent; `verify_coverage.py` проверяет `Й≠И`, `Ё≠Е`; «СВОБОДНЫЙ ПОЛЁТ» корректен |
| 6 | Стрелки `←/→` строго друг под другом, текст по центру | **DONE** | `.srow .sv` сетка 14px/212px/14px, `.sel-strip` сетка; placeholders для action/none |
| 7 | Межбуквенный интервал (letter-spacing) | **DONE** | `letter_spacing_px` 0/1/1/1/2 в метриках; защита `advance ≥ ink_maxX+1` |
| A1 | Корректная генерация малых атласов | **DONE** | `generate_atlas.ps1` v2, `finalize_atlas.py`; метрики/атласы/хеши обновлены |
| A2 | Хинтинг растровых атласов | **DONE** | pre-baked GDI+ `AntiAliasGridFit`; альтернативы в `report.md` §3.2; детерминизм через SHA-256 |
| A3 | Размер атласа | **DONE** | 5 POT R8 = 608 КиБ (0.93 %); отчёт §3.3/§7 |
| A4 | Проверки `verify_coverage.py`, `SOURCE.md` | **DONE** | PASS (170/191 использовано, 0 ошибок); 120 снимков + анализ |
| A5 | Полный `report.md` по шаблону | **DONE (review)** | разделы 1–11 + приложения A–D; статус review |
| A6 | `previews/` | **DONE** | 13 PNG (551 854 Б) + `previews/README.md` |
| PID | PID-таблица: левая сетка и границы ячеек | **DONE** | `mock.css` `.ptable-*/.pcell`, `screen_pid`, `COMPONENTS 3/3`; проверено 3 разрешения RU/EN |
| P-MVP | Rates-кривые и 3D-модель квадрокоптера | **OUT OF SCOPE** | сознательно post-MVP, не реализовано; `report.md` §4.10 |

---

## 3. Проверки (2026-12-18, из `docs/current_research/06_ui_design_night_crt/`)

- `python tools/build_mockups.py` → `built fosfor` — **PASS**.
- `python atlas/verify_coverage.py` → `coverage: html=3 css=3 used=170/191 fonts=5 r8=622592B errors=0`
  — **PASS** (`atlas/coverage_report.{json,md}` обновлены).
- `python colors/contrast.py` → **PASS**:
  `text=17.13/15.16 dim=5.63/6.06 focus_fg=12.39 focus_dim=12.39 focus_on_panel2=1.37 ok=10.48
  cyan=11.24 scroll=6.06/11.28/11.8 stick=12.7/12.39`, `pass` включает `text_AA/dim_AA/focus_AA/
  focus_AAA/border_3/scroll_ui_3/stick_ui_3 = True` (`colors/contrast_report.{json,md}` обновлены).
- `python tools/shot_matrix.py <temp>` → `shots: 120 total, bad=0` (20 экранов × RU/EN ×
  640×360/1280×720/1920×1080; temp вне репозитория).
- `python tools/analyze_shots.py <temp> --json <temp>\analysis.json` → `analyzed=120
  sizes=[(640,360),(1280,720),(1920,1080)] empty=0` — **PASS**.
- `python scripts/check_mojibake.py --root <repo>` → **OK** (0 нарушений).
- Визуально просмотрены ключевые снимки (640×360/1280×720/1920×1080, RU/EN): `FLIGHT`,
  `CALIBRATION`, `BINDINGS`, `SCROLLBARS`, `PID_RATES`, `SETTINGS_INPUT`, `SETTINGS_A11Y`,
  `COMPONENTS_3`; пустых/обрезанных/наложенных элементов не выявлено (исправлены подписи стиков,
  нижние подписи PID/rates, переполнение правой панели BINDINGS, строки списка/футер SCROLLBARS).
- Атлас не перегенерировался (новых глифов нет); SHA-256 и TTF-происхождение — `atlas/SOURCE.md`.

---

## 4. Как продолжить (для оркестратора/PO)

1. Приёмка `report.md` (статус review), макетов (`index.html`) и `previews/` PO/оркестратором.
2. Открытые вопросы PO: список функций биндингов MVP, показ индикаторов стиков по умолчанию,
   Mode 1/3/4 в MVP, append-only ADR на события/настройки калибровки (`stick_mode`,
   `show_stick_indicators`), судьба `★☆◄►`/иконок, выбор палитры из 05.
3. T-074 — только после приёмки и отдельного указания PO; проверить `ui_build_stats`, golden-хеш,
   640×360/1280×720/1920×1080, работу колеса/PgUp/PgDn и реальные пульты.
4. Post-MVP-бэклог: rates-экран с кривыми газа/рейтов и вращаемой 3D-моделью квадрокоптера;
   такая же модель в мастере калибровки.
5. PR #78 не сливать без ревью; при доработках — править только
   `docs/current_research/06_ui_design_night_crt/**` и строку 06 в `docs/current_research/README.md`.
