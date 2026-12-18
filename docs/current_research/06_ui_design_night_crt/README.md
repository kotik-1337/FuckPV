# 06_ui_design_night_crt — детальные макеты UI FuckPV (night-crt-osd, IBM Plex Sans)

Исследование дополняет `research/06_camera_ui` и `docs/current_research/05_ui_design` в рамках
решения PO от 2026-12-18 (концепция **night-crt-osd**, шрифт **IBM Plex Sans**, растровый атлас).
**Статус: review** (2026-12-18: типографика/атласы v2, TODO 1–3 — калибровка/биндинги,
индикаторы стиков, скроллбары, PID-таблица, `previews/` — закрыты; раунд ревью PO: ellipsis +
тултипы полной строки, tip «?», TEXT BOX со скроллом, модалки без скролла (растут по высоте),
аудит вёрстки 126 прогонов — закрыты; ждёт приёмки PO/оркестратора).
Главный документ — `report.md`; прогресс и открытые пункты — `PROGRESS.md`. PR:
https://github.com/kotik-1337/FuckPV/pull/78 (docs-only, **не сливать**); T-074 не начинать до
приёмки ресёрча и отдельного указания PO.

## Как открыть макеты (офлайн, без сети)

1. Откройте `index.html` в Chrome/Edge (двойной клик или `file://…/06_ui_design_night_crt/index.html`).
   Дизайн один: **«Фосфор»** (`night-crt-osd`). Просмотрщик позволяет выбрать:
    - **экран**: MAIN, LEVELS, FLIGHT, PAUSE, MODALS, 6 вкладок SETTINGS, CALIBRATION, BINDINGS,
      SCROLLBARS, TIPS (ellipsis + тултип, tip «?», TEXT BOX), PID_RATES (post-MVP), GARAGE (post-MVP),
      BOOT, COMPONENTS 1/3–3/3;
   - **язык**: RU / EN;
   - **разрешение**: 640×360 (0.5×), 1280×720 (1.0×), 1920×1080 (1.5×) — кадр рендерится в
     iframe ровно в этом разрешении, масштаб `min(w/1280, h/720)`, `image-rendering: pixelated`;
   - **поля (safe area)** — оверлей 64×36 (5 %).
2. Напрямую (если iframe ограничен политикой браузера для `file://`):
   `variants/fosfor/index.html`, `components.html`.
   Параметры URL: `?screen=MAIN&lang=ru&res=1280x720&safe=1`; для `components.html`: `?part=1|2|3`.
   Встраиваемый режим для headless-снимков: `?embed=1&screen=…&lang=…&res=…`.
   Диагностика: `&tip=<id>` принудительно открывает тултип (для превью), `&audit=1` пишет
   `<pre id="audit-out">` с находками обрезаний/наложений.
3. Вся вёрстка — только design-time HTML/CSS; рантайм — императивный `ui_layer` (C17,
   `RR_PASS_UI`, ≤ 2048 команд). CSS-шрифтов и внешних URL нет; весь видимый текст рисуется
   из растровых атласов IBM Plex Sans (5 хинтованных grayscale-AA strikes 8/12/16/18/24 px,
   R8 0..255) через `shared/atlas-text.js` (canvas, пиксели копируются из атласа 1:1 в
   физические пиксели, tint по CSS `color`, `letter_spacing`). На 640×360 выбирается страйк 8 px,
   на 1280×720 — 16/12 px, на 1920×1080 — 24/18 px; pen/baseline привязаны к пиксельной сетке.

## Структура папки

