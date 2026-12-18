# 06 — UI night-crt-osd: детальные макеты экранов, компонентов и растровый атлас IBM Plex Sans

**Роль:** Deep Researcher
**Дата:** 2026-12-18
**Статус:** **WIP (paused)**
**Якоря:** `docs/PRODUCT_DECISIONS.md`; `docs/STATUS.md` (T-068/T-074, решения PO 2026-12-18);
`docs/current_research/05_ui_design/`; `research/06_camera_ui/{ui_assets,ui_screens,report_ui,garage_model,osd_compositing}.md`;
`include/mt_api/ui_layer.h`; `include/mt_api/render_retro.h`; `docs/adr/ADR-033`,
`ADR-035`, `ADR-036`; `presets/drone_*.json`; `levels/*/level.json`; `docs/handoff/camera.md`.
**Рабочая папка:** `docs/current_research/06_ui_design_night_crt/`

> **Статус: WIP / PAUSED.** Работа приостановлена 2026-12-18 по указанию PO; продолжение —
> на другой машине. Полный отчёт по шаблону `TEMPLATE-report.md` **ещё не написан**; текущее
> состояние, артефакты, пробелы и TODO-пункты после возобновления — в **`PROGRESS.md`**.
> PR открыт как WIP и **не сливается** до завершения ресёрча и приёмки. T-074 не начинать.

## 1. Вопросы и рамка исследования
Дополнить `research/06_camera_ui` и `docs/current_research/05_ui_design` (не отменяя их)
детальными макетами UI в утверждённой PO концепции **night-crt-osd** со шрифтом
**IBM Plex Sans**: экраны, меню, настройки (графика/OSD/ввод/дрон/доступность/система),
отдельный экран PID/рейтов (дизайн сейчас, post-MVP), приблизительный гараж (post-MVP),
компоненты и состояния, несколько различающихся вариантов, показ на 640×360 / 1280×720 /
1920×1080 и реальный растровый атлас IBM Plex Sans для будущей реализации.

## 2. Текущее состояние (WIP)
- Сделаны 3 варианта HTML/CSS-макетов (`variants/v1-fosfor`, `v2-amber`, `v3-cyan`) +
  просмотрщик `index.html` (вариант/экран/язык/разрешение/safe area) + `components.html`.
  Экраны: MAIN, LEVELS, FLIGHT, PAUSE, MODALS, SETTINGS (UI/GFX/INPUT/DRONE/A11Y/SYS),
  PID_RATES (post-MVP), GARAGE (post-MVP), BOOT, COMPONENTS 1/2; RU/EN.
- Сделан и проверен реальный растровый атлас IBM Plex Sans Regular: `ui_font` 16 px
  (256×256 R8, 191 глиф) и `ui_font_small` 12 px; `metrics.json/.js`, `SOURCE.md`,
  `OFL-IBM-Plex.txt`, скрипты генерации/проверки. `atlas/verify_coverage.py` — PASS
  (7 HTML, 168/191 глифов использовано, 0 ошибок).
- Сделан WCAG-отчёт по трём палитрам (`colors/contrast_report.*`).
- Не готово: полный `report.md`, превью `previews/`, финальная проверка разрешений после
  правок, PR-ревью/приёмка. Подробности и 7 TODO-пунктов PO — в `PROGRESS.md`.

## 10. Рекомендации и план (заполнить при продолжении)
См. `PROGRESS.md` §2 (TODO после возобновления) и §3 (инструкции по продолжению).

## 11. Источники
**Проверенное (на текущий момент):** артефакты в этой папке (`atlas/SOURCE.md`,
`atlas/coverage_report.md`, `colors/contrast_report.md`, `README.md`, `PROGRESS.md`).

**Не проверено (оценка):** полный содержательный отчёт и сравнение вариантов ещё не оформлены.
