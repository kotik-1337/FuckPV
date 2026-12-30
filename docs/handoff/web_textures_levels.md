# Handoff: web-совместимость текстур и уровней (T-230, R-05)

**Задача:** T-230 (Stage 5, T2). **Ветка:** `task/T-230-web-textures-levels`.
**Зона:** Dev-D (render_retro), Dev-H (уровни/ассеты), Dev-G (tooling/упаковка/CI).
**Статус:** реализовано; `include/mt_api/*`, `research/`, `docs/STATUS.md`,
`docs/ORCHESTRATOR_LOG.md`, `web/mt_web_bridge.js`, `web/mt_web_shell.html`,
`src/app/mt_web*` не менялись (T-231 идёт параллельно).

## 1. Инженерный анализ текущих ассетов

| Уровень | Размер (desktop) | Текстуры (TEXI) | Лайтмап (LMPI) |
|---|---|---|---|
| `race_ring.mtlvl` | 3 838 472 Б | 11× DXT1, 4× RGBA8, 1× R8 | 512² RGB565 |
| `bando.mtlvl` | 3 365 656 Б | 13× DXT1, 3× RGBA8, 1× R8 | 512² RGB565 |

Текущий пайплайн:
- `.mttex` v1 (`tools/mtgen/texcore.py`): форматы 0 RGBA8, 1 RGB565, 2 DXT1,
  7 R8; с T-230 добавлен **4 ETC1** (`tools/mtgen/etc1.py`, стандартные таблицы
  Khronos Data Format 1.3 §21; детерминированный integer-энкодер/декодер);
  `mtool gen-texture` понимает `format: etc1` через `FORMAT_IDS`.
- Компилятор уровней `tools/mtlvl_build.py`: `_parse_mttex` теперь принимает
  0/1/2/**3 DXT5**/**4 ETC1**/7 (5 ETC1_ALPHA и 6 ASTC4x4 по-прежнему
  отклоняются как неподдерживаемые; `tex_mip_bytes` знает все форматы канона).
- Загрузчик `render_retro` (`src/render/rr_level_sections.c`,
  `src/render/rr_core.c`): валидирует TEXI форматы 0..7 и размеры мип-цепочек,
  LMPI форматы 0..2; GL-загрузка маппит форматы в `rr_fmt_spec` и проверяет
  caps (`RR_CAP_S3TC/ETC1/ASTC`). `ETC1_ALPHA` (5) — `RR_ERR_UNSUPPORTED`.
- Упаковщик `scripts/package_web_bundle.py` (T-229) ранее копировал desktop
  `.mtlvl` с DXT1, что на WebGL1 без `WEBGL_compressed_texture_s3tc` давало
  `RR_ERR_UNSUPPORTED` при `rr_upload_level`.

## 2. Форматы и выбор fallback для WebGL1 (Chrome/Edge)

| Формат `.mtlvl` | Класс WebGL1 | Размер | Назначение |
|---|---|---|---|
| 0 RGBA8 | core (без расширений) | 4 Б/пиксель | **safe-фолбэк** для всех DXT1/DXT5/ETC1-текстур; alpha-текстуры |
| 1 RGB565 | core (`UNSIGNED_SHORT_5_6_5`) | 2 Б/пиксель | compact-профиль для непрозрачных DXT1/ETC1 |
| 4 ETC1 | расширение `WEBGL_compressed_texture_etc1` | 0.5 Б/пиксель | etc1-профиль (минимальный размер; без alpha, DXT5 остаётся RGBA8) |
| 7 R8 | core (`LUMINANCE`) | 1 Б/пиксель | detail-текстуры, не конвертируется |
| LMPI 0 RGB565 | core | 2 Б/пиксель | лайтмапы по умолчанию |
| LMPI 2 RGBA4444 | core (`UNSIGNED_SHORT_4_4_4_4`) | 2 Б/пиксель | альтернатива/compact/etc1-профили |
| 2/3 DXT1/DXT5, LMPI 1 DXT1 | только S3TC | 0.5/1 Б/пиксель | desktop-пакет не меняется |

