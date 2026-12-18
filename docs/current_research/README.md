# docs/current_research — текущие исследования Deep Researcher

Здесь Deep Researcher ведёт текущие исследования проекта (в отличие от архива `research/`,
который не редактируется). Регламент роли — `docs/DEEP_RESEARCHER.md`, шаблон отчёта —
`docs/current_research/TEMPLATE-report.md`.

## Правила

- Одно исследование = одна папка `NN_<slug>/`, главный документ — `report.md`.
- `NN` — следующий свободный номер по таблице ниже (`01`, `02`, …), `slug` — латиница
  в snake_case (`01_mtool_formats`).
- В отчёте обязательно: дата, статус (`draft` / `review` / `final`), вопросы и рамка,
  краткий вывод, альтернативы/сравнение, риски, рекомендации, источники с разделением
  на проверенные факты и оценки.
- Deep Researcher не правит код, `research/`, `docs/` вне своей папки; решения принимает
  оркестратор/product-owner.
- После сдачи отчёт строкой добавляется в таблицу ниже.

## Индекс исследований

| # | Тема | Статус | Дата | Отчёт | Основание/заказчик | Заметки |
|---|---|---|---|---|---|---|
| 01 | Общая техническая часть уровней и трасс MVP (`01_levels_common`: формат, mtool, props-каталог, мультиагентная разработка) | review | 2026-12-16 | [report.md](01_levels_common/report.md) | RESEARCH-01, L-058 (решения PO 2026-12-16) | Ветка `research/01-levels-common`; проект схемы 1.1 (`track`/`prefab`), инвентаризация `mtool`, каталог props, уточнение T-038…T-042 |
| 02 | Уровень 1 `race_ring`: геометрия, наполнение, элементы трассы, текстуры, план реализации | review | 2026-12-16 | [report.md](02_level_race_ring/report.md) | PO 2026-12-16, L-057; ADR-029; T-043; ветка `research/02-level-race-ring` | Арена 160×160 м, петля 289,5 м из 6 ворот-пропов, 16 PNG в `02_level_race_ring/textures/` (T-043), `track`-слой и `world.out_of_bounds` по ADR-029 |
| 03 | Уровень 2 `bando`: геометрия, наполнение, текстуры, элементы трассы и план реализации | review | 2026-12-16 | [03_level_bando/report.md](03_level_bando/report.md) | Оркестратор L-057/L-058/L-059, PO 2026-12-16, ADR-029, T-043; ветка `research/03-level-bando` | `layout_plan.json`, `texture_request.md`, 17 PNG в `textures/` (T-043, README.txt); учтены ADR-029/схема 1.1, `out_of_bounds`, props-only, без merge/detail_props |
| 04 | Сенсоры и оптика популярных аналоговых FPV-камер (мини-ресёрч для T-069): 7 моделей, 5 рекомендуемых профилей P1–P5 | review | 2026-12-17 | [report.md](04_fpv_lenses/report.md) | T-067, план Stage 4; ветка docs/T-067-fpv-lenses-research | Факты с источниками + оценки помечены; profiles.json; исправлена errata camera_shaders.md §1.2 (VFOV/DFOV) |
| 05 | Дизайн UI Stage 4: 5 визуальных концепций макетов основных экранов (HTML/CSS, design-time) | review (на утверждении PO) | 2026-12-17 | [report.md](05_ui_design/report.md) | T-068, план Stage 4; ветка docs/T-068-ui-design-research | Галерея: concepts/index.html; концепции: night-crt-osd, industrial-utilitarian, aviation-2000s, magazine-dark, daylight-contrast; рекомендация — концепция 1, выбор за PO |
| 06 | UI night-crt-osd: детальные макеты экранов/компонентов/настроек, PID/рейты и гараж (design), типографика и растровые атласы IBM Plex Sans v2.1 (AA/хинтинг, 9 strikes 8–48 px, 2.84 МиБ), калибровка пульта/привязки, индикаторы стиков, скроллбары, PID-таблица, ellipsis+тултипы (0 мс, следование за мышью), tip «?» (1 px, цвет текста, по высоте строки), TEXT BOX/модалки, CSS zoom 1:1 (1920/2560/4K) | review (TODO 1–3, A6 previews, PID-таблица, раунды ревью PO 1–2: ellipsis/tip/1920×1080+4K/типографика плашек/тултип 0 мс закрыты; ждёт приёмки PO/оркестратора) | 2026-12-18 | [report.md](06_ui_design_night_crt/report.md) | Решение PO 2026-12-18 (T-074); ветка `research/06-ui-design-night-crt` | Завершено 2026-12-18: CALIBRATION/BINDINGS/SCROLLBARS/TIPS/COMPONENTS 3/3, стики в FLIGHT, PID-таблица, ellipsis без уменьшения кегля, тултип полной строки (ховер 0 мс, следует за мышью, фокус, safe area), tip «?» (1 px dotted, currentColor, 18/22 px, 5 мест), модалки по контенту + TEXT BOX, единая типографическая шкала плашек, атлас v2.1 (9 strikes 8–48 px, 2 981 888 Б = 2.84 МиБ, 4.44 % VRAM), 26 PNG в `previews/`, точечные снимки/аудит (0 находок), `check_text_pixels` PASS (1:1), `check_tooltip` PASS, verify PASS (171/191, 0 ошибок); PR #78 (ready for review, не сливать), T-074 не начинать; rates-кривые/3D-модель — post-MVP |
