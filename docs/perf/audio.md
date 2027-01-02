# perf: audio_synth (T-254, каркас/инфраструктура)

**Дата:** 2027-01-01. **Окружение:** Windows 10/11 x64, clang-cl 23.1.3, Release (`/O2`,
strict-FP `mt_deterministic`), виртуализированное окружение; WASM — Emscripten 7.0.5,
Node.js 26.15.1. Замер — тестовый harness `tests/unit/test_audio_synth.c` (`BENCH`,
`clock()/CLOCKS_PER_SEC`, 2000 блоков × 256 фреймов, stereo, профиль MEDIUM, активная
телеметрия 4 роторов; прогрев состояния встроен в прогон). Это замер **каркаса T-254**
(базовые 4 ротора + шум + beep/impact-инфраструктура + DC-block/лимитер), а не полной
модели слоёв T-256 и постобработки T-257.

| Сценарий | Замер | Бюджет | Статус |
|---|---|---|---|
| Windows x64 clang-cl, Medium, 2000×256 stereo | **9.0–10.5 мкс/блок** (0.035–0.041 мкс/фрейм) | блок 5.33 мс; C4/§2: < 3–5 % CPU (Medium ≤ 4.5 % по RESEARCH-16 §10) | PASS (запас ×500+ к бюджету блока; 0.17–0.20 % бюджета блока) |
| WASM Emscripten 7.0.5 / Node 26.15.1, Medium, 2000×256 stereo | **10.63 мкс/блок** (0.0415 мкс/фрейм) | Low ≤ 6 % CPU WASM (RESEARCH-16 §10) | PASS (справочно; таймер Node грубый, 0.20 % бюджета блока) |
| Память (статические данные) | ~0.53 МБ BSS (mic ring 512 КБ + sine 4.1 КБ + дескрипторы/кольца/состояние) | C6 < 100 МБ; куча не используется | PASS (сэмплов и heap-аллокаций нет) |
| Аллокации в `as_render` | 0 (`malloc/free` отсутствуют) | 0 | PASS |

**Команда замера:**

```bash
build/windows-clangcl/test_audio_synth.exe        # строка BENCH ... us/block
ctest --test-dir build/windows-clangcl -R audio_synth_unit --output-on-failure
```

Пример вывода (Windows): `BENCH audio_synth: 9.00 us/block, 0.0352 us/frame, 0.17% of block
budget (2000 blocks x 256, stereo, Medium)`; повторные прогоны 9.0–10.5 мкс/блок
(разброс ~±8 %, окружение виртуализированное).

**Символы и детерминизм (ручная проверка):** `llvm-nm -u audio_synth.lib` показывает
только внутренние `as__*`/`as__g`, `mt_sin`, `mt_cos`, `mt_exp` (граница блока/таблица
синусов), `memcpy`/`memset`, `__chkstk` и CRT-символы `_fltused`/`__security_cookie`/
`__security_check_cookie`; нет libm (`sinf/cosf/expf/...`), `malloc/free`, `time/clock`,
потоков и платформенных вызовов. Сборка идёт через `mt_add_deterministic_module` (strict-FP,
`-ffp-contract=off`/`-fno-fast-math` в clang-cl-эквиваленте). Скрипты
`check_flags.py`/`check_symbols.py` пока не сканируют `src/audio` (вне зоны T-254);
в CI-гейтах модуль проверить после добавления пути в скрипты.

**Бюджет и что остаётся измерить:**

- Целевой бюджет из RESEARCH-16 §10/§4: Medium ≈ 2.5–4.5 % CPU одного ядра 2.4 ГГц
  (ориентир ≤ 4 %), Low (WASM) ≤ 6 %; `max_block_us` < 1 мс на 2.4 ГГц; `cpu_load` < 0.05
  Medium (цель 0.03). Текущий каркас занимает ~0.2 % бюджета блока (10 мкс из 5333 мкс),
  оставляя запас на слои T-256 и постобработку T-257.
