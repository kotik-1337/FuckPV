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