```text
06_ui_design_night_crt/
├── report.md                    отчёт Deep Researcher (review; макеты/атласы/калибровка/стики/скроллбары)
├── README.md                    этот файл
├── PROGRESS.md                  статусы TODO, что сделано/открыто, команды
├── index.html                   офлайн-галерея/просмотрщик (экран/язык/разрешение/поля)
├── shared/
│   ├── atlas-text.js            рендерер текста v2 (AA, 5 strikes, 1:1 px, letter-spacing, ellipsis U+2026)
│   ├── tooltip.js               тултип полной строки и tip «?» (ховер/фокус, 300/80/10 000 мс, safe area)
│   ├── mock.css                 общая сетка 1280×720, компоненты, safe area, ellipsis/tip/tooltip, TEXT BOX
│   ├── mock.js                  переключение экранов/языка/разрешения; MTText.setScale; ?tip/?audit
│   ├── viewer.css, viewer.js    оболочка просмотрщика
├── variants/
│   └── fosfor/{index.html,components.html,style.css}      «Фосфор» (night-crt-osd)
├── atlas/
│   ├── generate_atlas.ps1       TTF → .r8 + metrics.json (v2: GDI+ AntiAliasGridFit, 5 strikes)
│   ├── finalize_atlas.py        .r8 → PNG grayscale 8-bit + metrics.js (data URI), хеши
│   ├── verify_coverage.py       покрытие/атласы/хеши/AA/диакритика/правила (внешние ссылки и т.п.)
│   ├── metrics.json             codepoint→cell/col/row/advance, ячейки, baseline, tracking, хеши
│   ├── metrics.js               то же + встроенные PNG (data URI) для file://
│   ├── ui_font_xs.{r8,png}      8 px, 256×128 R8 AA (×0.5: body+small)
│   ├── ui_font_small.{r8,png}   12 px, 256×256 R8 AA (×1.0 small)
│   ├── ui_font.{r8,png}         16 px, 512×256 R8 AA (×1.0 body)
│   ├── ui_font_small_lg.{r8,png} 18 px, 512×256 R8 AA (×1.5 small)
│   ├── ui_font_lg.{r8,png}      24 px, 512×512 R8 AA (×1.5 body)
│   ├── SOURCE.md                URL/коммит/дата/SHA-256 TTF, параметры v2, хеши артефактов
│   ├── OFL-IBM-Plex.txt         лицензия SIL OFL 1.1
│   └── coverage_report.{json,md} отчёт проверки покрытия/атласов/правил
├── colors/
│   ├── contrast.py              расчёт WCAG 2.1 для палитры «Фосфор»
│   └── contrast_report.{json,md}
├── tools/
│   ├── build_mockups.py         детерминированная генерация HTML макета из описателей
│   ├── shot_matrix.py           headless-съёмка (Edge) всех экранов/языков/разрешений в temp
│   ├── analyze_shots.py         анализ PNG (размер, пустота, доля цвета у краёв)
│   └── audit_layout.py          headless-аудит обрезаний/наложений (?audit=1) по 126 прогонам
└── previews/                    22 PNG ключевых экранов (640×360/1280×720, RU/EN) + README.md
```

## Перегенерация и проверки

```powershell
# атлас v2 (TTF скачать вне репозитория; URL и SHA-256 — в atlas/SOURCE.md)
powershell -NoProfile -ExecutionPolicy Bypass -File atlas/generate_atlas.ps1 `
  -TtfPath <путь_к_IBMPlexSans-Regular.ttf> -OutDir atlas
python atlas/verify_coverage.py          # покрытие + атласы/хеши/AA/диакритика + запреты

# макеты (после правок tools/build_mockups.py)
python tools/build_mockups.py
python atlas/verify_coverage.py

# контраст WCAG
python colors/contrast.py

# проверка на разрешениях 640×360 / 1280×720 / 1920×1080 (headless Edge, вне репозитория)
python tools/shot_matrix.py C:\Temp\shots06
python tools/analyze_shots.py C:\Temp\shots06
python tools/audit_layout.py                 # 126 прогонов: обрезания/наложения текста (0 находок)
# тултип в превью: --extra "tip=demo-ell" --suffix -ell (см. previews/README.md)

# гигиена кодировки (из корня репозитория)
python scripts/check_mojibake.py --root <repo>
```

TTF в репозиторий не коммитится; в `atlas/` лежат только производные атласы и лицензия OFL.
Открытие `index.html` и страниц макета не требует сети и локального сервера.
Итог текущей проверки: `verify_coverage.py` — PASS (191 глиф, 5 strikes, 171 используется,
включая `…` U+2026 и `?` U+003F, 622 592 Б R8 = 608 КиБ, 0 ошибок); `shot_matrix` — 126 снимков
(21 экран × RU/EN × 3 разрешения), `bad=0`; `analyze_shots` — `empty=0`; `audit_layout` — 126
прогонов, `with_issues=0`, `errors=0`; `contrast.py` — PASS (включая scroll/stick/tip);
`previews/` — 22 PNG (1 019 002 Б).