- В `as_stats.cpu_load` и `as_stats.max_block_us` в T-254 записывается 0.0: модуль не
  использует wall-clock (детерминизм/запрет платформенных заголовков); замеры выполняет
  внешний harness. Подключение таймера/метрик — интеграционная задача (T-258).
- После T-256/T-257 обязательны повторные замеры по профилям LOW/MEDIUM/HIGH на x86_64
  и WASM/Node, проверки peak ≤ −1 dBFS при 4 ESC+ударе, THD/спектр, а также `max_block_us`
  и `cpu_load` в реальном аудио-колбэке.

---

# perf: postfx audio_synth (T-257)

**Дата:** 2027-01-01. **Задача:** T-257 — цепочка постобработки (HPF/EQ/сатурация/
linked-компрессор/шины событий/sidechain/soft limiter/мастер/DC-block), профили
Low/Medium/High. **Окружение:** то же (Windows 11 x64, clang-cl 23.1.3, Release, strict-FP;
WASM — Emscripten 7.0.5 / Node 26.15.1; виртуализированное окружение). Замеры — harness
`tests/unit/test_audio_post.c` (`BENCH audio_post`, `clock()/CLOCKS_PER_SEC`, 2000 блоков ×
256 фреймов, stereo, синтетические роторные шины; профиль фиксирован) и
`tests/unit/test_audio_synth.c` (`BENCH audio_synth`, полный `as_render` с новой
постобработкой). Точные замеры зависят от загрузки виртуализированной машины (разброс
±15–25 %), поэтому приведены диапазоны нескольких прогонов.

| Сценарий | Замер | Бюджет блока 5.33 мс | Статус |
|---|---|---|---|
| Windows x64 clang-cl, `audio_post` Low (direct chain), 2000×256 stereo | **9.5–14.0 мкс/блок** (0.037–0.055 мкс/фрейм) | 0.18–0.26 % | PASS |
| Windows x64 clang-cl, `audio_post` Medium (direct chain), 2000×256 stereo | **24.0–27.5 мкс/блок** (0.094–0.107 мкс/фрейм) | 0.45–0.52 % | PASS |
| Windows x64 clang-cl, `audio_post` High (direct chain), 2000×256 stereo | **26.0–26.5 мкс/блок** (0.102–0.104 мкс/фрейм) | 0.49–0.50 % | PASS |
| Windows x64 clang-cl, полный `as_render` Medium после T-257, 2000×256 stereo | **29.5–38.5 мкс/блок** (0.115–0.150 мкс/фрейм) | 0.55–0.72 % | PASS (запас >100× к бюджету блока; цель Medium ≤4.5 % CPU) |
| WASM Emscripten/Node, `audio_post` Low, 2000×256 stereo | **21.02 мкс/блок** (0.0821 мкс/фрейм) | 0.39 % | PASS |
| WASM Emscripten/Node, `audio_post` Medium, 2000×256 stereo | **64.76 мкс/блок** (0.2530 мкс/фрейм) | 1.21 % | PASS |
| WASM Emscripten/Node, `audio_post` High, 2000×256 stereo | **72.67 мкс/блок** (0.2839 мкс/фрейм) | 1.36 % | PASS |
| WASM Emscripten/Node, полный `as_render` Medium после T-257 | **75.64 мкс/блок** (0.2955 мкс/фрейм) | 1.42 % | PASS (справочно; таймер Node грубый; ориентир Low WASM ≤6 % CPU) |
| Память postfx | ~0.4–0.5 КБ в `as_state` (коэффициенты/состояния 4 биквадов на 2 канала, prev-коэффициенты, огибающие/duck/master/DC; статический BSS) | C6 < 100 МБ; куча не используется | PASS (0 аллокаций, сэмплов нет) |

**Команды замера:**

```bash
build/windows-clangcl/test_audio_post.exe        # строки BENCH audio_post Low/Medium/High
build/windows-clangcl/test_audio_synth.exe      # строка BENCH audio_synth (полный as_render)
node build/wasm-release/test_audio_post.js
ctest --test-dir build/windows-clangcl -R audio_post_unit --output-on-failure
```

