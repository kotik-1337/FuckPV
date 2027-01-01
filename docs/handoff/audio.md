# handoff: audio_synth (T-254)

**Дата:** 2027-01-01. **Задача:** T-254 — append-only API v1.1 `include/mt_api/audio_synth.h`
(ADR-048 п. 6, RESEARCH-16 §7.3) + каркас/инфраструктура модуля `audio_synth` (`src/audio/`).
**Ветка:** `task/T-254-audio-synth-api` (worktree `C:\Temp\fpv-wt-T-254-audio`, база `main`
`28e6dba`). **Зона:** `include/mt_api/audio_synth.h`, `src/audio/**`,
`tests/unit/test_audio_synth.c`, `CMakeLists.txt` (подключение модуля/теста),
`docs/handoff/audio.md`, `docs/perf/audio.md`. `modules.json` уже содержал `audio_synth`
с зависимостью `core_math` — не менялся. UI/app/platform/web, `research/`,
`docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, чужие `include/mt_api/*` не менялись.

## 1. Что реализовано в T-254

- **API v1.1 (append-only, `AS_API_VERSION 0x0110`)** — см. §2.
- **Модуль `src/audio/`** (статическая библиотека `audio_synth`, CMake
  `mt_add_deterministic_module(audio_synth DEPS core_math)`):
  - `audio_internal.h` — приватное состояние синглтона, атомарные примитивы (без публичного
    `<stdatomic.h>`), общие хелперы (таблица синусов, фазовый инкремент, xorshift32);
  - `as_core.c` — `as_init`/`as_shutdown`, валидация `as_config` и `as_drone_desc`
    (legacy 208/full 348), `as_set_drone_desc` (двойной буфер), `as_set_profile`,
    `as_set_master_gain`/`as_get_master_gain`, `as_set_muted`, `as_reset`, seqlock-снапшот
    (`as_push_telemetry`, `as_peek_telemetry`), `as_get_stats` (struct_size 0/72/56),
    `as_render` (блок-цикл 256..512, нарезка любых `frames`), `as_mic_enable/disable/read`,
    кольцо микрофона;
  - `as_events.c` — SPSC-очереди `as_push_impact` (16) и `as_push_event` (16, v1.1),
    счётчики `dropped_impacts`/`dropped_events`/`events_processed`, почтовый ящик
    `as_trigger_beeper` (последняя команда перекрывает предыдущую), drain до 4 записей
    за блок, обработка событий startup/arm/disarm/beacon/respawn;
  - `as_voice.c` — базовая детерминированная генерация: 4 ротора (BPF-гармоники
    1/2/3 по профилю LOW/MEDIUM/HIGH, тон `f_e`, широкополосный шум xorshift32),
    beep-голос (огибающие attack/release, placeholder-тоны Bluejay/BLHeli_S/AM32),
    impact-огухание (90 Гц + LP-шум, τ 80 мс), respawn fade-in 100 мс со сбросом фаз;
  - `as_post.c` — DC-block (0.998), мягкий лимитер (Паде-tanh, ceiling `limiter_ceiling`,
    по умолчанию 0.89), master/mute gain, финальный clamp, `peak_abs`/`limiter_blocks`;
- **Тесты:** `tests/unit/test_audio_synth.c` (`audio_synth_unit`, 290 проверок) — layout
  и append-only поля v1.1 (static_assert), init/shutdown/reinit и валидация конфигурации,
  дескриптор (legacy/full/диапазоны), seqlock/peek и 4 ретрая при нечётном seq, очереди
  impact/event и переполнение, beep/события/перекрытие команды, детерминизм и `as_reset`
  (хеш и побайтовое равенство), mute/master/profile/AUTO, лимитер/`DISABLE_POSTFX`,
  mic ring (stereo/mono/частичное чтение/переполнение), границы block/channels, timeout
  500 мс/underruns, struct_size статистики, информационный `BENCH`.
- **Документы:** этот файл и `docs/perf/audio.md`.

## 2. API v1.1 (append-only)

Все существующие имена/поля/порядок сохранены; новые поля только в конец структур.
Глобальный `MT_API_VERSION` (`mt_types.h`) остался `0x0120` (тест `api_version_contract`
не менялся); версия заголовка — `AS_API_VERSION 0x0110`.

| Структура | v1 размер | v1.1 размер | Добавлено в конец | Смещения |
|---|---|---|---|---|
| `as_telemetry` | 96 | 128 | `thrust_n[4]`, `v_ax_m_s[4]` | 96, 112 |
| `as_drone_desc` | 208 | 348 | `prop_pitch_m` (208), `beep_firmware` (212), `beep_strength` (213), `startup_beep_enable` (214), `beacon_enable` (215), `beacon_delay_s` (216), `melody[128]` (220) | см. static_assert в тесте |
| `as_stats` | 56 | 72 | `dropped_events` (56), `events_processed` (64) | 56, 64 |
| `as_event` | — | 32 (новый) | `tick`, `type`, `flags`, `strength`, `_reserved[2]`, `_pad` | type 8, strength 16 |
| `as_config` | 40 | 40 | новых полей нет; новые биты `flags` | — |
| `as_mic_config` | 12 | 12 | не менялась | — |

- **Константы:** `AS_API_VERSION 0x0110`, `AS_EVENT_QUEUE_CAP 16`, `AS_BEEP_QUEUE_CAP 8`,
  `AS_BEEP_MELODY_BYTES 128`; `AS_BEEP_FIRMWARE_NONE=0`, `BLHELI_S=1`, `BLUEJAY=2`,
  `AM32=3`, `CUSTOM=4`; `AS_EVENT_STARTUP=1`, `ARM=2`, `DISARM=3`, `BEACON=4`, `RESPAWN=5`;
  `AS_PROFILE_AUTO=0xFF` (добавлен в enum, значения 0/1/2 не менялись);
  `AS_FLAG_DISABLE_BEEP=0x0080`, `AS_FLAG_DISABLE_POSTFX=0x0100` (следующие свободные
  биты после 0x0001..0x0040).
- **`struct_size` и legacy-префикс:**
  - `as_config`: только `sizeof(as_config)` (40), иначе `MT_ERR_INVALID`;
    `_reserved[3]` должны быть 0; неизвестные биты `flags` отклоняются;
    `sample_rate` только 48000; `block_frames` 0 (по профилю: LOW 512, MEDIUM/HIGH 256)
    или 256..512 кратно 32; `channels` 1|2; `profile` LOW|MEDIUM|HIGH|AUTO;
    `master_gain` 0..1.5; `limiter_ceiling` 0 => 0.89, иначе 0.1..1.0; `max_voices` 1..64.
  - `as_drone_desc`: `sizeof(as_drone_desc)` (348) — полная v1.1; `208` — legacy-префикс v1
    (новые поля получают дефолты: `prop_pitch_m=0.11684`, `beep_firmware=BLUEJAY`,
    `beep_strength=40`, `startup/beacon=1`, `beacon_delay_s=600`, `melody=0`); иной размер —
    `MT_ERR_INVALID`. `_reserved[3]` сохраняют семантику «0» (ненулевое => ошибка).
    Нулевые скаляры получают дефолты (motor_gain 1.0, wind 1/900, 250 Гц, 16, 2.0, 18,
    0.10, 0.05, prop_dia 0.127, prop_pitch 0.11684, modes 6 по умолчанию, beep_strength 40,
    beacon_delay 600), **кроме** явных выключателей: `beep_firmware=0` = NONE,
    `startup_beep_enable=0`, `beacon_enable=0` (в полной v1.1-структуре). Проверяются
    диапазоны (частоты мод 0 < f < 0.45·Fs, Q 1..64, pwm 24|48|96, spin 0|1, firmware 0..4,
    булевы 0|1, конечность/неотрицательность и т.п.).
  - `as_stats` в `as_get_stats`: `struct_size` = 0 (заполняется 72), 72 (полностью) или 56
    (legacy: заполняются только поля v1, размер остаётся 56, байты 56..71 не трогаются);
    иной размер — `out` не изменяется.
  - `as_telemetry` не имеет `struct_size` (базовый POD-контракт); v1.1-поля читаются/пишутся
    как единая структура 128 байт (приложение и модуль компилируются с одной версией
    заголовка). `as_impact`/`as_event` — 32 байта.
- **Новые функции:** `int as_push_event(const as_event* ev)` (SPSC 16; невалидные события —
  тип вне 1..5, `flags != 0`, `_reserved != 0`, нечисловой `strength` — отклоняются и
  считаются в `dropped_events`; `strength` санитизируется в [0,1], 0 => 1 для beacon/respawn);
  `int as_set_profile(as_profile)` (атомарно, применяется на границе следующего блока;
  `MT_OK` или `MT_ERR_INVALID`).
- **Сохранены:** `as_push_impact`, `as_trigger_beeper` (кламп freq 500..6000, duration
  10..2000; последняя команда перекрывает предыдущую), `as_peek_telemetry`,
  `as_get_stats`, `as_mic_*`, `as_set_master_gain`/`as_get_master_gain`, `as_set_muted`,
  `as_reset`.

## 3. Архитектура и состояние

- Один статический синглтон `as__g` (BSS, без кучи): ~0.53 МБ (кольцо микрофона
  65536×2 float = 512 КБ, таблица синусов 1025 float = 4.1 КБ, дескрипторы 3×348 Б,
  кольца impact/event 2×512 Б, голоса/фильтры/статистика — единицы КБ). `as_init`
  заполняет состояние `memset`, таблицу синусов `mt_sin(2π·k/1024)` (1024+1, `[1024]=[0]`),
  фиксированные PRNG-сиды; повторный `as_init` детерминированно переинициализирует.
- **Слои/файлы под будущие задачи:** T-256 дописывает модель слоёв в `as_voice.c`
  (широкополосный шум по роторам, гармоники BPF для B=2/3/4, BLDC-партиалы `6f_e`/`84f_m`,
  ESC-алиас, свист, ветер, моды рамы, скрейп, мелодия Bluejay из `melody[128]`, 4 ESC,
  таймер маяка); T-257 дописывает постобработку в `as_post.c` (HPF/EQ/сатурация/компрессор/
  шина событий/sidechain); `as_core.c`/`as_events.c` — транспорт и тактовая сетка блоков.
- **Порядок блока `as_render`:** применить `as_reset`/profile/desc на границе блока →
  seqlock-чтение телеметрии (до 4 попыток; при неудаче — прошлый снапшот, счётчик
  `seqlock_retries`) → сглаживание (alpha 0.35; `AS_FLAG_NO_SMOOTHING` => 1; первый блок
  после init/reset — синхронно; таймаут 500 мс по счёту блоков => `underruns++` и
  затухание alpha 0.1) → master/mute gain (τ 12 мс, `1−mt_exp(−n/(0.012·48000))`) →
  drain impact/event (до 4) и beep mailbox → расчёт частот/амплитуд/панорам на блоке →
  пофреймовый рендер голосов → DC-block/мягкий лимитер/master/clamp → выход + mic ring →
  статистика. `frames` дробится на внутренние блоки `block_frames`; `frames=0` или
  `channels` вне 1..2 — безопасный no-op; `AS_FLAG_FORCE_MONO`/`channels=1` дают моно.
- **Профили:** LOW — 1 гармоника BPF; MEDIUM — 2; HIGH — 3; `AS_PROFILE_AUTO` = MEDIUM на
  desktop, LOW в WASM (`__EMSCRIPTEN__`). `block_frames` фиксируется при `as_init`
  (0 => LOW 512, MEDIUM/HIGH 256); смена профиля на лету меняет тембр, но не размер блока.

## 4. Thread model и атомарность

- **sim-поток (единственный писатель):** `as_push_telemetry` (seqlock: seq нечётный →
  запись 128 Б → seq чётный; fence release/acquire), `as_push_impact`, `as_push_event`
  (SPSC: head пишет producer, tail читает consumer; при полном кольце теряется новое
  событие и инкрементится `dropped_*`), `as_trigger_beeper` (почтовый ящик с seqlock-
  версией; эквивалент очереди 8 с перекрытием последней командой).
- **audio-поток (единственный потребитель):** `as_render` — seqlock-чтение, drain очередей,
  генерация, post, mic push. Аллокаций/блокировок/libm/wall-clock нет; только float32,
  `mt_sin/mt_cos/mt_exp` на границе блока, таблица синусов и xorshift32 в горячем пути.
- **any-поток:** `as_set_profile`, `as_set_master_gain`, `as_set_muted`, `as_reset`
  (флаг, применяется на границе блока), `as_get_stats`, `as_peek_telemetry`,
  `as_mic_read` (один потребитель). `as_set_drone_desc` — двойной буфер (main пишет
  неактивный слот, публикует индекс атомарно; audio применяет на границе блока).
- Атомики инкапсулированы в `audio_internal.h`: GCC/Clang/emcc `__atomic_*`, MSVC cl
  (не clang-cl) — `_Interlocked*`; публичный заголовок не требует `<stdatomic.h>`.
  В WASM без потоков операции вырождаются в обычные load/store.
- **Микрофон:** SPSC-кольцо 65536 фреймов; audio пишет блок после post/master (то, что
  слышно), конвертируя 1↔2 канала (моно→стерео дублируется, стерео→моно усредняется);
  читатель один, неблокирующий. При переполнении отбрасываются новые фреймы (безопасно
  для SPSC; отклонение от «старые» в `audio_design.md`).

## 5. Что НЕ входит в T-254 (следующие задачи)

- **T-256:** полная синтез-модель (аэро-шум/гармоники 2/3/4 лопастей, BLDC/ESC-партиалы,
  свист/ветер/моды/скрейп, мелодия Bluejay из `melody[128]`, 4 ESC с рассинхроном,
  последовательности startup/arm/disarm/beacon, таймер маяка по тикам).
- **T-257:** полная цепочка постобработки (HPF 25 Гц, полки/пиковый EQ, tanh-сатурация,
  linked-компрессор, отдельная шина событий, sidechain, метрики THD/спектра).
- **Интеграция (T-258 и далее):** SDL3 Audio/WebAudio, `settings_audio.json`/UI-подэкран
  «Звук», проводка телеметрии/событий из симуляции, wall-clock замеры `cpu_load`/
  `max_block_us`, добавление `src/audio` в `check_flags.py`/`check_symbols.py` (вне зоны
  T-254).

## 6. Отклонения / решения / открытые вопросы

1. **Коды возврата:** в исходном заголовке комментарий обещал `MT_ERR_* (<0)`, но
   `mt_status` в `mt_types.h` положительный (`MT_ERR_INVALID=1` и т.д.). Приведено к
   проектному контракту `mt_status`: `MT_OK (0)` / `MT_ERR_* (>0)`; комментарии
   обновлены, поведение отражено в тестах.
2. **`cpu_load` и `max_block_us` в `as_stats` = 0.0** в T-254: модуль не использует
   `time.h`/`clock()` (запрещены для платформенных заголовков в `audio_synth` и мешают
   детерминизму); первичный замер выполнен тестовым harness (`BENCH` в
   `test_audio_synth.c`) и записан в `docs/perf/audio.md`. Подключение платформенного
   таймера/внешнего замера — задача интеграции.
3. **CHANGELOG:** в репозитории нет `CHANGELOG.md` (упомянут в ADR-048/ORCHESTRATOR, но
   файл отсутствует). Изменение версии зафиксировано в `audio_synth.h` (`AS_API_VERSION
   0x0110`) и в этом handoff; глобальный `MT_API_VERSION` не менялся (0x0120,
   `test_api_version`/`api_version_contract` зелёные). Если оркестратор введёт CHANGELOG —
   запись нужно перенести туда.
4. **`melody[128]` размещён в `as_drone_desc`** (а не в `as_config`): логически относится
   к прошивке/дескриптору дрона (ADR-048 §6 допускает data-driven мелодию; RESEARCH-16 §7.3
   перечисляет поле мелодии). Все нули => встроенная мелодия Bluejay; синтез — T-256.
5. **`as_telemetry` без `struct_size`:** v1.1-поля добавлены в конец и читаются целиком;
   legacy-префикс по размеру применим только к структурам с `struct_size` (`as_config`,
   `as_drone_desc`, `as_stats`, `as_mic_config`).
6. **`as_reset`:** сбрасывает фазы/PRNG/фильтры/огибающие/статистику/индексы mic ring и
   применяет сглаживание синхронно на границе блока; снапшот телеметрии сохраняется, уже
   поставленные в SPSC-очереди impact/event не удаляются (потокобезопасность), старая
   команда бипера считается применённой. Повторный прогон с одинаковыми вызовами
   детерминирован (тест).
7. **Микрофонное кольцо:** при переполнении отбрасываются новые фреймы (а не старые, как
   в `audio_design.md`), чтобы не было гонки producer/consumer за индекс читателя.
8. **Полная v1.1-структура `as_drone_desc` с нулями** даёт `beep_firmware=NONE`,
   `startup_beep_enable=0`, `beacon_enable=0` (явные выключатели); legacy-префикс 208 даёт
   Bluejay/вкл/40/600. Это задокументировано в заголовке и проверено тестом.
9. **`AS_FLAG_DISABLE_POSTFX`** в T-254 обходит DC-block и мягкий лимитер (финальный clamp
   к ceiling остаётся); в T-257 флаг распространится на всю цепочку.
10. **Сборка `windows-clangcl` в этой среде:** CMake 4.5 + SDL3 включает C++ и при
    `clang-cl` только для C требует также `-DCMAKE_CXX_COMPILER=clang-cl` (иначе ошибка
    mixed frontend variants). Конфигурация выполнена с этим флагом; коду/пресету это не
    относится (пресет не менялся — вне зоны), стоит учесть оркестратору.
11. **`check_flags.py`/`check_symbols.py`** пока не включают `src/audio` в списки
    аудируемых путей (скрипты вне зоны T-254); модуль собирается через
    `mt_add_deterministic_module` (strict-FP `/fp`-флаги), а отсутствие libm/malloc
    проверено ручным `llvm-nm` (см. §7).

## 7. Проверки T-254 (фактические)

- Сборка `windows-clangcl` (clang-cl 23.1.3, Release): полная сборка всех целей (645 шагов)
  PASS, включая `audio_synth`, `test_audio_synth`, `test_headers`, `test_api_version`;
  `test_audio_synth` — **290 checks, 0 FAIL**.
- CTest Windows: выборочно `audio_synth_unit` PASS (0.03 с), `headers_compile` PASS,
  `api_version_contract` PASS; полный default-набор
  `ctest --test-dir build/windows-clangcl -LE slow -j 4` — **99/99 PASS** (172.99 с).
- WASM (Emscripten 7.0.5, Node 26.15.1): `test_audio_synth`, `test_headers`,
  `test_api_version` собраны; `audio_synth_unit` PASS, `headers_compile` PASS,
  `api_version_contract` PASS (0.17 с суммарно).
- `check_deps.py --root . --modules modules.json`: OK (13 модулей, граф ацикличен;
  `audio_synth` использует только `core_math`).
- `check_flags.py --compile-commands build/windows-clangcl/compile_commands.json`: OK
  (144 детерминированных файла, clang-cl).
- `check_symbols.py --build-dir build/windows-clangcl --platform windows`: OK (1 библиотека,
  3005 инструкций — `audio_synth` пока не в списке `DET_MODULES` скрипта); WASM-вариант
  PENDING (`wasm-objdump` отсутствует в среде).
- Ручной `llvm-nm -u audio_synth.lib`: только внутренние `as__*`, `as__g`, `mt_sin`,
  `mt_cos`, `mt_exp`, `memcpy`, `memset`, `__chkstk` и CRT-символы `_fltused`/
  `__security_cookie`/`__security_check_cookie` (без libm/malloc/времени/потоков) —
  см. `docs/perf/audio.md`.
- `check_mojibake.py --root .`: OK (969 файлов, бинарных пропущено 175).
- `git diff --check`: чисто (только штатное LF/CRLF-предупреждение git).
- `docs/perf/audio.md`: первичный `BENCH` — 9.0–10.5 мкс/блок (Windows, 2000×256 stereo
  Medium), ~0.035–0.041 мкс/фрейм, 0.17–0.20 % бюджета блока 5.33 мс; полный бюджетный
  замер — после T-256/T-257/T-258.

## 8. Следующий шаг

1. Ревью и приёмка T-254 оркестратором (код-ревью, полный default `ctest -LE slow` на
   Windows/WASM в CI).
2. T-256: синтез-слои и стартовые последовательности в `as_voice.c` (API v1.1 уже готов,
   `melody[128]`/`prop_pitch_m`/события/профили используются).
3. T-257: постобработка в `as_post.c` (флаги/структуры уже заложены).
4. T-258/интеграция: аудио-вывод, UI-настройки, проводка телеметрии/событий, wall-clock
   статистика и включение `src/audio` в гейты `check_flags`/`check_symbols`.
