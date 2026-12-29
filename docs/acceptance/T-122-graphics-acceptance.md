# T-122 — полная графическая приёмка на GeForce 9600 GT (отчёт)

Дата: 2026-12-29
Ветка: `task/T-122-graphics-acceptance` (база: `main` `11531e6`, после PR #247)
Область: только документация — `docs/perf/mt_app.md`, `docs/perf/render_retro.md`,
`docs/acceptance/T-122-graphics-acceptance.md`, выбранные PNG в `docs/perf/t122/`.
Код, тесты, CMake, `include/mt_api/`, `research/`, чужие доки,
`docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md` и пользовательские JSON
(`input_profile_custom.json`, `settings_calibration.json`, `settings_ui.json`)
не изменялись.

## 1. Что проверялось

Полная приёмка T-122 по строке STATUS: реальные прогоны графического бенчмарка
T-137 на стенде GeForce 9600 GT с закрытием обязательных разрешений PO
**1280x720, 1366x768, 1600x900, 1920x1080**, сценариев `stage4` (race_ring),
`stage4-bando`, `snr`, режимов `window`/`borderless` (+ `fullscreen` отдельно),
пресетов **Performance** и **Competitive** и ключевых настроек T-122
(внутренний масштаб, visibility, постобработка); визуальная проверка
скриншотов/SSIM; обновление `docs/perf`; проверка цели **60+ FPS и p95 ≤ 16,7 мс**
без ослабления порогов и без маскировки недостижения.

## 2. Стенд, сборка и методика

- **Стенд:** Windows 10 Enterprise LTSC 10.0.19044 x64; AMD Ryzen 5 3600 (6C/12T);
  16 ГБ RAM; **NVIDIA GeForce 9600 GT** (1 ГБ, драйвер 21.21.13.4201, GL 3.3.0,
  `GL_RENDERER=GeForce 9600 GT/PCIe/SSE2`, GLSL 3.30 NVIDIA via Cg compiler); экран
  1920×1080@60 Гц. Betaflight 4.5.1 — единственный FC backend (cleanroom удалён,
  ADR-045).
- **Сборка:** свежий комплект `output/t137-benchmark` (bf-only, 611 файлов, 29,69 МБ),
  `mt_app.exe` SHA-256 `b5dc98301089ca18f536512c49134701f12f3f5b40adc89950d61d764cc1e79f`;
  дата/время прогонов — 2026-12-29 (UTC 12:53–13:25; чистые сессии 13:16–13:25).
- **План замеров:** временный `output/t122-acceptance/plan-t122-acceptance.json`
  (вне git), 13 конфигураций на сценарий:
  - Performance (эквивалент `k_presets[0]`: `scale=25`, `quality=medium`,
    `post 2/9` = optics+grade, visibility `contrast_presharp` 1.5/1.0, OSD/HUD on):
    4 разрешения PO в `window`, `1920x1080 borderless`, `1920x1080 fullscreen`;
  - Competitive (эквивалент `k_presets[1]`: `scale=30`, `quality=medium`,
    все 3 прохода + AGC+vignette → `post 5/9`, visibility `contrast_presharp`):
    `1280x720 window`, `1920x1080 window`, `1920x1080 borderless`;
  - ключевые настройки (Performance base, 1920x1080 window): `scale=50`,
    `scale=100` (native), `visibility=off`, `post_enabled=false` (`post 0/9`).
- **Протокол:** для каждого сценария отдельная сессия T-137-бенчмарка:
  `--frames 140 --repeats 3 --warmup 1 --vsync 0`, последовательно на одном стенде;
  40 запусков `mt_app` на сценарий (1 warmup + 39 измеренных), всего **120 реальных
  запусков** (117 измеренных + 3 прогрева). Не все 345 конфигураций плана `full`
  запускались: 13 конфигураций покрывают обязательные разрешения/режимы/пресеты и
  ключевые рычаги T-122; полный перебор качества/CRT/SSAA/scale 125 оставлен T-124
  (обоснование и `coverage_missing` — `docs/perf/mt_app.md` §15.1).
- **Соответствие пресетам:** бенчмарк пишет снимок `settings_graphics.json`
  (`preset=custom`, `base_preset=performance`), приложение нормализует его и в
  `mt_app: OK` подтверждает: Performance → `gfx_preset=performance, custom=0,
  scale=25, passes=5, effects=0`; Competitive → `gfx_preset=competitive,
  base=competitive, custom=0, scale=30, passes=7, effects=5` (`post 5/9`).
  Competitive-план помечен `minor_bundle=medium` (13 минорных полей OSD/HUD/камеры
  как у Performance), сильные поля переопределены; фактический пресет подтверждён
  `reported` каждого прогона.
- **Команды:**
  ```powershell
  output\t137-benchmark\python\python.exe output\t137-benchmark\mt_gfx_bench.py `
    --exe output\t137-benchmark\mt_app.exe --data-dir output\t137-benchmark\data `
    --plan-file output\t122-acceptance\plan-t122-acceptance.json `
    --scenario <stage4|stage4-bando|snr> --frames 140 --repeats 3 --warmup 1 `
    --out-dir output\t122-acceptance\logs --session-id <t122-...-clean> `
    --commit 11531e6 --timeout 300
  ```
- **Контроль фона (раскрыто честно):** при видимом несвёрнутом окне хоста MultiTool
  его Electron-рендерер постоянно занимал ~0,8–1,5 ядра CPU, из-за чего лёгкие кадры
  замедлялись примерно в 2 раза (например, `stage4-bando`, Performance 1280x720
  window: 83,5 FPS в чистой сессии против 39,9–41,7 FPS в шумных; 1920x1080
  borderless: 73,5 против 46–48 FPS). Контрольный зонд при свёрнутом MultiTool:
  83,2 / 59,2 / 36,7 / 72,9 FPS (720p/900p window, 1080p window/borderless).
  **Все основные (чистые) сессии `*-clean` выполнены при свёрнутом окне MultiTool**
  (окно восстановлено после прогона); шумные сессии/зонды сохранены отдельно как
  evidence и в итоговые таблицы не входят. GPU-температура/частоты на 9600 GT с
  драйвером 21.21.13.4201 недоступны (`nvidia-smi` 581.57 падает).

## 3. Фактические результаты (чистые сессии, медиана 3 повторов)

Полные таблицы — `docs/perf/mt_app.md` §15.2–15.3; сводка — `output/t122-acceptance/summary-clean.csv`;
сырые логи — `output/t122-acceptance/logs/t122-{stage4,stage4-bando,snr}-clean/`
(`metadata.json`, `plan.json`, `runs.csv`, `runs.jsonl`, `raw/*.txt`, `configs/*`).

### 3.1 Performance (25 %, post 2/9)

| Сценарий | 1280x720 window | 1366x768 window | 1600x900 window | 1920x1080 window | 1920x1080 borderless | 1920x1080 fullscreen |
|---|---|---|---|---|---|---|
| stage4 (race_ring), FPS / p95 мс | **85,70 / 14,65** | 76,80 / 18,23 | 58,42 / 21,86 | 36,78 / 36,61 | **73,80 / 16,66**\* | 73,68 / 16,68\* |
| stage4-bando, FPS / p95 мс | **83,46 / 14,50** | 75,29 / 16,59 | 59,18 / 21,11 | 36,68 / 37,50 | **73,55 / 16,67**\* | 73,31 / 16,75\* |
| snr (race_ring полёт), FPS / p95 мс | **86,46 / 14,10** | 77,80 / 15,95 | 59,30 / 18,42 | 37,52 / 36,61 | 76,69 / 17,44\* | **76,30 / 16,22**\* |

\* `stable=false` (0/3 повторов) из-за стартового `PROFILE_STALL` на кадре 5
длительностью 243–336 мс (max 275–337 мс, p99 70–92 мс); у `window` таких спайков
нет (max 89–106 мс). Жирным — случаи, где по медиане одновременно `FPS ≥ 60` и
`p95 ≤ 16,7 мс`.

### 3.2 Competitive (30 %, post 5/9) и ключевые настройки (1920x1080 window)

- Competitive: 1280x720 window — 83,94 / 82,06 / 83,58 FPS, p95 16,23 / 16,66 /
  14,85; 1920x1080 window — 35,94 / 36,10 / 35,98 FPS, p95 39,89 / 42,64 / 40,11;
  1920x1080 borderless — 69,42 / 70,61 / 71,01 FPS, p95 23,14 / 20,54 / 21,63
  (`stable=false` из-за спайка кадра 5).
- Масштаб 25→50→100 % (window), mean_ms: 27,19→31,46→43,23 (stage4),
  27,26→30,36→39,02 (bando), 26,65→32,79→49,41 (snr); FPS 36,8→31,8→23,1 /
  36,7→32,9→25,6 / 37,5→30,5→20,2.
- `visibility off` против `contrast_presharp`: −0,40 / −0,28 / −0,40 мс mean.
- `post 0/9` против `post 2/9`: −1,11 / −0,79 / −1,46 мс mean.
- `window → borderless/fullscreen` при 25 %: **−13,61…−13,66 мс mean** (×2 FPS).
- Все 117 измеренных прогонов `status=ok`, `nan=0`, `crashes=0`, `respawns=0`,
  `fc_armed=1`, `width/height/window_drawable/gfx_res` соответствуют конфигурации;
  `asset_vram=12 009 472` Б постоянно, `vram_kb` — оценка внутреннего RT
  (563/642/879/1266/5063/20250 КБ по масштабу), `draw_calls` 28–41, triangles
  1996–2004 (stage4/bando, конечный экран MAIN) и 6774–6780 (snr, кадр полёта).

### 3.3 Цель 60+ FPS / p95 ≤ 16,7 мс и сравнение с 15 / 19–20 FPS

**Цель не достигнута как универсальная на 9600 GT по всем 4 разрешениям PO.**
- Полностью выполнена на **1280×720 Performance window** (все 3 сценария) и
  практически на 1280×720 Competitive (p95 в bando 16,66 — на границе);
- **1366×768 Performance**: средний FPS 60+ (75–78), но p95 18,23 в stage4
  (>16,7), в bando/snr 15,95–16,59 — не во всех сценариях;
- **1600×900 Performance**: 58,4–59,3 FPS (<60), p95 18,4–21,9 — не выполнена;
- **1920×1080 Performance window**: 36,7–37,5 FPS, p95 36,6–37,5 — не выполнена;
- **1920×1080 Performance borderless/fullscreen**: средний 73,6–76,7 FPS (60+),
  но p95 16,66–17,44 (на границе/выше в части случаев) и `stable=false` из-за
  стартового спайка >250 мс — стабильные 60+ по p95 **не заявляются**;
- **1920×1080 Competitive borderless**: 69,4–71,0 FPS (60+), но p95 20,5–23,1 —
  не выполнена по p95.

**Сравнение с исходными данными PO (история: 15 FPS Betaflight vs 19–20 FPS
cleanroom) и предыдущими perf-доками:** это исторические числа до T-114…T-121 и
удалённого cleanroom; новые факты T-122 (Betaflight): Performance 25 % 1080p
borderless/fullscreen — 73,6–76,7 FPS (×4,9–5,1 к 15 FPS; ×3,6–3,8 к 19–20 FPS),
1080p window — 36,7–37,5 FPS (×2,4–2,5), native 100 % window — 20,2–25,6 FPS
(сопоставимо с 19–20, но с разной долей дешёвых кадров меню). Исторические T-089
native 10,3–10,5 FPS, T-116 25 % borderless 63,5 FPS (p95 21,7), T-118 65,6–66,4
FPS (p95 20,8–21,4), T-120 25 % window ~40,9/34 FPS — не пересчитывались и не
смешиваются с новыми замерами. Причины улучшения (T-121 и др.) в этой задаче не
изолировались.

## 4. Визуальная приёмка, скриншоты и SSIM

- **Скриншоты:** реальные `mt_app --screenshot` (RGB8 PNG, окно+GL) для всех 4
  разрешений PO — полёт `snr` (кадр 100, Performance 25 %, OSD readable/HUD),
  SETTINGS (кадр 40) и MAIN (кадр 5); дополнительно 1920×1080 window/borderless/
  fullscreen, Competitive 1920×1080 window/borderless, native 100 % 1920×1080.
  Все сырые PNG — `output/t122-acceptance/screenshots/` (18 файлов, вне git;
  размеры/яркость — `output/t122-acceptance/screenshot-stats.json`, SHA-256 —
  `output/t122-acceptance/docs-png-manifest.json`). В документацию добавлены
  lossless-пережатые (zlib 9, pixel-identical, проверено round-trip) 7 PNG в
  `docs/perf/t122/` (~1,52 МБ):
  `perf-1280x720-snr-f100.png`, `perf-1366x768-snr-f100.png`,
  `perf-1600x900-snr-f100.png`, `perf-1920x1080-snr-f100.png`,
  `competitive-1920x1080-snr-f100.png`, `settings-1366x768-f40.png`,
  `main-1366x768-f5.png`.
- **Визуальная проверка:** на всех 4 разрешениях HUD/OSD (ACRO, таймер, верхняя
  строка сцены/пресета, подсказки клавиш, стик-индикаторы) читаемы, не обрезаны и
  не перекрываются; MAIN и SETTINGS (включая панель пресетов, подсказки и
  предупреждение GPU 9600 GT) полностью видны, прокрутка и строки не обрезаны.
  Performance 25 % на 1080p мягче native 100 % (ожидаемо); Competitive 30 % с
  AGC/vignette темнее по углам. Финальная субъективная оценка — за PO.
- **SSIM (`tools/mt_ssim.py`, пороги 0,98/0,005 не менялись):**
  - повтор borderless: SSIM 1,000000, outlier 0,0000;
  - 1920×1080 window vs borderless vs fullscreen: SSIM 1,000000, outlier 0,0000,
    SHA-256 PNG совпадает (`19f7d0fb…a35c`);
  - Performance 25 % vs native 100 %: SSIM 0,978688, outlier 0,0925 (диагностика
    визуального отличия масштаба, не порог приёмки);
  - Performance 25 % vs Competitive 30 %: SSIM 0,922474, outlier 0,7454
    (диагностика отличия пресетов, не порог приёмки).
- **Канонический SSIM-гейт:** `render_golden_test` — 569/569 PASS (см. §5).

## 5. Проверки и гейты (фактически выполнено)

- `ctest --test-dir build\windows-clangcl -R "^(render_golden_test|mt_app_gl_smoke|mt_app_smoke)$" --output-on-failure -j 1`
  (при свёрнутом окне MultiTool): **3/3 PASS**, 121,24 с.
  - `render_golden_test`: PASS, 23,22 с, **569 проверок / 0 FAIL**; synthetic 9
    камер mean SSIM 0,999479 / min 0,999320 / outlier 0,000052; race_ring 7 камер
    mean 0,997256 / min 0,993841 / outlier 0,004323; bando 7 камер mean 0,994861 /
    min 0,989795 / outlier 0,003542; пороги 0,98/0,005 без ослабления.
  - `mt_app_gl_smoke`: PASS, 89,69 с, **381 проверка**; нестабильный FAIL 8/373 по
    T-177 (был ранее при параллельном запуске) в этот раз **не повторился** —
    тест запускался отдельно (`-j 1`), первый прогон PASS.
  - `mt_app_smoke`: PASS, 8,32 с, headless 118 проверок.
  - Лог: `output/t122-acceptance/ctest-gates.log`.
- `python scripts\check_mojibake.py --root .` → OK (см. итог после правок; в логе
  этой задачи — 838 файлов, бинарных пропущено 139).
- `git diff --check` → PASS (чисто).
- `docs/STATUS.md` и `docs/ORCHESTRATOR_LOG.md` не изменялись; код/тесты/CMake/
  include/research/пользовательские JSON не затрагивались.

## 6. Ограничения и открытые вопросы PO

1. **Цель 60+ FPS / p95 ≤ 16,7 мс не достигнута на 1600×900 и 1920×1080 window**
   (36,7–37,5 FPS) и с запасом не достигается на 1080p borderless/fullscreen
   (p95 на границе 16,66–17,44, спайк кадра 5 >250 мс, `stable=false`), а также на
   1080p Competitive borderless (p95 20,5–23,1). Требуется решение PO: принять
   Performance 25 % с borderless/fullscreen для 1080p как «60+ по среднему с
   пограничным p95», либо планировать дальнейшие оптимизации (present/стартовый
   спайк/UI) отдельными задачами; пороги не ослаблялись.
2. **Стартовый спайк на кадре 5 в borderless/fullscreen** (243–336 мс, p99 70–92 мс,
   `stable=false` во всех повторах) — требуется отдельное расследование причины
   (инициализация окна/шейдеров/загрузка уровня) и исправление, чтобы получить
   `stable=true`.
3. **Чистота стенда:** видимое окно хоста MultiTool (Electron-рендерер ~0,8–1,5 ядра)
   даёт ~2× падение на лёгких кадрах; основные замеры сделаны при свёрнутом окне
   MultiTool. Рекомендуется повторить ключевые точки на «полностью чистом» стенде
   без видимых браузеров/тяжёлых приложений.
4. **Неполная матрица:** 13 конфигураций на сценарий (не 345); не проверялись
   `scale=125` (True/SSAA), `quality=low/high`, раздельные `post_optics=false`/
   `post_grade=false`, `visibility=contrast`, `fx_crt=true`, minor-наборы
   `light`/`heavy` — кандидаты в T-124/отдельные задачи.
5. **GPU-телеметрия:** температура/частоты 9600 GT недоступны (драйвер
   21.21.13.4201; `nvidia-smi` 581.57 падает); `vram_kb` в бенчмарке — оценка
   внутреннего RT, не полная VRAM; `asset_vram` ~12,0 МБ постоянен.
6. **Визуальная оценка:** инженерная проверка по реальным PNG/превью выполнена;
   финальное «приемлемо/нет» по картинке 25 % vs native 100 % и Competitive 30 % —
   за PO (файлы в `docs/perf/t122/`).
7. **Betaflight-only:** cleanroom удалён (T-213/ADR-045); сравнение с 19–20 FPS
   cleanroom — только историческая ссылка; 2560×1440 и не-1920×1080 fullscreen не
   проверялись.

## Refs

T-122; T-137; T-114; T-116; T-118; T-120; T-121; T-213; ADR-045; PR #247;
ветка `task/T-122-graphics-acceptance`; PR #248.