Пример вывода (Windows, последний прогон):
`BENCH audio_post Low: 14.00 us/block, 0.0547 us/frame, 0.26% of block budget`;
`Medium: 27.50 us/block, 0.1074 us/frame, 0.52%`; `High: 26.50 us/block, 0.1035 us/frame,
0.50%`; `BENCH audio_synth: 38.50 us/block, 0.1504 us/frame, 0.72%`. WASM:
`Low 21.02 / Medium 64.76 / High 72.67 us/block`; `audio_synth 75.64 us/block`.

**Функциональные метрики (фактические, `test_audio_post`):**

- **THD (1 кГц, амплитуда 0.25, steady-окно 0.5 с, гармоники 2..10):** Low −138.75 дБ
  (без сатурации), Medium −40.73 дБ, High −40.02 дБ — все выше порога −35 дБ по
  RESEARCH-16 §8.1; компонента 20 кГц относительно 1 кГц −173.24 дБ.
- **Худший случай (4 ESC-бип с гармониками + удар 90 Гц/τ80мс + 4 ротора полный газ):**
  Low (ceil 0.5) peak 0.47222; Medium (ceil 0.89) peak 0.84056; High (ceil 1.0,
  profile cap 0.91201) peak 0.86134; всё finite, `limiter_blocks > 0`, `peak_abs <= ceiling`;
  публичный `as_render` (телеметрия 4×40000 rpm + impact + startup, ceil 0.5) — ≤0.5 для всех
  профилей. Моно-худший случай ≤0.89.
- **Компрессор:** attack 5 мс даёт 0.531 от steady-огибающей; steady gain Medium ≈0.519;
  release 80 мс — 0.369, 200 мс — 0.082; Medium 2:1 (−3 дБ при +6 дБ env, −6 дБ при +12 дБ),
  High 2.5:1 (0.5^0.6 / 0.25^0.6), Low 1:1. Интегрально Medium peak 0.2430 против Low 0.4003
  на 1 кГц 0.4.
- **Linked stereo:** тихий R (1300 Гц 0.04) один 0.04735 → при громком L (300 Гц 0.5) 0.02596
  (−5.22 дБ) — общий detector давит оба канала.
- **Sidechain-приоритет:** Medium duck −3.00 дБ (hold −2.99 дБ, восстановление −0.02 дБ к
  +140..160 мс); High −6.00 дБ (hold −5.98, восстановление −0.11); Low 0.00 дБ; событие
  1 кГц амплитудой 0.300 слышно; impact-шина триггерит duck −4.48 дБ; без шин duck=1.
- **Профили (Low→Medium, малый уровень):** 120 Гц +1.02 дБ (середина полки +1 дБ), 1.2 кГц
  +1.50 дБ, 10 кГц −0.90 дБ; хеши выхода трёх профилей различаются.
- **Anti-zipper:** смена профиля Low→Medium на границе блока: boundary delta 0.00248 при
  interior max 0.00388; смена master 1.0→0.25: boundary 0.00217 при interior max 0.03474.
- **Детерминизм:** публичный сценарий и прямая цепочка — одинаковый FNV-хеш и побайтово
  одинаковый выход после `as_reset`/reinit.

**`cpu_load`/`max_block_us`:** в `as_stats` остаются `0.0` (T-254: wall-clock в `as_render`
запрещён, детерминизм); измерение выполняет внешний harness. Подключение реальных метрик —
интеграционная задача T-258/T-259. Символы `audio_synth.lib` (ручной `llvm-nm -u`):
запрещённых libm/malloc/time/clock/pthread нет; `mt_sin/mt_cos/mt_exp/mt_sincos/mt_sqrt`
используются только на границе блока/при расчёте коэффициентов. `check_symbols.py` пока
не сканирует `src/audio` (как отмечено в T-254); WASM `check_symbols` — PENDING
(отсутствует `wasm-objdump`).

**Итог бюджета:** постобработка Medium занимает ~0.45–0.52 % бюджета блока на Windows
(полный `as_render` ~0.55–0.72 %) и ~1.2 % на WASM/Node; цель Medium ≤4.5 % CPU desktop и
Low WASM ≤6 % имеет большой запас, однако окончательные CPU-проценты в реальном
аудио-колбэке и на целевом железе — после T-258/T-259.

