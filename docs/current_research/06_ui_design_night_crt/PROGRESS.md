# PROGRESS — 06_ui_design_night_crt (продолжение 2026-12-18: типографика и атласы v2)

**Статус:** ресёрч продолжен: вопросы сглаживания, генерации малых атласов, хинтинга и размера
атласа закрыты; `report.md` — **draft** (открыты TODO 1–3, `previews/` и приёмка PO/оркестратора).
**Ветка:** `research/06-ui-design-night-crt` (от `main` `29d5e77`, PR #78).
**Рабочая папка:** `docs/current_research/06_ui_design_night_crt/`.
**PR:** https://github.com/kotik-1337/FuckPV/pull/78 (draft, docs-only, **не сливать**).
**Решение PO:** дизайн `night-crt-osd`, шрифт `IBM Plex Sans`; T-074 **не начинать** до приёмки
ресёрча и отдельного указания PO.

---

## 1. Что сделано в этом раунде (2026-12-18)

### Типографика и растровые атласы v2 (главное)
- `atlas/generate_atlas.ps1` переписан (v2): GDI+ `AntiAliasGridFit` (grayscale-AA 0..255) +
  **5 хинтованных strikes**: `ui_font_xs` 8 px, `ui_font_small` 12 px, `ui_font` 16 px,
  `ui_font_small_lg` 18 px, `ui_font_lg` 24 px. Ячейки по глобальным границам ink:
  10×12 / 14×15 / 18×20 / 20×23 / 26×29; baseline = `origin_y + ascent`; advance из
  `MeasureString` (GenericTypographic, совпадает с `hmtx`), пробел = 236/1000 em, защита
  `advance ≥ ink_maxX+1`; `letter_spacing` 0/1/1/1/2 px; POT-атласы 256×128 / 256×256 /
  512×256 / 512×256 / 512×512.
- Причина дефектов v1 зафиксирована: ячейка 16×16 < ascent+descent (20.8), baseline 12 ≠
  ascent 16.4 (обрезка верха), `SingleBitPerPixelGridFit` искажает ширины (12 px `ж` 12 px при
  advance 9), 1-битный nearest-downscale 0.5× убивает штрихи; в старом 16 px атласе `Ё` = `Е`,
  `Й` без кратки.
- `atlas/finalize_atlas.py` обновлён: произвольные POT-размеры/наборы из `metrics.json`, PNG
  grayscale 8-bit (filter 0, zlib 9), SHA-256, `metrics.js` с data URI; AA 0..255 допускается.
- `atlas/metrics.json` (`mt-ui-font-atlas-2`) и `metrics.js` перегенерированы; `atlas/SOURCE.md`
  обновлён (параметры v2, метрики, SHA-256 всех `.r8`/PNG/metrics).
- TTF скачан во временный каталог вне репозитория, SHA-256 сверён
  (`b47ebd72…f36246b6` — совпал), в репозиторий не коммитился.
- Итог: **191 глиф × 5 strikes**, R8 суммарно **622 592 Б (608.0 КиБ = 0.93 % VRAM 64 МиБ)**,
  PNG 31 375 Б, `metrics.js` 100 137 Б; максимум 512×512 (≤ WebGL1 max texture size ≥2048).
- `atlas/verify_coverage.py` обновлён: проверяет SHA-256/размеры/сетку/`cell`, наличие AA
  (значения 1..254), `Й≠И` и `Ё≠Е` во всех strikes, одинаковый набор глифов, покрытие строк,
  запреты CSS/HTML. Прогон — **PASS** (`html=3 css=3 used=168/191 fonts=5 r8=622592B errors=0`).

### Рендерер и макеты
- `shared/atlas-text.js` переписан (v2): загрузка 5 PNG (coverage 0..255), выбор страйка по
  физическому масштабу (`0.5× → 8 px`, `1.0× → 16/12 px`, `1.5× → 24/18 px`, min 8 px),
  canvas в физических пикселях 1:1 (пиксель атласа = пиксель экрана), pixel-snap пера и
  baseline, grayscale-альфа-смешивание с тинтом из `color`, bold = двойной эмит +1/2 физ. px,
  `letter_spacing` между глифами, `setScale()`.
- `shared/mock.js`: `MTText.setScale(s)` вызывается из `applyLayout()` (embed и интерактив).
- `shared/mock.css`: `image-rendering: pixelated` сохранён; TODO 6 — `.srow .sv` сетка
  `14px 1fr 14px` шириной 212 px (стрелки `←`/`→` строго в колонках, значение по центру),
  `.sel-strip` — сетка `1fr 14px 92px 14px`.
- `tools/build_mockups.py`: `srow()` всегда выдаёт 3 колонки (placeholders для `arrows="none"`/
  action), обновлены строки лицензий/подписи компонентов/карточка типографики (AA, 5 strikes,
  512×256); `components.html`/`index.html` пересобраны.
- `index.html`: легенда обновлена (5 хинтованных grayscale-AA страйков, 8…24 px, 1:1).
- TODO 4–7 закрыты: сглаживание (4), Й/Ё и диакритика (5), стрелки селекторов (6),
  letter-spacing (7). TODO 1–3 (калибровка, стики, скроллбары) остаются открытыми.
- Визуальная проверка: 96 снимков (16 экранов × RU/EN × 640×360/1280×720/1920×1080) — `bad=0`,
  `analyze_shots`: `empty=0`; просмотрены `MAIN`, `LEVELS`, `SETTINGS_*`, `MODALS`,
  `COMPONENTS_1/2` на 640/1280/1920 — диакритика/стрелки/читаемость в порядке.

### Отчёт и артефакты
- `report.md` написан по `TEMPLATE-report.md` (статус **draft**; разделы 1–11 + приложения,
  таблицы альтернатив по сглаживанию/хинтингу/размеру, расчёты 256 vs 512/608 КиБ, рекомендации
  для `ui_layer` T-074, источники с разделением факты/оценки).
- `README.md` обновлён под v2 (структура, страйки, перегенерация, проверки).
- `atlas/coverage_report.{json,md}`, `colors/contrast_report.{json,md}` перегенерированы.

### Что ещё НЕ готово
- TODO 1–3 (`PROGRESS.md` §2): мастер калибровки пульта, индикаторы стиков, скроллбары для
  маленьких окон — не выполнялись в этом раунде.
- `previews/` — не добавлялись (снимки проверки — во временном каталоге вне репозитория).
- Ревью/приёмка оркестратором и PO не завершены; **PR не сливать**; T-074 не начинать.
- Кросс-машинная воспроизводимость GDI+ не проверялась (канон — закоммиченные `.r8`/PNG + SHA-256).

---

## 2. TODO-статус (после продолжения)

| # | Пункт | Статус | Комментарий |
|---|---|---|---|
| 1 | Калибровка пульта (мастер, биндинги, автоопределение тумблера) | **OPEN** | не выполнялось в этом раунде; требует изучения лучших практик FPV-симуляторов и отдельного дизайна |
| 2 | Индикаторы стиков (квадраты с крестиками/точками) | **OPEN** | не выполнялось в этом раунде |
| 3 | Скроллбары для маленьких окон | **OPEN** | в компонентах есть пример скроллбара, но общий дизайн скроллинга/маленьких окон не проработан |
| 4 | Сглаживание шрифтов (640×360) | **DONE** | grayscale-AA хинтованные страйки 8/12/16/18/24, 1:1 физ. px, выбор по масштабу; `atlas-text.js` v2; отчёт §3.1/§4.3 |
| 5 | Й/Ё и диакритика/выносные | **DONE** | ячейки по bbox, baseline от ascent; `verify_coverage.py` проверяет `Й≠И`, `Ё≠Е`; «СВОБОДНЫЙ ПОЛЁТ» корректен |
| 6 | Стрелки `←/→` строго друг под другом, текст по центру | **DONE** | `.srow .sv` сетка 14px/212px/14px, `.sel-strip` сетка; placeholders для action/none |
| 7 | Межбуквенный интервал (letter-spacing) | **DONE** | `letter_spacing_px` 0/1/1/1/2 в метриках; защита `advance ≥ ink_maxX+1` |
| A1 | Корректная генерация малых атласов (ячейки/baseline/advance/покрытие) | **DONE** | `generate_atlas.ps1` v2, `finalize_atlas.py`; метрики/атласы/хеши обновлены |
| A2 | Хинтинг растровых атласов: исследование + реализация | **DONE** | pre-baked GDI+ `AntiAliasGridFit`; таблица альтернатив в `report.md` §3.2; детерминизм через SHA-256 |
| A3 | Размер атласа: расчёт 256 vs 512/страницы/R8 vs RGBA | **DONE** | 5 POT R8 = 608 КиБ (0.93 %); 256×256 недостаточно для 16 px; отчёт §3.3/§7 |
| A4 | Обновление `verify_coverage.py`, `SOURCE.md`, проверок | **DONE** | проверки покрытия/атласов/хешей/AA; `SOURCE.md` v2; 96 снимков + анализ |
| A5 | Полный `report.md` по шаблону | **DONE (draft)** | разделы 1–11 + приложения; статус draft из-за TODO 1–3 и приёмки PO |
| A6 | `previews/` | **OPEN** | не добавлялись; при желании — после закрытия TODO 1–3 |

---

## 3. Как продолжить (команды)

1. `git fetch origin && git checkout research/06-ui-design-night-crt` (PR #78).
2. Читать: `README.md`, `report.md`, `atlas/SOURCE.md`, `atlas/coverage_report.md`,
   `tools/build_mockups.py`, `shared/atlas-text.js`, `shared/mock.css`.
3. Шрифт: TTF в репозитории отсутствует; для перегенерации скачать по URL из `atlas/SOURCE.md`
   во временный каталог **вне** репозитория, сверить SHA-256 и выполнить:
   `powershell -NoProfile -ExecutionPolicy Bypass -File atlas/generate_atlas.ps1 -TtfPath <путь> -OutDir atlas`
   (Windows PowerShell 5.1 + .NET `System.Drawing`; TTF не коммитить).
4. Проверки (из `docs/current_research/06_ui_design_night_crt/`):
   - `python atlas/verify_coverage.py` — покрытие/атласы/хеши/правила;
   - `python tools/build_mockups.py` — пересборка HTML;
   - `python colors/contrast.py` — WCAG-отчёт;
   - `python tools/shot_matrix.py <tempdir>` и `python tools/analyze_shots.py <tempdir>` —
     снимки/анализ (Edge; temp вне репозитория);
   - `python scripts/check_mojibake.py --root <repo>`.
5. Правки вносить в `tools/build_mockups.py` / `shared/*` / `atlas/generate_atlas.ps1` /
   `finalize_atlas.py` и перегенерировать артефакты; не править `research/`, код,
   `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, чужие отчёты.
6. После закрытия TODO 1–3 и `previews/` — обновить `report.md` (статус review), README,
   закоммитить, запушить в ту же ветку, обновить PR (не сливать); далее ревью/приёмка
   оркестратором/PO. **T-074 не начинать** без отдельного указания PO.