Выбор: **профиль бандла по умолчанию `safe`** — текстуры RGBA8, лайтмапы
RGB565; не требует ни одного GL-расширения, гарантирован в WebGL1
Chrome/Edge на любом GPU (C5). Дополнительно реализованы `compact`
(RGB565 + RGBA4444, без расширений, ~2× меньше) и `etc1` (ETC1 + RGBA4444,
требует `WEBGL_compressed_texture_etc1`, размер как у desktop). Desktop DXT1
и существующие `.mtlvl` не перегенерируются и не ухудшаются.

Замеры конвертации (текущая машина, Python 3.12):
- `race_ring`: safe 12 707 548 Б (6.6 с), compact 7 639 384 Б (5.9 с),
  etc1 3 838 472 Б (124 с, опционально);
- `bando`: safe 12 846 380 Б (6.7 с), compact 7 428 680 Б (6.0 с),
  etc1 3 365 656 Б (132 с, опционально).
- Сумма safe-уровней 25 553 928 Б = 24.37 МиБ < бюджета `levels=32` МиБ;
  общий бандл остаётся < 100 МиБ (C6). ETC1-энкодер намеренно простой и
  детерминированный; для бандла по умолчанию он не используется.

## 3. Реализация

- `tools/mtlvl_web.py` — детерминированный конвертер `.mtlvl` v1:
  `convert` (профили/режимы, `--force`, `--json`), `check` (`--core-only`),
  `info`; пересобирает TEXI/TEXD и LMPI/LMPD с 16-байтным выравниванием,
  пересчитывает `content_hash`/`header_hash`/`file_hash`, сохраняет
  `source_hash`, `uuid`, `level_id`, bounds и все прочие секции побайтово.
  `keep/keep` даёт побайтово исходный файл.
- `scripts/package_web_bundle.py`: при упаковке конвертирует каждый
  `levels/*/*.mtlvl` в web-вариант (тот же путь в бандле, поэтому
  `mt_web_shell.html`/`mt_web_bridge.js` не меняются), пишет в
  `manifest.json` блок `web_levels` (профиль, число уровней, вход/выход
  байт, форматы, `requires_extensions`, `core_webgl1`). Опция
  `--web-profile safe|compact|etc1`.
- `scripts/check_web_bundle.py`: разбирает каждый уровень бандла
  (`tools/mtlvl_web.inspect_level`), запрещает desktop-only форматы
  (DXT1/DXT5/ETC1_ALPHA/ASTC/лайтмап DXT1), проверяет согласованность
  `manifest.web_levels` и отчёт `level_web_ok`/`level_core_webgl1`.
- `src/render/rr_core.c`: для диалекта ES100/WebGL1 `glTexImage2D`
  использует unsized internalformat (`GL_RGBA`/`GL_RGB`/`GL_DEPTH_COMPONENT`)
  вместо desktop-sized `RGBA8`/`RGB565`/`RGBA4`/`DEPTH_COMPONENT16`
  (в WebGL1/GLES2 sized internalformat — `GL_INVALID_ENUM`); desktop GL 2.1
  сохраняет прежние sized-форматы (golden/моки не меняются). Форматы
  RGBA8/RGB565/RGBA4444/R8/ETC1/DXT1/DXT5 и caps `S3TC/ETC1/ASTC` уже
  поддерживались.

## 4. Тесты

- `tests/tooling/test_mtlvl_web.py` (ctest `mtool_mtlvl_web_test`):
  ETC1 кодер/декодер (детерминизм, постоянный блок, PSNR градиента ≥24 дБ),
  `.mttex` ETC1 в `texcore`/`_parse_mttex` (и отказ форматов 5/6),
  конвертация фикстуры `synthetic_assets.mtlvl` во все профили (форматы,
  размеры, хеши, `inspect_mtlvl`, сохранность прочих секций/`source_hash`,
  детерминизм, RGBA4444-лайтмап, CLI convert/check/info/ошибки),
  реалистичные `race_ring`/`bando` (safe без DXT1, сумма ≤32 МиБ, загрузка
  C-загрузчиком `test_render_retro_level --check`).