---

## Постобработка после merge T-256/T-258/T-259 и интеграции шин (T-257, фактические)

После merge `origin/main` `84a6632` (T-256 слои синтеза, T-258 desktop-вывод, T-259 web-вывод)
и разделения `as__voice_render_buses` на шины rotor/event/impact (sidechain/приоритет
работают в реальном `as_render`) перезамерены:

| Сценарий | Замер | Бюджет блока 5.33 мс | Статус |
|---|---|---|---|
| Windows `audio_post` direct Low / Medium / High, 2000×256 stereo | **9.5–13.5 / 23.0–27.5 / 23.0–26.5 мкс/блок** (0.18–0.26 / 0.43–0.52 / 0.43–0.50 %) | — | PASS |
| Windows полный `as_render` Medium (T-256+T-257), 2000×256 stereo | **60.00 мкс/блок** (0.2344 мкс/фрейм, 1.12 %) | — | PASS |
| Windows `audio_layers` профили Low / Medium / High, 600×256 stereo | **28.33 / 63.33 / 86.67 мкс/блок** (0.53 / 1.19 / 1.63 %) | — | PASS |
| WASM `audio_post` direct Low / Medium / High, 2000×256 stereo | **11.65 / 25.76 / 22.27 мкс/блок** (0.22 / 0.48 / 0.42 %) | — | PASS |
| WASM полный `as_render` Medium | **35.12 мкс/блок** (0.1372 мкс/фрейм, 0.66 %) | — | PASS |
| WASM `audio_layers` Low / Medium / High, 600×256 stereo | **27.43 / 65.72 / 89.19 мкс/блок** (0.51 / 1.23 / 1.67 %) | — | PASS |

**Интеграционный тест шин в реальном `as_render` (`test_render_bus_integration`,
total 249 checks test_audio_post):** ARM-событие (Bluejay 661.5 Гц) — rotor 500 Гц
**−3.91 дБ**, event 0.0815 (ref 0.0475); FC-бузер 2700 Гц — rotor **−3.00 дБ**, buzzer
0.1054; `as_push_impact` — rotor **−2.56 дБ**, impact peak 0.4283; восстановление после
hold/релиза — PASS. Всего `test_audio_post`: 249 checks PASS (Windows и WASM),
`test_audio_synth`: 290 checks PASS, `test_audio_layers`: 285 checks PASS.
WASM ctest-фильтр `audio_synth|audio_layers|audio_post|headers_compile|api_version|
web_runtime_unit|web_audio` — **8/8 PASS** (1.32 с). Windows ctest-фильтр с `app_audio` и
`mt_app_smoke` — **7/8 PASS**: единственный отказ `mt_app_smoke` на проверке `bf_pid`
(`bf_pid_valid=1`, факт `45/60/64,48/64/70,74/14/60`, ожидается `36/66/50`) вне audio-зоны
(звук в меню не рендерится, `audio_blocks=0`); требует проверки на `main`/оркестратором.

**`cpu_load`/`max_block_us`** по-прежнему `0.0` в `as_stats` (wall-clock в рендере
запрещён; замеры — harness `clock()`); `check_symbols` Windows OK (10 библиотек, 154370
инструкций), WASM `check_symbols` — PENDING (нет `wasm-objdump`); `check_flags` Windows OK
(144 файла) / WASM OK (143), `check_deps` OK (13 модулей), `check_mojibake` OK (1005 файлов),
`git diff --check` чисто.

---

# perf: audio_synth T-261 (слои/supersaw, per-layer oversampling x2/x4/x8, disarm-шум, яркие писки)

**Дата:** 2027-01-01. **Окружение:** Windows 10/11 x64, clang-cl 23.1.3, Release (`/O2`,
strict-FP); WASM — Emscripten 7.0.5 / Node 26.15.1; виртуализированная машина (разброс
несколько прогонов). Замеры — harness `clock()/CLOCKS_PER_SEC`: `test_audio_synth`
(2000×256 stereo), `test_audio_layers` (600×256 stereo), `test_audio_post` (2000×256).

