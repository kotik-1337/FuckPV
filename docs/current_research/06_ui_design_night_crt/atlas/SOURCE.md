# Атлас IBM Plex Sans — происхождение, лицензия и хеши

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
| Размер TTF | 207 768 байт |
| SHA-256 TTF | `b47ebd72b5ce53b60f909033ff84d6fc12358cc147e2981f8c321ad3f36246b6` |

TTF в репозиторий не коммитился; в дистрибутив попадают только производные растровые атласы
и текст лицензии. В `assets/ui/` (зона T-074) эти артефакты будут перенесены/упакованы
реализацией; здесь лежат эталонные файлы для приёмки.

## 2. Воспроизведение генерации

Требования среды: Windows PowerShell 5.1 + .NET `System.Drawing` (GDI+) и Python 3 (только
stdlib для `finalize_atlas.py`). Новых зависимостей в проект не добавляется.

```powershell
# 1) TTF скачать во временный каталог ВНЕ репозитория (URL выше), затем:
powershell -NoProfile -ExecutionPolicy Bypass -File atlas/generate_atlas.ps1 `
  -TtfPath C:\Temp\IBMPlexSans-Regular.ttf -OutDir atlas
# 2) finalize_atlas.py запускается скриптом автоматически (или вручную):
python atlas/finalize_atlas.py atlas
# 3) проверка покрытия строк всех макетов глифами атласа:
python atlas/verify_coverage.py
```

Параметры растеризации (`generate_atlas.ps1`):
- кегль 16 px и 12 px из одного TTF (`GraphicsUnit.Pixel`);
- `TextRenderingHint = SingleBitPerPixelGridFit` (монохром без сглаживания; порог > 64);
- холст ячейки 16×16, сетка 16×16, атлас 256×256, baseline в ячейке y = 12;
- символы укладываются в ячейки в порядке возрастания кодовой точки;
- `advance` = округлённая ширина `MeasureString` (GenericTypographic), хранится в `metrics.json`;
- `.r8` — 65 536 байт, значения только 0/255; PNG — 8-битный grayscale (color type 0), filter 0,
  zlib level 9, без метаданных (пишет `finalize_atlas.py`).

Детерминизм: GDI+ хинтование может зависеть от версии Windows/шрифтовой подсистемы. Канонические
байты — закоммиченные `.r8`/PNG с хешами ниже; при расхождении на другой машине сравнивать
SHA-256 и использовать закоммиченные файлы (или перегенерировать и зафиксировать новый хеш
отдельным коммитом). `metrics.json`/`metrics.js` пересобираются из `.r8`.

## 3. Состав набора и несоответствие `ui_assets.md`

Итог: **191 глиф**, 256 ячеек (16×16) — запас 65 ячеек.
- ASCII 0x20–0x7E — 95;
- кириллица: А–Я (32), а–я (32), Ё, ё — 66;
- знаки (30): `« » — – · • ° ± × ÷ − ≈ ≥ ≤ ≠ № ✓ → ← ↑ ↓ ↔ … µ ² ³ ‹ › § ©`.

**Найдено расхождение с каноном `research/06_camera_ui/ui_assets.md` §1:** в официальном TTF
IBM Plex Sans Regular (cmap содержит 951 кодовую точку) отсутствуют символы, перечисленные в
каноне как часть `ui_font`: `★ U+2605`, `☆ U+2606`, `✕ U+2715`, а также геометрия `◄ ► ▲ ▼ ● ○ ■ □ ◆ ◇`.
Присутствуют: `✓`, `→ ← ↑ ↓`, `≥ ≤ №`, `« » — – · ° ± ×`. В макетах символы `★☆◄►` не
используются: рейтинг показан как `2/3` / `3/3`, стрелки переключателей — `← →`, крест — `×`,
статусы — CSS-квадами/текстом. Если для будущих строк нужны `★☆◄►` и геометрия, их следует
добавить либо в `ui_icons` (16×16 RGBA4444), либо отдельными процедурными глифами (решение T-074/PO,
см. отчёт §10).

## 4. Артефакты и SHA-256

| Файл | Размер | Формат | SHA-256 |
|---|---:|---|---|
| `ui_font.r8` | 65 536 Б | 256×256, R8, 0/255 | `ba0a6afb33fa8d458fc3ab07a964e2571bbdbd2906c4c9baadf50cc13b355337` |
| `ui_font.png` | 2 453 Б | PNG 8-bit grayscale | `c1c693a862943284738c87b900b85ef2374eb1c5e91e5a009527998beff59acd` |
| `ui_font_small.r8` | 65 536 Б | 256×256, R8, 0/255 | `ae136fe1723216bc342e5b66ccd8e273ecbf49cb110efb8d3a9698fd1be5859a` |
| `ui_font_small.png` | 1 956 Б | PNG 8-bit grayscale | `31cae2a89afc0ff2d73d689518e5ed40f9057fdea8a16e5012475aa24043b240` |
| `metrics.json` | — | UTF-8 JSON | `b95e250268572f2e113d3715db8cfda51efbaabe877596f11a0caf87be5b946a` |
| `metrics.js` | — | `window.MT_ATLAS = …` (вкл. data URI PNG) | `43336c9d6cc12113fcf660c2a951e3da9a2b94b37ada3729b7d160130b7200a0` |
| `OFL-IBM-Plex.txt` | — | текст OFL 1.1 | `7e6b2818edbd8f6a01ae80641cc8f16a51080d08fb4e532be3a0b6f74adb07da` |

Примечание: хеши `metrics.json`/`metrics.js` зависят от включённого в них `png_data_uri`;
при перегенерации фиксировать новые значения в этом файле.

## 5. Метрики (из `metrics.json`)

| Поле | `ui_font` | `ui_font_small` |
|---|---|---|
| Кегль | 16 px | 12 px |
| Ячейка / сетка | 16×16 / 16×16 | 16×16 / 16×16 |
| Атлас | 256×256 R8 | 256×256 R8 |
| Baseline в ячейке | 12 px | 12 px (общая база с 16 px) |
| ascent / descent / leading | 16.4 / 4.4 / 1 | 12.3 / 3.3 / 2 |
| line_height | 22 px | 18 px |
| Advance цифр 0–9 | 10 px (моноширинно) | 7 px |
| Advance пробела | 4 px | 3 px |
| Средний advance | 9.38 px | 7.02 px |

`ui_font_small` — отдельный растровый атлас из того же TTF (12 px, та же сетка/ячейка/baseline),
что упрощает будущую реализацию: UV-формула и размер текстуры совпадают с `ui_font`, меняется
только `mt_id_t`/`font_rev` и таблица advance. Альтернатива «масштабировать 16 px атлас в 0.75»
в макетах не используется (дала бы неровные пиксели).
