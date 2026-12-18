# PROGRESS — 06_ui_design_night_crt (2026-12-18: TODO 1–3, A6, PID-таблица, раунд ревью PO)

**Статус:** ресёрч завершён — `report.md` **review** (ждут приёмки PO/оркестратора).
TODO 1–3, A6 `previews/`, исправление PID-таблицы, а также раунд ревью PO (ellipsis + тултипы,
tip «?», скроллбар-аудит, модалки без скролла и TEXT BOX) закрыты.
**Ветка:** `research/06-ui-design-night-crt` (PR #78, ready for review; **не сливать**).
**Рабочая папка:** `docs/current_research/06_ui_design_night_crt/`.
**PR:** https://github.com/kotik-1337/FuckPV/pull/78 (docs-only; обновлён этим раундом).
**Решение PO:** дизайн `night-crt-osd`, шрифт `IBM Plex Sans`; T-074 **не начинать** до приёмки
ресёрча и отдельного указания PO.

---

## 0. Раунд ревью PO (2026-12-18): ellipsis+тултип, tip «?», скроллбар-аудит, модалки/TEXT BOX

### 1) Ellipsis + показ полной строки — DONE
- В `shared/atlas-text.js` добавлена обрезка `data-ellipsis="<W вирт. px>"` по метрикам
  **advance** текущего страйка: если `sum(advance) + spacing·(n−1) > W·scale`, префикс
  обрезается по глифам и добавляется `…` (U+2026 — есть в атласе IBM Plex Sans), с учётом
  `letter_spacing`; экспорт `MTText.ellipsize(text, small, maxW)`.
- Обрезанный элемент получает класс `.ellip` (пунктирное подчёркивание `1px dotted var(--line2)`,
  в фокусных/инверсных строках — `currentColor`), `tabindex="0"` (клавиатурный фокус; в ui_layer —
  аналог фокуса геймпада), `data-ellipsis-active="1"`, `data-full-text`, `aria-label` = полный текст.
- `shared/tooltip.js`: одиночный тултип `.mt-tooltip` внутри `.stage` (рисуется тем же атласом,
  без CSS-шрифтов). Ховер: показ через **300 мс**, скрытие через **80 мс**, автоскрытие **10 с**;
  фокус (Tab/будущий геймпад) — сразу; Esc закрывает. Позиционирование в виртуальных px:
  ширина переноса **360 px** (несколько строк), клампинг в safe area **64×36**; при нехватке
  места снизу — **сверху**; при выходе за правый край — сдвиг влево; не выходит за кадр/safe area.
  RU/EN — из `data-ru/data-en` (ellipsis) или `data-tip-ru/data-tip-en` (tip), на смене языка/масштаба
  тултип скрывается/перерисовывается. Диагностика/превью: `?tip=<id>` (sticky), `?audit=1`.
- Работающий hover проверен в реальном браузере: `mouseover` → через 330 мс `.mt-tooltip.on`
  (`display:block`, rect `[95,255,368,54]`), `mouseout` → скрыт через 80 мс; `focusin` показывает
  сразу; Escape скрывает; тестовый анкор у нижнего правого края → тултип **над** анкором,
  внутри safe area (`inSafe=true`, `aboveAnchor=true`).
- Демо-экран **TIPS** (RU/EN): 4 строки ellipsis (обычная, короткая обрезка, фокусная, полная
  строка без подчёркивания), правила для `ui_layer`, состояния tip, TEXT BOX.
- Документированы правила `ui_layer`: определение переполнения по advance, ширина, U+2026 из атласа,
  событие/состояние ховера/фокуса, таймеры в тиках, бюджеты команд/шрифтов — `report.md` §4.11, §5, §7, §10.

### 2) Скроллбар в маленьких окнах — DONE (аудит + исправления)
- Добавлен headless-аудит вёрстки: `shared/mock.js` (`?audit=1` → `<pre id="audit-out">` с
  `clip / box-overflow / overlap-hintbar / clip-screen`) и `tools/audit_layout.py` — 126 прогонов
  (21 экран × RU/EN × 640×360/1280×720/1920×1080). Итог: `with_issues=0, errors=0`.
- Исправлены обрезания без скроллбара/вёрсткой: `COMPONENTS 1/3` карточка 9-SLICE (нижняя строка
  «9 квадов…» + EN), карточки `COMPONENTS 2/3` (заголовок «КЛЮЧ-ЗНАЧЕНИЕ…», подписи), `COMPONENTS 3/3`
  (подписи, тег «ЗАНЯТ», заголовок скроллбара, нижняя подпись PID), `GARAGE` (баннер 1920),
  `SETTINGS_INPUT` (переполнение правой колонки на 1920), `CALIBRATION` (ширина `.cval` на 640),
  `SCROLLBARS` (нижняя строка правил), `TIPS` (мини-TEXT BOX).
- `SCROLLBARS`: панель «МОДАЛКА · ПЕРЕПОЛНЕНИЕ» заменена на **TEXT BOX · ПЕРЕПОЛНЕНИЕ** (скролл
  в текстовом боксе, а не в модалке) + правило «модалка растёт по высоте (без скролла); много
  текста → TEXT BOX».

### 3) Модалки без скролла: высота по контенту — DONE
- `.modal-grid` переведён на CSS grid 2×2 (560+560, gap 32×12), `.modal-card` — flow-layout
  (`width/height:auto`, `padding 8/18/16`, `gap 8`), заголовок/текст/подсказка/кнопки больше не
  абсолютно позиционированы и не перекрывают друг друга. Подтверждено 640×360/1280×720/1920×1080
  RU/EN: `UI_MODAL_CONFIRM_EXIT_FLIGHT`, `UI_MODAL_CONFIRM_RESTART`, `UI_MODAL_CONFIRM_QUIT_APP`,
  `UI_MODAL_RESET_SETTINGS` — нижний текст и кнопки видны полностью; `audit_layout` — 0 находок.
- Добавлен компонент **TEXT BOX** (`.textbox` + `.scrollbox/.vscroll`, заголовок, скролл, пример
  лицензий) в `SCROLLBARS` и `TIPS`; правило: в модалке — заголовок + 2–3 строки + кнопки; длинный
  текст — отдельный TEXT BOX со скроллом; модалка не скроллится.

### 4) Tip-значок «?» — DONE
- Компонент `.tip`: 28×28 вирт. px (14×14 физ. на 640×360), прозрачный фон, пунктирная обводка
  **2 px dotted currentColor**, знак `?` (ASCII 0x3F из атласа), цвет обводки и знака = цвет
  текста (`hi` 15.16:1, `dim` 5.63:1, `focus-fg` 12.39:1; `tip_ui_3=True` в `colors/contrast.py`).
  Без CSS-шрифтов. Тултип — тот же механизм, что у ellipsis (ховер/фокус/геймпад, safe area,
  RU/EN). Добавлены состояния normal/dim/amber/focus в `TIPS`; применён в 4 реальных местах:
  `SETTINGS_INPUT` («Мёртвая зона»), `SETTINGS_A11Y` («Снижение мерцания CRT»),
  `SETTINGS_SYS` («Сбросить настройки»), `CALIBRATION` («Уход центра»), `PID_RATES` (заголовок FF).

### 5) Документация и превью — DONE
- Обновлены `report.md` (разделы 1–7, 9–11, приложения), `README.md`, `PROGRESS.md`,
  `previews/README.md`, строка 06 в `docs/current_research/README.md`.
- Атлас **не перегенерировался**: `…` (U+2026) и `?` (U+003F) уже есть в наборе (191 глиф);
  используется 171/191. TTF не скачивался/не коммитился.
- `previews/`: **22 PNG, 1 019 002 Б** (обновлены settings-input/calibration/scrollbars/pid-rates;
  добавлены `modals-640x360-ru`, `modals-1280x720-en`, `tips-*` RU/EN/640, `tips-tooltip-ellipsis-*`,
  `tips-tooltip-icon-*`, `components-1-1280x720-ru`, `scrollbars-640x360-ru`).

---

## 1. Предыдущий раунд (2026-12-18, завершение TODO 1–3, A6, PID-таблица)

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

### A6 — `previews/` (раунд до ревью PO; текущая подборка — 22 PNG / 1 019 002 Б, см. §0)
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
| A4 | Проверки `verify_coverage.py`, `SOURCE.md` | **DONE** | PASS (171/191 использовано, включая `…` и `?`, 0 ошибок); 126 снимков + анализ + аудит 126 прогонов |
| A5 | Полный `report.md` по шаблону | **DONE (review)** | разделы 1–11 + приложения A–D; статус review |
| A6 | `previews/` | **DONE** | 22 PNG (1 019 002 Б) + `previews/README.md` |
| PID | PID-таблица: левая сетка и границы ячеек | **DONE** | `mock.css` `.ptable-*/.pcell`, `screen_pid`, `COMPONENTS 3/3`; проверено 3 разрешения RU/EN |
| PO-1 | Ellipsis + тултип полной строки (ховер/фокус, safe area, RU/EN) | **DONE** | `atlas-text.js` (`data-ellipsis`, U+2026), `tooltip.js`, `.ellip`, экран `TIPS`; `report.md` §4.11 |
| PO-2 | Скроллбар в маленьких окнах: аудит всех экранов/компонентов | **DONE** | `tools/audit_layout.py` + `?audit=1`: 126 прогонов, `with_issues=0`; исправлены обрезания `COMPONENTS 1–3`, `GARAGE`, `SETTINGS_INPUT`, `CALIBRATION`, `SCROLLBARS`, `TIPS` |
| PO-3 | Модалки без скролла: высота по контенту; компонент TEXT BOX | **DONE** | `.modal-grid`/`.modal-card` flow-layout; `.textbox` + скролл в `SCROLLBARS`/`TIPS`; `report.md` §4.13 |
| PO-4 | Tip-значок «?» (пунктир, прозрачный фон, цвет текста, тултип) | **DONE** | `.tip` 28×28, `tip()` в `build_mockups.py`; применён в `SETTINGS_INPUT/A11Y/SYS`, `CALIBRATION`, `PID_RATES`, `TIPS`; `tip_ui_3=True` |
| P-MVP | Rates-кривые и 3D-модель квадрокоптера | **OUT OF SCOPE** | сознательно post-MVP, не реализовано; `report.md` §4.10 |

---

## 3. Проверки (2026-12-18, из `docs/current_research/06_ui_design_night_crt/`)

- `python tools/build_mockups.py` → `built fosfor` — **PASS**.
- `python atlas/verify_coverage.py` → `coverage: html=3 css=3 used=171/191 fonts=5 r8=622592B errors=0`
  — **PASS** (`atlas/coverage_report.{json,md}` обновлены; проверяются `data-tip-ru/en`, наличие
  `…` U+2026 и `?` U+003F в атласе).
- `python colors/contrast.py` → **PASS**:
  `text=17.13/15.16 dim=5.63/6.06 focus_fg=12.39 focus_dim=12.39 focus_on_panel2=1.37 ok=10.48
  cyan=11.24 scroll=6.06/11.28/11.8 stick=12.7/12.39 tip=15.16/5.63/12.39`, `pass` включает
  `text_AA/dim_AA/focus_AA/focus_AAA/border_3/scroll_ui_3/stick_ui_3/tip_ui_3 = True`
  (`colors/contrast_report.{json,md}` обновлены).
- `python tools/shot_matrix.py <temp>` → `shots: 126 total, bad=0` (21 экран × RU/EN ×
  640×360/1280×720/1920×1080; temp вне репозитория).
- `python tools/analyze_shots.py <temp> --json <temp>\analysis.json` → `analyzed=126
  sizes=[(640,360),(1280,720),(1920,1080)] empty=0` — **PASS**.
- `python tools/audit_layout.py` → `layout audit: checked=126 with_issues=0 errors=0` — **PASS**
  (обрезания/наложения текста и box-overflow на 3 разрешениях RU/EN не выявлены).
- Hover/фокус/позиционирование тултипа проверены в реальном браузере: `mouseover` → показ через
  300 мс (330 мс — `on`), `mouseout` → скрытие через 80 мс, `focusin` — сразу, Escape — скрыть;
  нижний правый анкор → тултип над ним, внутри safe area 64×36; `?tip=demo-ell` / `?tip=demo-tip`
  дают PNG с открытым тултипом.
- `python scripts/check_mojibake.py --root <repo>` → **OK** (0 нарушений).
- Визуально просмотрены ключевые снимки (640×360/1280×720/1920×1080, RU/EN): `MODALS`, `TIPS`,
  `SCROLLBARS`, `COMPONENTS_1/2/3`, `SETTINGS_INPUT/A11Y/SYS`, `CALIBRATION`, `PID_RATES`, `GARAGE`,
  `FLIGHT`, `MAIN`; обрезаний/наложений не выявлено.
- Атлас не перегенерировался (нужные `…`/`?` уже в наборе); SHA-256 и TTF-происхождение — `atlas/SOURCE.md`.

---

## 4. Как продолжить (для оркестратора/PO)

1. Приёмка `report.md` (статус review), макетов (`index.html`) и `previews/` (22 PNG) PO/оркестратором.
2. Открытые вопросы PO: список функций биндингов MVP, показ индикаторов стиков по умолчанию,
   Mode 1/3/4 в MVP, append-only ADR на события/настройки калибровки (`stick_mode`,
   `show_stick_indicators`), судьба `★☆◄►`/иконок, выбор палитры из 05; для тултипов/ellipsis —
   append-only ADR на события/состояние ховера/фокуса (`UI_EVT_*`/`ui_state`) и лимит текста в модалках.
3. T-074 — только после приёмки и отдельного указания PO; проверить `ui_build_stats`, golden-хеш,
   640×360/1280×720/1920×1080, работу колеса/PgUp/PgDn, реальные пульты, клавиатурный/геймпадный
   фокус тултипов и отсутствие scroll в модалках.
4. Post-MVP-бэклог: rates-экран с кривыми газа/рейтов и вращаемой 3D-моделью квадрокоптера;
   такая же модель в мастере калибровки.
5. PR #78 не сливать без ревью; при доработках — править только
   `docs/current_research/06_ui_design_night_crt/**` и строку 06 в `docs/current_research/README.md`.
