# Атлас IBM Plex Sans — происхождение, лицензия, генерация v2 и хеши

## 1. Исходный шрифт (в репозиторий не коммитится)

| Параметр | Значение |
|---|---|
| Семейство / начертание | IBM Plex Sans Regular |
| Лицензия | SIL Open Font License 1.1 (текст: `atlas/OFL-IBM-Plex.txt`) |
| Copyright | Copyright © 2017 IBM Corp. with Reserved Font Name "Plex" |
| URL загрузки | `https://raw.githubusercontent.com/IBM/plex/bc6a7e4b37634eb79785d59781893db63ee3edcb/packages/plex-sans/fonts/complete/ttf/IBMPlexSans-Regular.ttf` |
| Репозиторий, коммит | `IBM/plex` @ `bc6a7e4b37634eb79785d59781893db63ee3edcb` (2026-11-12) |
| Релиз (GitHub API) | `@ibm/plex-sans@1.3.6`, published 2026-11-18 |
| Дата обращения | 2026-12-18 |
| Размер TTF | 207 768 байт (проверено при перегенерации 2026-12-18) |
| SHA-256 TTF | `b47ebd72b5ce53b60f909033ff84d6fc12358cc147e2981f8c321ad3f36246b6` (совпал) |

TTF в репозиторий не коммитился и при перегенерации скачивался во временный каталог вне
репозитория; в дистрибутив попадают только производные растровые атласы и текст лицензии.
В `assets/ui/` (зона T-074) эти артефакты будут перенесены/упакованы реализацией; здесь лежат
эталонные файлы для приёмки.

## 2. Воспроизведение генерации (v2 — grayscale AA + хинтинг + 5 strikes)

Требования среды: Windows PowerShell 5.1 + .NET `System.Drawing` (GDI+) и Python 3 (только
stdlib для `finalize_atlas.py`). Новых зависимостей в проект не добавляется.

```powershell
# 1) TTF скачать во временный каталог ВНЕ репозитория (URL выше), сверить SHA-256, затем:
powershell -NoProfile -ExecutionPolicy Bypass -File atlas/generate_atlas.ps1 `
  -TtfPath C:\Temp\IBMPlexSans-Regular.ttf -OutDir atlas