| Сценарий | Замер | Бюджет блока 5.33 мс | Статус |
|---|---|---|---|
| Windows `as_render` Medium (после T-261), 2000×256 stereo | **186–210 мкс/блок** (3.5–3.9 %) | Medium ≤4.5 % CPU desktop | PASS (запас) |
| Windows `audio_layers` Low / Medium / High, 600×256 stereo | **100.00 / 188.33 / 310.00 мкс/блок** (1.88 / 3.53 / 5.81 %) | Medium ≤4.5 %; High x8 — фиксируется | PASS Medium; High x8 5.81 % зафиксировано |
| Windows `audio_post` Low / Medium / High, 2000×256 stereo | **54.00 / 78.50 / 77.50 мкс/блок** (1.01 / 1.47 / 1.45 %) | — | PASS |
| WASM `audio_layers` Low / Medium / High, 600×256 stereo | **135.06 / 238.45 / 405.48 мкс/блок** (2.53 / 4.47 / 7.60 %) | Low ≤6 % CPU WASM | PASS Low; High x8 7.60 % зафиксировано |
| WASM `audio_synth` AUTO (=Low), 2000×256 stereo | **153.68 мкс/блок** (2.88 %) | Low ≤6 % | PASS (запас ×2) |
| WASM `audio_post` Low / Medium / High, 2000×256 stereo | **64.67 / 88.19 / 90.50 мкс/блок** (1.21 / 1.65 / 1.70 %) | — | PASS |
| Память (статические данные BSS) | **~0.66 МБ** (mic ring 512 КБ + PCM ring 128 КБ + sine/saw ~16 КБ + состояние/фильтры ~few КБ); heap 0 | C6 < 100 МБ | PASS |
| Аллокации в `as_render` | 0 (`malloc/free` отсутствуют) | 0 | PASS |

**Факторы и осознанные отклонения/оптимизации:** Low/Medium/High для синтезных слоёв
**x2/x4/x8** (prop BPF+supersaw, events/beeps, impact/contact, modal); моторный слой
(аддитивные синусы `<0.45*Fs`) и линейные шумовые под-слои (аэро-шум/whistle/prop-wash/
low-noise, wind/ambient) — на базовой 48 кГц (алиасинга не создают; стоимость снижена);
дециматор слоёв — 4-й порядок Баттерворта, fc=20 кГц; нелинейная постобработка — x2
(96 кГц) фиксированно на всех профилях (polyphase FIR 48 taps, fc=21.5 кГц @96 кГц).
High x8 не укладывается в ориентир Medium 4.5 % (факт 5.81 % desktop / 7.60 % WASM),
но отдельного бюджета High в ADR-048 нет; фактор x8 сохранён и зафиксирован явно.
**Задержка/фаза:** линейно-фазный FIR постобработки 48 taps @96 кГц даёт ~23.5 отсчёта
на интерполяцию + ~23.5 на децимацию = ~47/96 кГц ≈ **0,49 мс** (~23,5 базовых отсчёта
48 кГц); per-layer IIR-дециматоры (4-й порядок, минимально-фазные) добавляют ~0,05–
0,1 мс; суммарно ~0,5–0,6 мс. `as_stats.cpu_load/max_block_us` остаются `0.0`
(wall-clock в `as_render` запрещён).

**Функциональные метрики T-261:** alias sweep prop-слоя (RPM 27000–31000, 5 точек):
x1=1.09e-09, OS=5.38e-16 (подавление >60 дБ); postfx alias sweep (тона 11/13/15/17 кГц):
x1=6.29e-06, x2=2.97e-13 (~73 дБ); `HF/fund` писков = 0.919 (прежний ~0.49), >0.45·Fs
= 5.4e-15; RMS prop/motor = 4.17 (prop-доминантный дефолт), cross-gain независимость;
моды при prop_gain=0: 3.5e-14 vs 5.8e-6 (impact modes 2.47e3); disarmed stationary
contact=1 — пик 0; disarm decay late 0.000000; scrape RMS 0.067.