- `tests/tooling/test_web_bundle.py`: фикстура уровней заменена на валидный
  `.mtlvl`; проверяются `manifest.web_levels`, отсутствие DXT1 в бандле и
  отклонение desktop-уровня проверкой `check_web_bundle.py`.
- `tests/unit/test_rr_core.c`: `test_webgl1_unsized_formats` (ES100 RT и
  RGBA8/RGB565/ETC1: unsized internalformat, caps без S3TC/ETC1) и
  `test_webgl1_level_upload` (native: патч фикстуры DXT1→ETC1, лайтмап
  RGB565→RGBA4444; загрузка на ES100 с ETC1-расширением; отказ без ETC1).

## 5. Проверки T-230 (фактические результаты)

- `cmake --preset wasm-release` + `cmake --build build/wasm-release -j 4` → OK
  (бандл: 37 файлов, 29 068 615 Б = 27.72 МиБ; levels 24.37 МиБ, было
  desktop 7.2 МБ; assets 2.98 МиБ, data 0.31 МиБ, wasm 0.06 МиБ).
- `ctest --test-dir build/wasm-release --output-on-failure -LE slow` →
  **76/76 PASS** (включая `mtool_mtlvl_web_test`, `web_bundle_unit_test`,
  `web_bundle_check_test`, `render_retro_core_unit`; 209.9 с).
- Desktop: `cmake --fresh --preset windows-clangcl -DCMAKE_CXX_COMPILER=clang-cl`
  (нужен CXX=clang-cl для SDL3 C++ из-за смешанных фронтендов Clang) +
  `cmake --build --preset windows-clangcl -j 4` → OK;
  `ctest --test-dir build/windows-clangcl --output-on-failure -LE slow -j 4` →
  **94/94 PASS** (176.6 с).
- `python scripts/check_web_bundle.py --bundle build/wasm-release/web-bundle
  --require-levels race_ring,bando --size-report scripts/size_report.py
  --json-out build/wasm-release/web-bundle-report.json` → OK: 306 проверок,
  27.72 МиБ (<100 МиБ), `levels=2 core_webgl1=True ext=[]`, wasm memory
  initial=64 MiB maximum=256 MiB shared=False, уровни 24.37 МиБ (<32 МиБ).
- `python scripts/check_deps.py --root . --modules modules.json` → OK
  (13 модулей; WARN по отсутствующим `audio_synth`/`platform_fs` — как и до
  задачи).
- `python scripts/check_flags.py --compile-commands
  build/wasm-release/compile_commands.json --wasm` → OK (142 файла, emcc).
  Desktop: `python scripts/check_flags.py --compile-commands
  build/windows-clangcl/compile_commands.json` → OK (143 файла, clang-cl;
  флаг `--platform windows` в скрипте отсутствует — использован default).
- `python scripts/check_symbols.py --build-dir build/windows-clangcl
  --platform windows` → OK (10 библиотек, 152 767 инструкций).
  WASM: `wasm-objdump` не установлен на машине → **PENDING** (честно, как и
  предусмотрено `docs/DEV_SETUP.md`; в CI `wasm-node` wabt ставится).
- `python scripts/check_mojibake.py --root .` → OK (855 файлов,
  146 бинарных пропущено); `git diff --check` → OK.

Отклонения:
- ETC1-энкодер в `tools/mtgen/etc1.py` простой целочисленный (без
  оптимизации скорости): полный уровень в профиле `etc1` конвертируется
  ~2 мин; профиль по умолчанию `safe` (RGBA8) — ~6.6 с на уровень.
- В desktop-сборке пришлось явно задать `-DCMAKE_CXX_COMPILER=clang-cl`:
  пресет `windows-clangcl` задаёт только C-компилятор, а SDL3 включает C++
  (смешение GNU/CL-фронтендов Clang); изменения в пресет не вносились.
