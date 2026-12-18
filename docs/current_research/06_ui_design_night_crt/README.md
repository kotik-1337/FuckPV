# 06_ui_design_night_crt — детальные макеты UI FuckPV (night-crt-osd, IBM Plex Sans)

Исследование дополняет `research/06_camera_ui` и `docs/current_research/05_ui_design` в рамках
решения PO от 2026-12-18 (концепция **night-crt-osd**, шрифт **IBM Plex Sans**, растровый атлас).
**Статус: WIP (paused, 2026-12-18).** Главный документ — `report.md` (заглушка WIP); прогресс, пробелы и TODO после возобновления — `PROGRESS.md`. PR: https://github.com/kotik-1337/FuckPV/pull/78 (draft, WIP — не сливать); T-074 не начинать.

## Как открыть макеты (офлайн, без сети)

1. Откройте `index.html` в Chrome/Edge (двойной клик или `file://…/06_ui_design_night_crt/index.html`).
   Просмотрщик позволяет выбрать:
   - **вариант**: V1 «Фосфор», V2 «Янтарь», V3 «Циан»;
   - **экран**: MAIN, LEVELS, FLIGHT, PAUSE, MODALS, 6 вкладок SETTINGS, PID_RATES (post-MVP),
     GARAGE (post-MVP), BOOT, COMPONENTS 1/2;
   - **язык**: RU / EN;
   - **разрешение**: 640×360 (0.5×), 1280×720 (1.0×), 1920×1080 (1.5×) — кадр рендерится в
     iframe ровно в этом разрешении, масштаб `min(w/1280, h/720)`, `image-rendering: pixelated`;
   - **поля (safe area)** — оверлей 64×36 (5 %).
2. Напрямую (если iframe ограничен политикой браузера для `file://`):
   `variants/v1-fosfor/index.html` (аналогично `v2-amber`, `v3-cyan`), `components.html`.
   Параметры URL: `?screen=MAIN&lang=ru&res=1280x720&safe=1`; для `components.html`: `?part=1|2`.
   Встраиваемый режим для headless-снимков: `?embed=1&screen=…&lang=…&res=…`.
3. Вся вёрстка — только design-time HTML/CSS; рантайм — императивный `ui_layer` (C17,
   `RR_PASS_UI`, ≤ 2048 команд). CSS-шрифтов и внешних URL нет; весь видимый текст рисуется
   из растрового атласа `atlas/ui_font.*` (16 px) и `atlas/ui_font_small.*` (12 px) через
   `shared/atlas-text.js` (canvas, пиксели копируются из атласа, tint по CSS `color`).

## Структура папки

```text
06_ui_design_night_crt/
├── report.md                    отчёт Deep Researcher (WIP/заглушка; полный — TODO)
├── README.md                    этот файл
├── index.html                   офлайн-галерея/просмотрщик (вариант/экран/язык/разрешение/поля)
├── shared/
│   ├── atlas-text.js            рендерер текста из атласа (RU/EN, wrap, alignment, bold, preload)
│   ├── mock.css                 общая сетка 1280×720, компоненты, safe area
│   ├── mock.js                  переключение экранов/языка/разрешения в страницах вариантов
│   ├── viewer.css, viewer.js    оболочка просмотрщика
├── variants/
│   ├── v1-fosfor/{index.html,components.html,style.css}   V1 «Фосфор»
│   ├── v2-amber/{index.html,components.html,style.css}    V2 «Янтарь»
│   └── v3-cyan/{index.html,components.html,style.css}     V3 «Циан»
├── atlas/
│   ├── generate_atlas.ps1       TTF → .r8 + metrics.json (Windows PowerShell, System.Drawing/GDI+)
│   ├── finalize_atlas.py        .r8 → PNG grayscale 8-bit + metrics.js (data URI), хеши
│   ├── verify_coverage.py       автопроверка глифов/правил (внешние ссылки, font-family, литералы)
│   ├── metrics.json             codepoint→cell/advance, line_height, baseline, хеши
│   ├── metrics.js               то же + встроенные PNG (data URI) для file://
│   ├── ui_font.{r8,png}         IBM Plex Sans 16 px, 256×256 R8, 191 глиф, 16×16 ячеек
│   ├── ui_font_small.{r8,png}   IBM Plex Sans 12 px, 256×256 R8, та же сетка/baseline
│   ├── SOURCE.md                URL/коммит/дата/SHA-256 TTF, параметры генерации, хеши
│   ├── OFL-IBM-Plex.txt         лицензия SIL OFL 1.1
│   └── coverage_report.{json,md} отчёт проверки покрытия и правил
├── colors/
│   ├── contrast.py              расчёт WCAG 2.1 для трёх палитр
│   └── contrast_report.{json,md}
├── tools/
│   ├── build_mockups.py         детерминированная генерация HTML вариантов из описателей
│   ├── shot_matrix.py           headless-съёмка (Edge) всех экранов/языков/разрешений в temp
│   └── analyze_shots.py         анализ PNG (размер, пустота, доля цвета у краёв)
└── previews/                    TODO после возобновления (в текущем WIP отсутствует)
```

## Перегенерация и проверки

```powershell
# атлас (TTF скачать вне репозитория; URL и SHA-256 — в atlas/SOURCE.md)
powershell -NoProfile -ExecutionPolicy Bypass -File atlas/generate_atlas.ps1 `
  -TtfPath <путь_к_IBMPlexSans-Regular.ttf> -OutDir atlas
python atlas/verify_coverage.py          # покрытие глифов + запреты (font-family, URL, литералы)

# макеты (после правок tools/build_mockups.py)
python tools/build_mockups.py
python atlas/verify_coverage.py

# контраст WCAG
python colors/contrast.py

# проверка на разрешениях 640×360 / 1280×720 / 1920×1080 (headless Edge, вне репозитория)
python tools/shot_matrix.py C:\Temp\shots06
python tools/analyze_shots.py C:\Temp\shots06
```

TTF в репозиторий не коммитится; в `atlas/` лежат только производные атласы и лицензия OFL.
Открытие `index.html` и страниц вариантов не требует сети и локального сервера.