# 2) finalize_atlas.py запускается скриптом автоматически (или вручную):
python atlas/finalize_atlas.py atlas
# 3) проверка покрытия/атласов/правил:
python atlas/verify_coverage.py
```

Параметры растеризации (`generate_atlas.ps1` v2):
- **5 хинтованных strikes** из одного TTF (`GraphicsUnit.Pixel`):
  `ui_font_xs` 8 px, `ui_font_small` 12 px, `ui_font` 16 px, `ui_font_small_lg` 18 px,
  `ui_font_lg` 24 px. Соответствие `ui_ui_scale`: 0.5× → `xs`/`xs`, 1.0× → `font`/`small`,
  1.5× → `lg`/`small_lg` (см. `strike_tiers` в `metrics.json`).
- **Сглаживание и хинтинг:** `TextRenderingHint = AntiAliasGridFit` — grayscale-антиалиасинг
  (coverage 0..255, R8, 1 байт/пиксель) с хинтингом GDI+ (pre-baked hinted strike). Монохром
  0/255 и порог не используются.
- **Ячейки по фактическим границам:** для каждого strike рендерятся все 191 глиф на чёрный
  фон, измеряются глобальные границы ink относительно пера (`minX..maxX`, `minY..maxY`);
  `origin_x = 1 - minX`, `origin_y = 1 - minY`; `cell_w = origin_x + maxX + 2`,
  `cell_h = origin_y + maxY + 2` (по 1 px прозрачного поля). Размеры: 8 px → 10×12,
  12 px → 14×15, 16 px → 18×20, 18 px → 20×23, 24 px → 26×29. Baseline в ячейке =
  `origin_y + ascent_px` (`ascent_px = cellAscent * size / em`, `cellAscent=1025`, `em=1000`).
- **Advance:** `MeasureString` (`GenericTypographic`, совпадает с `hmtx` TTF) с округлением
  `AwayFromZero`; для пробела U+0020 — `round(236/1000 * size)` (GenericTypographic не
  измеряет хвостовой пробел); защита от наложения: `advance = max(advance, ink_maxX + 1)`.
- **Межбуквенный интервал (`letter_spacing_px`):** 8 px → 0, 12/16/18 px → 1, 24 px → 2;
  рендерер добавляет интервал между соседними глифами (не после последнего).
- **Сетка/атлас:** Power-of-two-атлас, сетка cols×rows подбирается по минимальной площади POT
  (кандидаты 16/20/24/28/32 колонок); символы в порядке возрастания кодовой точки.
  R8-файл `atlas_w * atlas_h` байт (coverage 0..255). PNG — 8-битный grayscale (color type 0),
  filter 0, zlib level 9, без метаданных (пишет `finalize_atlas.py`).
- **Пиксельная сетка/фильтр:** страйк рисуется 1:1 в физических пикселях экрана (без
  масштабирования текстуры), pen/baseline привязаны к целым пикселям; фильтр `NEAREST`.

Детерминизм: байты GDI+ `AntiAliasGridFit` зависят от версии Windows/шрифтовой подсистемы.
Канонические байты — закоммиченные `.r8`/PNG с хешами ниже; при расхождении на другой машине
сравнивать SHA-256 и использовать закоммиченные файлы (или перегенерировать и зафиксировать
новый хеш отдельным коммитом). `metrics.json`/`metrics.js` пересобираются из `.r8`.

## 3. Состав набора и несоответствие `ui_assets.md`

Итог: **191 глиф** в каждом из 5 strikes (одинаковый набор):
- ASCII 0x20–0x7E — 95;
- кириллица: А–Я (32), а–я (32), Ё, ё — 66;
- знаки (30): `« » — – · • ° ± × ÷ − ≈ ≥ ≤ ≠ № ✓ → ← ↑ ↓ ↔ … µ ² ³ ‹ › § ©`.

**Найдено расхождение с каноном `research/06_camera_ui/ui_assets.md` §1:** в официальном TTF
IBM Plex Sans Regular (cmap содержит 951 кодовую точку) отсутствуют символы, перечисленные в
каноне как часть `ui_font`: `★ U+2605`, `☆ U+2606`, `✕ U+2715`, а также геометрия
`◄ ► ▲ ▼ ● ○ ■ □ ◆ ◇`. Присутствуют: `✓`, `→ ← ↑ ↓`, `≥ ≤ №`, `« » — – · ° ± ×`.
В макетах символы `★☆◄►` не используются: рейтинг показан как `2/3` / `3/3`, стрелки
переключателей — `← →`, крест — `×`, статусы — CSS-квадами/текстом. Если для будущих строк
нужны `★☆◄►` и геометрия, их следует добавить либо в `ui_icons` (16×16 RGBA4444), либо
отдельными процедурными глифами (решение T-074/PO, см. отчёт §10).

## 4. Артефакты и SHA-256

| Файл | Размер | Формат | SHA-256 |
|---|---:|---|---|
| `ui_font_xs.r8` | 32 768 Б | 256×128, R8 AA 0..255 | `881054c31e40911efa302fdf6191296c7246c601eb03f0ce1a4bc6bb929ed7ff` |
| `ui_font_xs.png` | 3 118 Б | PNG 8-bit grayscale | `86b8f90ee27467b3c21e928a7517fb891bf79de272e91d4def530ce5d62bd74e` |
| `ui_font_small.r8` | 65 536 Б | 256×256, R8 AA 0..255 | `c1b779dc2e713a0eea5e74c54f6bc6fad3a446b8073c7adfe1086e7d896caf79` |
| `ui_font_small.png` | 4 264 Б | PNG 8-bit grayscale | `fdadec43f9b23035acfb0bb6a9a9937a5215ceb485834d7e2700af580becff0d` |
| `ui_font.r8` | 131 072 Б | 512×256, R8 AA 0..255 | `61a106fa2a1aac3eea7d5f89ea0867896cb24ad6c2993dc1bfc183e0f7ad4b75` |
| `ui_font.png` | 6 387 Б | PNG 8-bit grayscale | `7a8b156ec4846d4fe5bb062a1e9433b3d96282f987ad089f0ab822611bb24378` |
| `ui_font_small_lg.r8` | 131 072 Б | 512×256, R8 AA 0..255 | `00e9241090a3d6503cc3812fd4b78a6d980b63a4ecf8bb2c86162b0ee665a41c` |
| `ui_font_small_lg.png` | 7 253 Б | PNG 8-bit grayscale | `569c15f3638f23e62b338a9798797b8100acd8f42041d3ebbc4484a123f506f7` |
| `ui_font_lg.r8` | 262 144 Б | 512×512, R8 AA 0..255 | `fb8ef411b474860b022c335ba404af40cf3326f1e38d220e6d347c4243ffe067` |
| `ui_font_lg.png` | 10 353 Б | PNG 8-bit grayscale | `b35966ceb00cd955a7c984a9341ff80d1cd69ceb4fb48b8f106ac6e2c3163113` |
| `metrics.json` | 100 003 Б | UTF-8 JSON (`mt-ui-font-atlas-2`) | `98137526c40f4838a1bb76249b52aa95b0c52dd4074035c365be557eba48477b` |
| `metrics.js` | 100 137 Б | `window.MT_ATLAS = …` (вкл. data URI PNG) | `fbbef35da2bf42453e65397c7fcb20e5044a124e56180ecefe28652bc96d9b74` |
| `OFL-IBM-Plex.txt` | 4 456 Б | текст OFL 1.1 | `7e6b2818edbd8f6a01ae80641cc8f16a51080d08fb4e532be3a0b6f74adb07da` |

Суммарно R8: **622 592 Б = 608.0 КиБ** (0.93 % лимита VRAM 64 МиБ); PNG: 31 375 Б.
Примечание: хеши `metrics.json`/`metrics.js` зависят от включённых `png_data_uri`; при
перегенерации фиксировать новые значения в этом файле.

## 5. Метрики (из `metrics.json`)

| Strike | Кегль | Ячейка | Сетка | Атлас | R8 | origin | Baseline | Ascent / descent | line_height | tracking |
|---|---:|---|---|---|---:|---|---:|---|---:|---:|
| `ui_font_xs` | 8 px | 10×12 | 20×10 | 256×128 | 32 КиБ | 1, 1 | 9.2 | 8.2 / 2.2 | 11 px | 0 px |
| `ui_font_small` | 12 px | 14×15 | 16×17 | 256×256 | 64 КиБ | 1, 0 | 12.3 | 12.3 / 3.3 | 18 px | 1 px |
| `ui_font` | 16 px | 18×20 | 16×12 | 512×256 | 128 КиБ | 1, 0 | 16.4 | 16.4 / 4.4 | 22 px | 1 px |
| `ui_font_small_lg` | 18 px | 20×23 | 20×11 | 512×256 | 128 КиБ | 1, 0 | 18.45 | 18.45 / 4.95 | 27 px | 1 px |
| `ui_font_lg` | 24 px | 26×29 | 16×17 | 512×512 | 256 КиБ | 1, -2 | 22.6 | 24.6 / 6.6 | 33 px | 2 px |

Advance цифр 0–9: 5 / 7 / 10 / 11 / 14 px; пробела: 2 / 3 / 4 / 4 / 6 px.
`strike_tiers`: `≤0.75` → `xs`/`xs`; `≤1.25` → `ui_font`/`ui_font_small`;
иначе → `ui_font_lg`/`ui_font_small_lg`. В макетах `shared/atlas-text.js` выбирает ближайший
strike по `size_px` из ролей body/small (0.5× → 8 px, 1.0× → 16/12 px, 1.5× → 24/18 px),
рисует 1:1 в физических пикселях и привязывает pen/baseline к пиксельной сетке.

Примечание: старые v1-атласы (`ui_font` 16×16 ячейка, baseline 12, 1 бит/пиксель) удалены;
причина — обрезание диакритики Й/Ё на 16 px, неверный baseline (ascent 16.4 > 12), ячейка
16×16 меньше ascent+descent (20.8), наложение глифов (например, 12 px `ж` шириной 12 при
advance 9) и потеря читаемости при downscale 0.5×. Подробно — `report.md` §4–§5.