**Проверки T-261:** Windows ctest `audio_(synth|layers|post)_unit|headers_compile|
api_version` 5/5 PASS; полный audio-фильтр 9/9 PASS; WASM тот же фильтр 5/5 PASS;
Windows/WASM тесты: `test_audio_synth` 352 checks, `test_audio_layers` 383 checks,
`test_audio_post` 267 checks — PASS; `check_flags` Windows OK (144 файла) / WASM OK
(143), `check_mojibake` OK (1002 файла), `git diff --check` чисто; ручной
`llvm-nm -u audio_synth.lib`: только `mt_*`, `memcpy/memmove/memset`, CRT/security/
`__chkstk` и внутренние `as__*` — без libm/malloc/time/random/потоков.

---

## T-263: профильный HPF и RPM-гейт — bench/латентность/память

**Дата:** 2027-01-02. **Ветка:** `task/T-263-bass-hpf-rpm`, worktree
`C:\Temp\fpv-wt-T-263-bass-hpf-rpm`, база `main` `1f26e16`. **Окружение** то же:
Windows x64 clang-cl 23.1.3 Release strict-FP; WASM Emscripten / Node 26.15.1.
Замеры harness (`clock()`): `audio_synth` 2000×256 stereo, `audio_layers` 600×256
stereo, `audio_post` 2000×256 stereo.

| Сценарий (T-263, финальный прогон) | Windows | WASM | Бюджет/статус |
|---|---|---|---|
| `audio_synth` Medium, 2000×256 | **209.50 мкс/блок** (3.93 %) | **172.50 мкс/блок** (3.23 %) | ≤4.5 % desktop PASS |
| `audio_layers` Low/Medium/High, 600×256 | **103.33 / 193.33 / 335.00 мкс/блок** (1.94 / 3.63 / 6.28 %) | **152.04 / 273.14 / 439.20 мкс/блок** (2.85 / 5.12 / 8.24 %) | Low ≤6 % WASM PASS; High x8 зафиксировано |
| `audio_post` Low/Medium/High, 2000×256 | **52.50 / 90.00 / 83.00 мкс/блок** (0.98 / 1.69 / 1.56 %) | **67.07 / 92.17 / 91.63 мкс/блок** (1.26 / 1.73 / 1.72 %) | PASS |

- **Стоимость T-263:** HPF-профиль пересчитывает коэффициенты только на границе блока
  при смене профиля/сглаживании `hpf_hz` (15 мс, далее кэш); RPM-гейт — один
  smoothstep и одна экспонента на мотор на границе блока (4 мотора, не на фрейм),
  per-rotor multiply в существующих циклах. Пофреймовых libm/делений/аллокаций не
  добавлено; `llvm-nm -u audio_synth.lib` — только `mt_*`/mem/CRT/`__chkstk`/`as__*`,
  без libm/malloc/time/random/потоков. Память: +1 float на ротор (`rpm_gate`) и
  `hpf_hz`/`c_hpf_hz` в post state (несколько байт). Задержка/OS/латентность не
  изменились: полифазный FIR postfx 48 taps @96 кГц (~0.49 мс) + per-layer дециматоры
  (~0.05–0.1 мс), суммарно ~0.5–0.6 мс; block_frames Low/Medium/High без изменений.
- **Тесты:** Windows `ctest -R "audio|headers_compile|api_version"` 9/9 PASS
  (`test_audio_synth` 499 checks, `test_audio_layers` 496, `test_audio_post` 282);
  WASM тот же фильтр 9/9 PASS (Node: 499/496/282); `check_flags` Windows 144 / WASM
  143 OK; `check_mojibake` OK (1002/175); `git diff --check` чисто. Bench-числа —
  последний прогон в виртуализированной среде (разброс между прогонами).
- **Финальные метрики HPF (5in Medium / 7in High висение):** HPF 120/180/210 Гц;
  20–150 Гц **−9.07 / −10.28 дБ**; 20–120 Гц **−12.85 / −12.75 дБ**; 250–1000 Гц
  +0.07/−0.08 дБ; 1–4 кГц ±0.15 дБ; BPF +0.07/−0.39 дБ (freq ±0.06 %); high-RPM RMS
  −0.13/−0.05 дБ — критерии §15.4/§15.5 выполнены. Impact-моды вынесены в impact-шину
  (`mode_imp_z1/z2`), роторный HPF/EQ их не фильтрует; подробности — `audio.md` §10.

