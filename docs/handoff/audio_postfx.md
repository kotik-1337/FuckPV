# handoff: audio postfx (T-257)

**Дата:** 2027-01-01. **Задача:** T-257 — детерминированная цепочка постобработки
`audio_synth` (ADR-048 п. 4/8, RESEARCH-16 §8/§8.1/§10/§13) поверх API v1.1 T-254.
**Ветка:** `task/T-257-audio-postfx` (worktree `C:\Temp\fpv-wt-T-257-audio-post`, база `main`
`bc55483`). **Зона:** `src/audio/as_post.c`, новый `src/audio/as_post_internal.h`,
минимальные правки `src/audio/audio_internal.h`/`src/audio/as_core.c` (интеграция вызова),
новый `tests/unit/test_audio_post.c`, `CMakeLists.txt` (только цель/тест `audio_post_unit`
и WASM link-flags), этот файл и раздел postfx в `docs/perf/audio.md`.
Не менялись: `as_voice.c`/`as_events.c` (параллельно T-256), `include/mt_api/audio_synth.h`,
UI/app/platform/web, `research/`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`.

## 1. Что реализовано

`as__post_process_mix(as_state*, const as_post_mix_in*, n, channels, out)` — приватная
функция блока, которую `as_render` вызывает вместо прежнего `as__post_process`. Цепочка
(профили Low/Medium/High, см. §2):

```
rotor_l/r -> HPF 25 Гц (RBJ biquad) -> low shelf +2 дБ @120 Гц (Q~0.707)
          -> peaking +1.5 дБ @1.2 кГц (Q0.9) -> high shelf -3 дБ @6 кГц (Q~0.707)
          -> tanh(drive*x)/drive (drive 1.15 Medium / 1.2 High)
          -> linked-компрессор -18 dBFS (2:1 Medium / 2.5:1 High; attack 5/4 мс,
             release 80/100 мс; детектор max(|L|,|R|))
          -> sidechain-ducking роторной шины от activity event/impact
             (-3 дБ/80 мс Medium; -6 дБ/100 мс High; Low — выкл)
          -> + шины event/impact ПОСЛЕ компрессора (приоритет событий)
          -> DC-block (однополюсный, pole 0.998)
          -> soft limiter (Паде-tanh) ceiling профиля
          -> мастер-громкость (ramp внутри блока к сглаженному out_gain_cur)
          -> финальный clamp к as_config.limiter_ceiling
