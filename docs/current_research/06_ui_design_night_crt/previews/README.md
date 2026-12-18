# previews — ключевые снимки макетов 06_ui_design_night_crt

Подборка PNG для приёмки PO/оркестратором (снято headless Edge 2026-12-18 из
`variants/fosfor/index.html`, `embed=1`, без сети). Все изображения — реальные снимки макетов
(дизайн «Фосфор» / night-crt-osd), не ручные рендеры; суммарно 13 файлов, 551 854 Б.

| Файл | Экран | Разрешение | Язык | Что показывает |
|---|---|---|---:|---|
| `main-640x360-ru.png` | MAIN | 640×360 | RU | главное меню на минимальном разрешении (8 px strike) |
| `main-1280x720-ru.png` | MAIN | 1280×720 | RU | главное меню, базовое разрешение |
| `flight-640x360-ru.png` | FLIGHT | 640×360 | RU | HUD + OSD + индикаторы стиков (Mode 2, ARM) |
| `flight-1280x720-ru.png` | FLIGHT | 1280×720 | RU | то же на базовом разрешении |
| `settings-input-1280x720-ru.png` | SETTINGS_INPUT | 1280×720 | RU | ввод: режим стиков, мастер калибровки, привязки, deadzone/trim/endpoints |
| `calibration-640x360-ru.png` | CALIBRATION | 640×360 | RU | мастер калибровки, шаг 3/6 на 640×360 |
| `calibration-1280x720-ru.png` | CALIBRATION | 1280×720 | RU | шаги, live-стики, полосы каналов, проверка/кнопки |
| `calibration-1280x720-en.png` | CALIBRATION | 1280×720 | EN | английская локализация мастера |
| `bindings-1280x720-ru.png` | BINDINGS | 1280×720 | RU | функции/привязки MVP и post-MVP, автоопределение тумблера |
| `scrollbars-1280x720-ru.png` | SCROLLBARS | 1280×720 | RU | список 16 строк, модалка с переполнением, состояния/правила |
| `pid-rates-640x360-ru.png` | PID_RATES | 640×360 | RU | PID-таблица (левая сетка, границы ячеек) на 640×360 |
| `pid-rates-1280x720-ru.png` | PID_RATES | 1280×720 | RU | PID-таблица + рейты (post-MVP макет) |
| `pid-rates-1280x720-en.png` | PID_RATES | 1280×720 | EN | английская локализация, выбранная ячейка |

## Как переснять

Из `docs/current_research/06_ui_design_night_crt/` (Windows, Edge; temp-каталог вне репозитория):

```powershell
python tools/shot_matrix.py <tempdir> --screens MAIN,FLIGHT,SETTINGS_INPUT,CALIBRATION,BINDINGS,SCROLLBARS,PID_RATES --res 640x360,1280x720
python tools/analyze_shots.py <tempdir>
# затем выбрать нужные PNG из <tempdir> и скопировать в previews/ с именами таблицы выше
```

Полная матрица проверки — 20 экранов × RU/EN × 640×360/1280×720/1920×1080 (120 снимков);
описание дизайна, источники и рекомендации — `../report.md`, статус — `../PROGRESS.md`.