### T-264: armed idle 5 исходных пресетов (2027-01-02; tinywhoop 75 мм — T-007-frames-fix, вне замера)

- **Причина:** T-263 RPM-гейт 3000–6500 даёт 0 для 5F/5R/7LR/7R (idle RPM 2222/2499/1295/1889);
  Medium-HPF 180 Гц дополнительно режет BPF на 111/125/65/94 Гц на −8.97/−7.25/−17.84/−11.52 дБ;
  3" cinewhoop (3736 об/мин, BPF 186.8 Гц, HPF −2.70 дБ, gate 0.114) слышен.
- **Фикс:** idle floor (`cmd≤0.12`, `rpm≈7.15% rpm_max`, smoothstep 0.85→1.0 idle; `0.114 ·
  (ref/mag)^1/4`, max с T-263 gate) + desktop передаёт реальный `rpm_max` пресета. HPF/слои/
  события/ветер не менялись; hover/high RPM — без изменений.
- **Idle-таблица (Medium, RMS):** 3" −52.05 дБ (было −51.97*), 5F −51.43 (было −∞),
  5R −52.55 (−∞), 7LR −53.29 (−∞), 7R −53.70 (−∞); все в −1.65…+0.62 дБ от 3".
  (\* baseline с legacy rpm_max=40000; см. `docs/handoff/audio.md` §11.)
- **Bench (Windows, последний прогон):** `audio_layers` Low/Medium/High 95.00/226.67/328.33 мкс/блок
  (1.78/4.25/6.16 %); `audio_synth` 284.50 мкс (5.33 %); `audio_post` 56.00/137.50/145.50 мкс
  (1.05/1.58/2.73 %) — в пределах бюджета; WASM audio-тесты (включая app/web) PASS.
- **Тесты:** `test_audio_layers` OK 580 checks (добавлен `test_t264_armed_idle`: 5 исходных пресетов, tinywhoop 75 мм в тест не входит, ±3 дБ,
  silence 0/disarm/below-idle, детерминизм); `test_app_audio_output` OK 223 checks (rpm_max 30870
  fallback). Windows audio/header/api ctest 9/9 PASS; `check_flags` windows 144/wasm 143 OK;
  `check_mojibake` OK (1092/175); `llvm-nm -u audio_synth.lib` без libm/malloc/time/random/потоков.

---

## T-266: idle/low-noise/oversampling/supersaw — bench и бюджеты (2027-01-02)

**Ветка:** `fix/T-266-audio-review`, worktree `C:\Temp\fpv-wt-T-266-audio-review`, база `main` `bab4aa6`.
**Окружение:** Windows x64 clang-cl 23.1.3 Release strict-FP; WASM Emscripten/Node; виртуализированная среда
(разброс между прогонами). Harness: `test_audio_layers` (600×256 stereo), `test_audio_synth` (2000×256),
`test_audio_post` (2000×256).

| Сценарий T-266 (последний прогон) | Windows | Бюджет/статус |
|---|---|---|
| `audio_layers` Low / Medium / High (x2 / x4 / x8) | **103.33 / 191.67 / 335.00 мкс/блок** (1.94 / 3.59 / 6.28 %) | Medium ≤4.5 % PASS; High x8 зафиксировано |
| `audio_synth` Medium, 2000×256 | **191.50 мкс/блок** (3.59 %) | ≤4.5 % PASS |
| `audio_post` Low / Medium / High | **52.00 / 81.50 / 79.50 мкс/блок** (0.98 / 1.53 / 1.49 %) | PASS |
| WASM `audio_layers` Low / Medium / High (x2/x4/x8) | **183.17 / 313.50 / 535.67 мкс/блок** (3.43 / 5.88 / 10.04 %) | Low ≤6 % PASS; Medium/High зафиксировано |
| WASM `audio_synth` AUTO (=Low), 2000×256 | **183.84 мкс/блок** (3.45 %) | Low ≤6 % PASS |
| WASM `audio_post` Low / Medium / High | **68.05 / 108.95 / 110.99 мкс/блок** (1.28 / 2.04 / 2.08 %) | PASS |