```

- **Low:** HPF 25 Гц + high shelf −2 дБ @6 кГц + soft limiter; low shelf/peak = 0 дБ
  (identity-биквады), сатурация выключена (`sat_amount=0`), компрессор 1:1, sidechain
  выключен.
- **Medium:** полная цепочка §8.1 (low shelf +2 дБ, peak +1.5 дБ, high shelf −3 дБ,
  сатурация drive 1.15, компрессор −18 dBFS 2:1 5/80 мс, duck −3 дБ/80 мс, ceiling −1.0 dBFS).
- **High:** те же 4 полосы EQ, сатурация drive 1.2, компрессор 2.5:1 4/100 мс, duck −6 дБ/100 мс,
  ceiling профиля −0.8 dBFS.
- **`AS_FLAG_DISABLE_POSTFX`** обходит всю цепочку: сумма шин rotor+event+impact без
  EQ/сатуры/компрессора/sidechain/DC-block/лимитера, остаются мастер-громкость и финальный
  clamp к `as_config.limiter_ceiling`; `limiter_blocks` не инкрементится (совместимо с T-254).
- **`as_config.limiter_ceiling`:** `0 -> 0.89` (валидация 0.1..1.0 уже в `as_init`, T-254).
  Эффективный потолок limiter = `min(config.limiter_ceiling, ceiling профиля)`, финальный
  clamp всегда к `config.limiter_ceiling`. Поэтому при дефолтном конфиге 0.89 High-профиль
  фактически ограничен −1.0 dBFS; чтобы получить −0.8 dBFS (0.91201084), нужно задать
  `limiter_ceiling >= 0.912` (например 1.0). Это сознательное ограничение публичного
  контракта «пик <= limiter_ceiling».
- **`as_stats`:** `peak_abs` — максимум |sample| после soft limiter, до мастера/финального
  clamp (как в T-254; при `AS_FLAG_DISABLE_POSTFX` — максимум сырой суммы шин до clamp).
  `limiter_blocks` — число блоков, где сработала коленка soft limiter (0.75·ceil) при
  включённой цепочке. `cpu_load` и `max_block_us` остаются `0.0` (T-254: wall-clock в
  `as_render` запрещён; замеры — тестовым harness, см. `docs/perf/audio.md`).

## 2. Алгоритмы, коэффициенты, детерминизм

- **RBJ-биквады** (нормировка `a0=1`, форма Direct Form II Transposed, состояние на канал):
  - HPF 25 Гц, Q = 1/√2: `alpha = sin(w0)/(2Q)`, `b0=(1+c)/2, b1=-(1+c), b2=(1+c)/2,
    a0=1+alpha, a1=-2c, a2=1-alpha`.
  - Low shelf 120 Гц, high shelf 6 кГц, Q≈0.707 (alpha = sin(w0)/(2Q); для Q=1/√2 это
    совпадает с RBJ shelf S=1), `A=10^(dB/40)`, `sqrtA=sqrt(A)`: формулы RBJ low/high shelf.
    При 0 дБ полка вырождается в тождественный биквад.
  - Peaking 1.2 кГц, Q=0.9, `A=10^(dB/40)`, `alpha=sin(w0)/(2Q)`: формулы RBJ peaking.
  - Расчёт коэффициентов — на границе блока (`mt_sincos`, `mt_exp`, `mt_sqrt` из `core_math`);
    в пофреймовом цикле только float32-арифметика. Коэффициенты пересчитываются только при
    изменении dB-параметров (кэш `c_low_db/c_peak_db/c_high_db`).
- **Сатурация:** `tanh_fast(x)` — Padé [7/6] (`x·(135135 + 17325x² + 378x⁴ + x⁶) /
  (135135 + 62370x² + 3150x⁴ + 28x⁶)`), аргумент клампится к ±4 (|tanh(4)|≈0.99933),
  результат ограничен ±1; только арифметика/деление. Выход `tanh(drive·x)/drive`
  (единичный small-signal gain), смешивание dry/wet по `sat_amount` (0 на Low).
- **Компрессор:** порог −18 dBFS = 0.12589254 линейно; детектор `max(|L|,|R|)` (linked
  stereo; для моно — |L|); огибающая `env += (det-env)·coef_atk/rel`,
  `coef = 1 − mt_exp(−1/(τ·48000))` (attack 5/4 мс, release 80/100 мс). Статическая кривая:
  выше порога `over_db = 6.0206·(log2(env)−log2(threshold))`,
  `gain = 2^(−over_db·(1−1/ratio)/6.0206)`; `log2_fast`/`exp2_fast` — только арифметика и
  битовые операции над float32 (мантисса/экспонента; полиномы), без libm. Ниже порога/при
  ratio≤1 — gain=1.
- **Sidechain:** активность шин event/impact (|sample|>1e-5) перезаряжает hold
  (`hold_samples = duck_hold_ms·48`); пока hold>0 целевой gain = `10^(−duck_db/20)`, иначе
  1.0; сглаживание gain: attack τ=3 мс, release τ=15 мс (по-отсчётно, коэффициенты на блоке).
  Ducking применяется к роторной шине после компрессора; сами event/impact в него не входят.
- **DC-block:** `y[n] = x[n] − x[n−1] + 0.998·y[n−1]` (15 Гц) — **до** soft limiter (см. §5).
- **Soft limiter:** существующая из T-254 Паде-tanh-форма: линейно до `0.75·ceiling`, выше
  `u=(|x|−t)/(ceiling−t)` клампится к 1, `shape=u(27+u²)/(27+9u²)`, `y=t+(ceiling−t)·shape`,
  `|y| ≤ ceiling` математически. Максимум формы на u=1 ≈ 0.944·ceiling (полка не достигает
  ceiling; потолок — строгая верхняя граница), затем финальный clamp к `config.limiter_ceiling`.
- **Мастер-громкость:** `as_core` по-прежнему сглаживает `out_gain_cur` на блоке (τ≈12 мс;
  `AS_FLAG_NO_SMOOTHING`/первый блок — синхронно), а `as_post` линейно интерполирует gain
  внутри блока от значения предыдущего блока к новому (без ступеньки на границе блока).
- **Anti-zipper при смене профиля:** параметры профиля сглаживаются на границе блока
  (τ=15 мс, `alpha=1−mt_exp(−n/(0.015·FS))`, `AS_FLAG_NO_SMOOTHING` — мгновенно); внутри
  блока коэффициенты всех 4 биквадов, drive/amount сатурации, ratio компрессора и
  эффективный потолок лимитера линейно интерполируются по отсчётам между предыдущим и новым
  блоком. Область устойчивости биквадов 2-го порядка выпукла, поэтому линейная интерполяция
  устойчивых коэффициентов остаётся устойчивой. В горячем пути нет libm/аллокаций/блокировок/IO.
- **Моно/стерео:** при `channels=1` обрабатывается только канал 0 (моно-буфер), генерируемый
  `as_render` при `base_channels=1`/`AS_FLAG_FORCE_MONO`; стерео — два канала с общими
  коэффициентами и общим linked-детектором компрессора, состояние фильтров/DC — на канал.
- **Порядок и границы блока:** вся подготовка (сглаживание параметров, коэффициенты,
  attack/release, duck target/hold, ramp мастера) — в `as__post_prepare_block()` на границе
  блока; пофреймово — только арифметика.

## 3. Стык с T-256 / T-254 (шины rotor/event/impact)

- Приватная структура `as_post_mix_in` (`as_post_internal.h`) содержит указатели на шины
  блока: `rotor_l`, `rotor_r` (обязательная), `event_l`, `event_r`, `impact_l`, `impact_r`
  (опционально, NULL = нулевая шина); для моно используются `*_l`. Шины event/impact
  примешиваются после компрессора (приоритет), с собственным gain 1.0 (громкости слоёв/UI
  применяются upstream — T-256/UI `audio.beeps`/`audio.rotors`; постобработка даёт только
  приоритет/ducking и защиту потолка).
- **Сейчас (до слияния T-256):** `as__voice_render` (T-254/T-256) возвращает единый стерео-микс
  роторов+beep+impact. `as_render` (`as_core.c`) кладёт его в `mix.rotor_l/r`, а
  `event_*/impact_* = NULL`, с явным `TODO(T-256/T-257)`-хуком. Поэтому в текущем
  `as_render` beep/impact временно проходят через EQ/компрессор как часть rotor-шины и
  sidechain в реальном рендере не срабатывает; вся цепочка и приоритет полностью реализованы
  и проверены напрямую в `test_audio_post` (синтетические шины).
- **После слияния T-256 интеграция минимальна:** в `as_voice.c`/`as_render` нужно отдать
  отдельные буферы rotor/event/impact (или сумму, эквивалентную `as_post_mix_in`) и заполнить
  `mix.event_l/r`, `mix.impact_l/r` в `as_render` — `as_post.c`/интерфейс менять не требуется.
- Правки в `audio_internal.h`: подключён `as_post_internal.h`, добавлено поле
  `as_post_state post` в `as_state`, заменён прототип `as__post_process` на
  `as__post_process_mix`. Правка `as_core.c`: только вызов в `as_render` (сборка
  `as_post_mix_in` + TODO). `as_voice.c`/`as_events.c` не трогались.

## 4. Тесты (`tests/unit/test_audio_post.c`, `audio_post_unit`)

Цель добавлена в CMake/CTest и в WASM link-flags (рядом с `test_audio_synth`). Проверки
(240 проверок, все PASS на Windows x64 clang-cl и WASM/Node):

| Блок | Что проверяется | Факт |
|---|---|---|
| `test_filter_design_response` | АЧХ HPF/полок/пика на синусах/магнитудах (HPF −3 дБ @25 Гц, low shelf +2 дБ @10 Гц / +1 дБ @120 Гц, peak +1.5 дБ @1.2 кГц, high shelf −3/−2 дБ @16 кГц, identity при 0 дБ) | PASS |
| `test_tanh_fast` | Padé-tanh: 0/±1/большие, нечётность, монотонность, нечисловые | PASS |
| `test_compressor_static_curve` | Medium 2:1 (−3 дБ при +6 дБ env, −6 дБ при +12 дБ), High 2.5:1 (0.5^0.6, 0.25^0.6), Low 1:1; интегрально Medium peak 0.2430 vs Low 0.4003 | PASS |
| `test_compressor_attack_release` | env/gain/peak по 1 мс блокам: attack +5 мс = 0.531 от steady; gain 1.0→0.519; release +80 мс = 0.369, +200 мс = 0.082, восстановление до 1.0 | PASS |
| `test_linked_stereo` | тихий R (1300 Гц, 0.04) один → 0.04735; при громком L (300 Гц, 0.5) → 0.02596 (−5.22 дБ), т.е. linked-детектор давит оба канала | PASS |
| `test_worst_case_ceiling` | Сумма 4 ESC-бип (с гармониками) + удар (90 Гц, exp τ80мс) + полный газ (4 ротора) + та же телеметрия/impact/event через публичный `as_render`: пики 0.47222 (cap 0.5), 0.84056 (cap 0.89), 0.86134 (High cap 0.91201); моно; `limiter_blocks>0`; `peak_abs<=cap`; всё конечно | PASS |
| `test_profiles_low_medium_high` | Параметры профилей (таблица §1), АЧХ Low→Medium: 120 Гц +1.02 дБ (середина полки +1 дБ), 1.2 кГц +1.50 дБ, 10 кГц −0.90 дБ; хеши профилей различаются | PASS |
| `test_thd_medium_high` | THD 1 кГц (амплитуда 0.25, steady-окно 0.5 с, гармоники 2..10): Low −138.75 дБ, Medium −40.73 дБ, High −40.02 дБ (все ≥ −35 дБ по отчёту); компонента 20 кГц −173.24 дБ отн. 1 кГц | PASS |
| `test_bypass_flag` | `AS_FLAG_DISABLE_POSTFX`: вход проходит без изменений (master 1), master 0.5 линейно, финальный clamp к 0.5 при входе 2.0, `limiter_blocks=0`; включённая цепочка отличается (EQ) | PASS |
| `test_sidechain_priority` | Событие 1 кГц (0.3) при роторе 500 Гц (0.03): Medium duck −3.00 дБ, High −6.00 дБ, Low 0.00 дБ; событие слышно (амплитуда 0.300); hold сохраняется (+10..30 мс после конца), восстановление к 140..160 мс (Medium −0.02 дБ, High −0.11 дБ); impact-шина тоже ducking (−4.48 дБ); без шин duck=1 | PASS |
| `test_determinism` | Публичный сценарий (телеметрия/impact/arm/startup) для Low/Medium/High: `as_reset`/reinit → одинаковый хеш и побайтово одинаковый выход; прямая цепочка (rotor/event/impact) — побайтово одинакова | PASS |
| `test_anti_zipper` | Смена профиля Low→Medium на границе блока: boundary delta 0.00248 при interior max 0.00388; смена master 1.0→0.25 на границе блока: boundary 0.00217 при interior max 0.03474; output finite, эффект смены достигается плавно | PASS |
| `test_mono_stereo` | Нет перекрёстного влияния каналов (R строго 0 при только L); моно == L-канал стерео при L==R (<1e-5); запись моно не выходит за frames (canary) | PASS |
| `test_gain_ceiling_edges` | ceiling 0→0.89; ceiling 0.1 + master 1.5 → peak 0.10000; High + ceiling 1.0 → lim_effective 0.91201, peak 0.86134; High + ceiling 0.89 → peak ≤0.89 и effective=0.89; master 0 → точная тишина; master 1.5 → clamp ≤0.89; ceiling 0.05/1.1 отвергаются | PASS |
| `test_bench` | CPU-bench 2000×256 stereo (см. `docs/perf/audio.md`); `cpu_load/max_block_us` остаются 0 | PASS |

`test_audio_synth`/`audio_synth_unit` не менялся и остаётся зелёным: **290 checks, 0 FAIL**
на Windows и WASM (baseline-ожидания менять не потребовалось; мастер-громкость применяется
после нелинейных стадий, поэтому тест пропорциональности 0.25/0.5 сохраняется, лимитер и
`DISABLE_POSTFX`-семантика сохранены).

## 5. Отклонения / решения / открытые вопросы

1. **DC-block перенесён до soft limiter** (в отчёте §8.1 указан после мастера): однополюсный
   15 Гц HPF после лимитера имеет перерегулирование до ~2× на резких перепадах (например,
   ограниченный многотональный худший случай + удар), из-за чего выход упирался в жёсткий
   финальный clamp `as_config.limiter_ceiling` и потолок профиля (−0.8 dBFS у High) не
   соблюдался. При порядке «…шины → DC-block → soft limiter → мастер → clamp» потолок
   профиля гарантируется математически, а финальный clamp остаётся страховкой публичного
   контракта. Тесты подтверждают пики ≤ ceiling и отсутствие клиппинга.
2. **High −0.8 dBFS vs `limiter_ceiling`:** `limiter_ceiling` публичного конфига имеет
   приоритет (пик всегда ≤ него). Дефолт 0.89 ограничивает High до −1.0 dBFS; для −0.8 dBFS
   нужно `limiter_ceiling >= 0.91201084` (допустимо до 1.0). Задокументировано в §1.
3. **Форма soft limiter** оставлена из T-254 (Паде-tanh, `u(27+u²)/(27+9u²)`): она строго
   ≤ ceiling, но асимптотически достигает ≈0.944·ceiling; потолок — верхняя граница, а не
   целевая громкость. Менять форму без ADR/причины не стали (совместимость с T-254).
4. **Шины event/impact в `as_render`:** до слияния T-256 единый микс `as__voice_render`
   идёт как rotor-шина; sidechain в реальном `as_render` появится после минимальной
   интеграции (§3). Цепочка и приоритет полностью протестированы напрямую.
5. **`cpu_load`/`max_block_us` = 0.0** в `as_stats` (T-254 замечание): wall-clock в
   `as_render` не используется. Замеры — harness `clock()` в `test_audio_post`/
   `test_audio_synth`, записаны в `docs/perf/audio.md`.
6. **`peak_abs` при bypass** измеряется по сырой сумме шин (до мастера/clamp) — так же, как в
   T-254; при включённой цепочке — после soft limiter (до мастера/clamp). В hot-case тестах
   `peak_abs <= ceiling`.
7. **`check_symbols` WASM:** `wasm-objdump` отсутствует в среде — проверка PENDING.
   `check_symbols` Windows проходит, но (как и в T-254) скрипт пока не сканирует `src/audio`
   в `DET_MODULES`; ручная проверка `llvm-nm -u audio_synth.lib` не выявила libm/malloc/time.
8. **Новый заголовок `as_post_internal.h`** — приватный (в `src/audio/`), публичный контракт
   `include/mt_api/audio_synth.h` не менялся; `AS_API_VERSION` остался `0x0110`.

## 6. Проверки T-257 (фактические)

- **Windows `windows-clangcl` (clang-cl 23.1.3, Release, Ninja):** сборка `audio_synth`,
  `test_audio_synth`, `test_audio_post`, `test_headers`, `test_api_version` — PASS.
  - `test_audio_synth.exe`: `BENCH audio_synth: 29.50–38.50 us/block` (2000×256 stereo
    Medium), **290 checks, 0 FAIL**.
  - `test_audio_post.exe`: **240 checks, 0 FAIL**;
    `BENCH audio_post Low: 9.50–14.00 us/block`, `Medium: 24.00–27.50 us/block`,
    `High: 26.00–26.50 us/block` (2000×256 stereo).
  - `ctest --test-dir build/windows-clangcl -R "audio_synth_unit|audio_post_unit|headers_compile|api_version" --output-on-failure`:
    **4/4 PASS** (0.33 с).
  - Полная сборка всех целей и полный быстрый `ctest -LE slow` — **PENDING** (запущены
    в фоне, на момент фиксации результат не зафиксирован из-за прерывания сессии;
    выборочный `ctest -R "audio_synth_unit|audio_post_unit|headers_compile|api_version"`
    — 4/4 PASS; повторить при приёмке/в CI).
- **WASM (Emscripten 7.0.5 / Node 26.15.1, `wasm-release`):** сборка `test_audio_post`,
  `test_audio_synth`, `test_headers`, `test_api_version` — PASS;
  `ctest --test-dir build/wasm-release -R "audio_synth_unit|audio_post_unit|headers_compile|api_version"`:
  **4/4 PASS** (0.48 с). `test_audio_synth` 290 checks, `test_audio_post` 240 checks.
  BENCH WASM: `audio_post` Low 21.02, Medium 64.76, High 72.67 мкс/блок; `audio_synth`
  75.64 мкс/блок.
- **`check_deps.py --root . --modules modules.json`:** OK (13 модулей, граф ацикличен;
  предупреждение о `src/platform/fs` — вне зоны T-257).
- **`check_flags.py`:** Windows `compile_commands.json` — OK (144 детерминированных файла,
  clang-cl); WASM — OK (143 файла, emcc).
- **`check_symbols.py --build-dir build/windows-clangcl --platform windows`:** OK
  (1 библиотека, 3005 инструкций — `core_math`; `src/audio` скриптом пока не сканируется).
  Ручной `llvm-nm -u audio_synth.lib`: запрещённых libm/malloc/time/clock/pthread символов
  нет. WASM `check_symbols` — **PENDING** (`wasm-objdump` отсутствует).
- **`check_mojibake.py --root .`:** OK (981 файлов, бинарных пропущено 175).
- **`git diff --check`:** чисто (штатное предупреждение git о LF→CRLF для `as_post.c`).

## 7. Следующий шаг

1. Ревью и приёмка T-257 оркестратором (код-ревью PR, прогон CI/полного `ctest -LE slow`).
2. После слияния T-256 — минимальная интеграция шин в `as_render`/`as_voice.c` (заполнить
   `event_*/impact_*` в `as_post_mix_in`, убрать TODO) и проверка sidechain/приоритета на
   реальных стартовых писках/ударах.
3. T-258/T-259: wall-clock `max_block_us`/`cpu_load`, SDL3 Audio/WebAudio вывод; T-260 —
   калибровка по железу/прослушивание PO.
