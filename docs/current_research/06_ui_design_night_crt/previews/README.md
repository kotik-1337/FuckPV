# previews — ключевые снимки макетов 06_ui_design_night_crt

Подборка PNG для приёмки PO/оркестратором (снято headless Edge 2026-12-18 из
`variants/fosfor/index.html` и `components.html`, `embed=1`, без сети). Все изображения — реальные
снимки макетов (дизайн «Фосфор» / night-crt-osd), не ручные рендеры; суммарно **22 файла,
1 019 002 Б**.

| Файл | Экран | Разрешение | Язык | Что показывает |
|---|---|---|---:|---|
| `main-640x360-ru.png` | MAIN | 640×360 | RU | главное меню на минимальном разрешении (8 px strike) |
| `main-1280x720-ru.png` | MAIN | 1280×720 | RU | главное меню, базовое разрешение |
| `flight-640x360-ru.png` | FLIGHT | 640×360 | RU | HUD + OSD + индикаторы стиков (Mode 2, ARM) |
| `flight-1280x720-ru.png` | FLIGHT | 1280×720 | RU | то же на базовом разрешении |
| `settings-input-1280x720-ru.png` | SETTINGS_INPUT | 1280×720 | RU | ввод: режим стиков, мастер калибровки, привязки, deadzone/trim/endpoints + tip «?» у «Мёртвой зоны» |
| `calibration-640x360-ru.png` | CALIBRATION | 640×360 | RU | мастер калибровки, шаг 3/6 на 640×360 |
| `calibration-1280x720-ru.png` | CALIBRATION | 1280×720 | RU | шаги, live-стики, полосы каналов, проверка/кнопки, tip у «Ухода центра» |
| `calibration-1280x720-en.png` | CALIBRATION | 1280×720 | EN | английская локализация мастера |
| `bindings-1280x720-ru.png` | BINDINGS | 1280×720 | RU | функции/привязки MVP и post-MVP, автоопределение тумблера |
| `scrollbars-1280x720-ru.png` | SCROLLBARS | 1280×720 | RU | список 16 строк, TEXT BOX со скроллом (вместо скролла в модалке), состояния/правила |
| `scrollbars-640x360-ru.png` | SCROLLBARS | 640×360 | RU | скроллбар и TEXT BOX на минимальном разрешении |
| `pid-rates-640x360-ru.png` | PID_RATES | 640×360 | RU | PID-таблица (левая сетка) и tip у FF на 640×360 |
| `pid-rates-1280x720-ru.png` | PID_RATES | 1280×720 | RU | PID-таблица + рейты (post-MVP макет) |
| `pid-rates-1280x720-en.png` | PID_RATES | 1280×720 | EN | английская локализация, выбранная ячейка |
| `modals-640x360-ru.png` | MODALS | 640×360 | RU | модалки с высотой по контенту (без обрезания подсказок/кнопок), RU |
| `modals-1280x720-en.png` | MODALS | 1280×720 | EN | то же на 1280×720, EN |
| `tips-640x360-ru.png` | TIPS | 640×360 | RU | ellipsis с пунктиром, tip «?» (обычный/тусклый/акцент/фокус), TEXT BOX и правила |
| `tips-1280x720-ru.png` | TIPS | 1280×720 | RU | то же на базовом разрешении |
| `tips-1280x720-en.png` | TIPS | 1280×720 | EN | английская локализация TIPS |
| `tips-tooltip-ellipsis-1280x720-ru.png` | TIPS | 1280×720 | RU | открытый тултип полной строки для обрезанного текста (`?tip=demo-ell`) |
| `tips-tooltip-icon-1280x720-ru.png` | TIPS | 1280×720 | RU | открытый тултип значка tip «?» (`?tip=demo-tip`) |
| `components-1-1280x720-ru.png` | COMPONENTS_1 | 1280×720 | RU | компоненты 1/3: панели (исправлена нижняя строка 9-slice), кнопки, селекторы, фокус, модалка |

## Как переснять

Из `docs/current_research/06_ui_design_night_crt/` (Windows, Edge; temp-каталог вне репозитория):

```powershell
python tools/shot_matrix.py <tempdir> --screens MAIN,FLIGHT,SETTINGS_INPUT,CALIBRATION,BINDINGS,SCROLLBARS,TIPS,PID_RATES,MODALS,COMPONENTS_1 --res 640x360,1280x720
python tools/shot_matrix.py <tempdir> --screens TIPS --langs ru --res 1280x720 --extra "tip=demo-ell" --suffix -ell
python tools/shot_matrix.py <tempdir> --screens TIPS --langs ru --res 1280x720 --extra "tip=demo-tip" --suffix -icon
python tools/analyze_shots.py <tempdir>
# затем выбрать нужные PNG из <tempdir> и скопировать в previews/ с именами таблицы выше
```

Полная матрица проверки — 21 экран × RU/EN × 640×360/1280×720/1920×1080 (126 снимков);
`tools/audit_layout.py` проверяет обрезания/наложения текста (`with_issues=0` на 126 прогонах);
описание дизайна, источники и рекомендации — `../report.md`, статус — `../PROGRESS.md`.