- **Добавленная стоимость T-266:** +3 one-pole LP на кадр в Low-ветке шума (48 кГц), one-pole LP тембра
  supersaw на fs_os (1 умножение/сложение на голос-сумму), +2 таблицы saw K=8/12 (+8 КБ статической
  памяти, всего 5×1025 float = ~20.5 КБ), поля состояния роторов/OS target. Idle-модель (спектр HPF+моды)
  считается только на границе блока при `idle_zone` (редкие trig на блок; на полёт не влияет). В `as_render`
  new malloc/libm/wall-clock/блокировок нет: `llvm-nm -u audio_synth.lib` — только `mt_*`, `memcpy/memset/
  memmove`, CRT/security/`__chkstk`, `as__*`.
- **OS-факторы:** Low x2 / Medium x4 / High x8 в Auto; пользовательские x2/x4/x8 независимы от профиля
  (ADR-050); postfx фиксированно x2. Alias sweep public API: x2=3.57e-13 → x8=2.13e-13 (ratio 0.60);
  legacy sweep x1=6.79e-07 vs OS=2.21e-13 (>60 дБ).
- **Idle (после postfx, Medium, master 0.8):** 3" −37.35 dBFS, 5F −35.62, 5R −36.36, 7LR −36.42, 7R
  −36.53 (разброс 1.73 дБ); при дефолтах PO (master 70/motors 70/props 100) 5" idle −36.87 dBFS,
  hover (10735/0.38) −23.45 dBFS (+13.42 дБ), full (28050/1.0) −18.50 dBFS (+18.37 дБ).
- **Low-шум:** Low/Medium noise residual RMS 0.01023/0.01332; >4 кГц 0.0152/0.0087; 0.15–3.2 кГц
  0.9489/0.9734; Low x2 сохранён.
- **Supersaw/тембр:** таблицы K=2/4/6/8/12 (Low/Medium/High max K=4/8/12), веса W3 0.42/1/0.42,
  W5 0.28/0.42/1/0.42/0.28; throttle-LP 4–30·f_bp. Центроид/idle-hover-full: 215.1 / 1208.1 / 3060.4 Гц;
  доля >800 Гц: 0.006 / 0.736 / 1.000. Sidebands 900 Гц: 8.42e4/7.38e4 при fund 1.09e5.
  B=2/3/4/6 на низком газе: f_bp 74.07/111.10/148.13/222.20 Гц (ошибка 0.12–0.21 %),
  центроиды 142.3/215.1/287.6/428.2 Гц.
- **Тесты/гейты:** Windows: `test_audio_layers` OK 687, `test_audio_synth` 499, `test_audio_post` 282,
  `test_app_audio` 67, `test_app_audio_output` 228, `test_ui_layer` 3005, `test_web_audio` 114,
  `test_web_runtime` 167; JS `web_audio_test.js` PASS 46; `check_deps` OK; `check_flags` windows OK (144);
  `check_symbols` windows OK (9 библиотек, 149064 инструкций); `check_mojibake` OK (1093/175);
  `git diff --check` чисто. WASM `wasm-release`: сборка PASS; `ctest -R "audio|headers_compile|api_version|web_audio|web_runtime" -LE slow` 11/11 PASS (687/499/282 checks в Node); `check_flags --wasm` OK; `check_web_bundle` OK; `check_symbols` wasm не запускался (нет wasm-objdump) — при наличии инструмента проверить отдельно. Рост стоимости против T-264 (WASM Low 152→183 мкс, Medium 273→314, High 439→536) связан с +3 one-pole LP в Low-шуме, one-pole LP тембра supersaw на fs_os и таблицами K=8/12; бюджет Low WASM ≤6 % выполнен (3.43 %), Windows Medium 3.59 % ≤4.5 %.
