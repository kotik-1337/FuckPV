# handoff: audio postfx (T-257)

**Дата:** 2027-01-01. **Задача:** T-257 — детерминированная цепочка постобработки
`audio_synth` (ADR-048 п. 4/8, RESEARCH-16 §8/§8.1/§10/§13) поверх API v1.1 T-254.
**Ветка:** `task/T-257-audio-postfx` (worktree `C:\Temp\fpv-wt-T-257-audio-post`, база `main`
`bc55483`; в ветку смержены `origin/main` `84a6632` с T-256 `01cf6a4`, T-258 `bc3d3b7` и
T-259 `84a6632`). **Зона:** `src/audio/as_post.c`, `src/audio/as_post_internal.h`,
`src/audio/audio_internal.h`, `src/audio/as_core.c`, `src/audio/as_voice.c` (интеграция шин
T-256/T-257), `tests/unit/test_audio_post.c`, `CMakeLists.txt` (цели/тесты
`audio_layers_unit`/`audio_post_unit` и WASM link-flags), этот файл и раздел postfx в
`docs/perf/audio.md`.
Не менялись: `include/mt_api/audio_synth.h`, UI/app/platform/web, `research/`,
`docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`; `as_events.c` в интеграции не потребовал правок.

## 1. Что реализовано

`as__post_process_mix(as_state*, const as_post_mix_in*, n, channels, out)` — приватная
функция блока, которую `as_render` вызывает вместо прежнего `as__post_process`. Цепочка
(профили Low/Medium/High, см. §2):

```
rotor_l/r -> HPF профильный 120/180/210 Гц (T-263; RBJ biquad Q=0.7071)
          -> low shelf 0 дБ (T-263; ранее +2 дБ @120 Гц в Medium/High)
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

- **Low:** HPF 120 Гц (T-263) + high shelf −2 дБ @6 кГц + soft limiter; low shelf/peak = 0 дБ
  (identity-биквады), сатурация выключена (`sat_amount=0`), компрессор 1:1, sidechain
  выключен.
- **Medium:** полная цепочка §8.1 (T-263: HPF 180 Гц, low shelf 0 дБ, peak +1.5 дБ,
  high shelf −3 дБ, сатурация drive 1.15, компрессор −18 dBFS 2:1 5/80 мс, duck −3 дБ/80 мс,
  ceiling −1.0 dBFS).
- **High:** те же 4 полосы EQ (T-263: HPF 210 Гц, low shelf 0 дБ, peak +1.5 дБ, high shelf −3 дБ),
  сатурация drive 1.2, компрессор 2.5:1 4/100 мс, duck −6 дБ/100 мс, ceiling профиля −0.8 dBFS.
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
  - HPF профильный 120/180/210 Гц (T-263), Q = 1/√2: `alpha = sin(w0)/(2Q)`,
    `b0=(1+c)/2, b1=-(1+c), b2=(1+c)/2, a0=1+alpha, a1=-2c, a2=1-alpha`.
  - Low shelf 120 Гц, high shelf 6 кГц, Q≈0.707 (alpha = sin(w0)/(2Q); для Q=1/√2 это
    совпадает с RBJ shelf S=1), `A=10^(dB/40)`, `sqrtA=sqrt(A)`: формулы RBJ low/high shelf.
    При 0 дБ полка вырождается в тождественный биквад.
  - Peaking 1.2 кГц, Q=0.9, `A=10^(dB/40)`, `alpha=sin(w0)/(2Q)`: формулы RBJ peaking.
  - Расчёт коэффициентов — на границе блока (`mt_sincos`, `mt_exp`, `mt_sqrt` из `core_math`);
  в пофреймовом цикле только float32-арифметика. Коэффициенты пересчитываются только при
  изменении `hpf_hz`/dB-параметров (кэш `c_hpf_hz/c_low_db/c_peak_db/c_high_db`).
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

## 3. Стык с T-256 / T-254 (фактическая интеграция шин rotor/event/impact)

- Приватная структура `as_post_mix_in` (`as_post_internal.h`) содержит указатели на шины
  блока: `rotor_l`, `rotor_r`, `event_l`, `event_r`, `impact_l`, `impact_r`; для моно
  используются `*_l`. Шины event/impact примешиваются после компрессора (приоритет) и
  триггерят sidechain-ducking роторов (Medium −3 дБ/80 мс, High −6 дБ/100 мс, Low — выкл).
- **T-256 `as__voice_render_buses`** (в `as_voice.c`) теперь пишет шесть буферов:
  - **rotor:** BPF-гармоники роторов, аэро/BLDC/ESC-партиалы и широкополосный шум, noise
    профиля Low, prop-wash, ветер/порывы, свист, моды рамы (включая возбуждённые ударом) и
    межмодовую/гиро-составляющую;
  - **event:** событийный ESC-голос (4 голоса) для `AS_EVENT_STARTUP`/`ARM`/`DISARM`/`BEACON`
    и FC-бузер `as_trigger_beeper`; `AS_EVENT_RESPAWN` — управляющее событие (reset/fade-in),
    без тонального сигнала;
  - **impact:** `as_push_impact` (тон+шум удара) и касание/скрейп (`contact`, слой `ct_*`).
  Все шины умножаются на `respawn_gain` (fade-in); `as__voice_trigger_respawn` сбрасывает
  и состояние постобработки (`as__post_reset`), чтобы fade-in стартовал с чистой цепи.
- **`as_render`** (`as_core.c`) вызывает `as__voice_render_buses`, для моно усредняет
  L/R каждой шины в `*_l`, и заполняет `as_post_mix_in` шестью указателями. Таким образом
  sidechain/приоритет событий и ударов работают в реальном рендере, а не только в прямом
  тесте. `as__voice_render` оставлена как legacy-обёртка суммы шин.
- Правки в `audio_internal.h`: `as_post_state post` вместо старых DC-полей T-254,
  сохранены поля T-256, добавлен прототип `as__voice_render_buses`. Публичный контракт
  `include/mt_api/audio_synth.h` не менялся.

## 4. Тесты (`tests/unit/test_audio_post.c`, `audio_post_unit`)

Цель добавлена в CMake/CTest и в WASM link-flags (рядом с `test_audio_synth`). Проверки
(249 проверок, все PASS на Windows x64 clang-cl и WASM/Node):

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
| `test_render_bus_integration` | Реальный `as_render` с T-256: ARM (Bluejay 661.5 Гц) и FC-бузер 2700 Гц (event-шина), удар `as_push_impact` (impact-шина) дуют ротор 500 Гц и слышны; восстановление после hold | PASS: ARM rotor −3.91 дБ, event 0.0815 (ref 0.0475); бузер rotor −3.00 дБ, бузер 0.1054; удар rotor −2.56 дБ, impact peak 0.4283 |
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
4. **Шины event/impact в `as_render` интегрированы** (§3): ARM/STARTUP/DISARM/BEACON и
   FC-бузер идут в event-шину, `as_push_impact` и касание — в impact, роторы/аэро/BLDC/
   ветер/моды — в rotor. `AS_EVENT_RESPAWN` — управляющее событие (reset/fade-in), не
   тональная шина; моды, возбуждённые ударом, остаются в rotor (по требованию «моды — rotor»).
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
9. **После merge `origin/main` (`84a6632`):** `mt_app_smoke` падает на проверке
   `bf_pid` (`bf_pid_valid=1`, факт `45/60/64,48/64/70,74/14/60`, ожидается `36/66/50`);
   это вне audio-зоны (в меню звук не рендерится, `audio_blocks=0`) и воспроизводится без
   прямого участия `src/audio`; остальные 7/8 тестов фильтра (включая все audio-тесты,
   `app_audio_unit`, `app_audio_output_unit`) PASS. Требует проверки оркестратором/на `main`.
10. **Полный быстрый `ctest -LE slow`:** до merge T-257 полный прогон был 101/101 PASS;
    после merge выполнялся обязательный фильтр (7/8 из-за `mt_app_smoke` выше); полный
    прогон после merge — PENDING (запустить в CI/при приёмке). WASM-фильтр — 8/8 PASS.

## 6. Проверки T-257 после merge `origin/main` и интеграции шин (фактические)

- **Windows `windows-clangcl` (clang-cl 23.1.3, Release, Ninja):** полная сборка всех целей
  (`mt_app`, `test_app_audio_output`, `test_web_audio`, `test_audio_layers`, `test_audio_post`,
  `test_audio_synth`, SDL3 и др.) — **PASS** (309 шагов после merge).
  - `test_audio_post.exe`: **249 checks, 0 FAIL**;
    `BENCH audio_post Low: 9.50–13.50 us/block`, `Medium: 23.00–27.50 us/block`,
    `High: 23.00–26.50 us/block` (2000×256 stereo).
  - `test_audio_synth.exe`: **290 checks, 0 FAIL**; `BENCH audio_synth: 60.00 us/block`
    (0.2344 us/frame, 1.12% бюджета блока, 2000×256 stereo Medium).
  - `test_audio_layers.exe`: **285 checks, 0 FAIL**; `BENCH audio_layers Low/Medium/High:
    28.33/63.33/86.67 us/block` (600×256 stereo).
  - `ctest -R "audio_synth_unit|audio_layers_unit|audio_post_unit|headers_compile|api_version|app_audio|mt_app_smoke"`
    — **7/8 PASS**; единственный отказ `mt_app_smoke` на `bf_pid` (см. §5 п. 9; вне audio).
    Остальные: `headers_compile`, `audio_synth_unit`, `audio_layers_unit`, `audio_post_unit`,
    `app_audio_unit`, `app_audio_output_unit`, `api_version_contract` — PASS.
- **WASM (Emscripten 7.0.5 / Node 26.15.1, `wasm-release`):** сборка `test_audio_post`,
  `test_audio_synth`, `test_audio_layers`, `test_web_runtime`, `test_web_audio`,
  `test_headers`, `test_api_version` — PASS;
  `ctest -R "audio_synth_unit|audio_layers_unit|audio_post_unit|headers_compile|api_version|web_runtime_unit|web_audio"`:
  **8/8 PASS** (1.32 с).
  BENCH WASM: `audio_post` Low 11.65, Medium 25.76, High 22.27 мкс/блок; `audio_synth`
  35.12 мкс/блок; `audio_layers` Low/Medium/High 27.43/65.72/89.19 мкс/блок.
- **`check_deps.py --root . --modules modules.json`:** OK (13 модулей, граф ацикличен;
  предупреждение о `src/platform/fs` — вне зоны T-257).
- **`check_flags.py`:** Windows `compile_commands.json` — OK (144 детерминированных файла,
  clang-cl); WASM — OK (143 файла, emcc).
- **`check_symbols.py --build-dir build/windows-clangcl --platform windows`:** OK
  (10 библиотек, 154370 инструкций). WASM `check_symbols` — **PENDING** (`wasm-objdump`
  отсутствует в среде).
- **`check_mojibake.py --root .`:** OK (1005 файлов, бинарных пропущено 175).
- **`git diff --check`:** чисто (штатные LF→CRLF предупреждения git).
- **Полный быстрый `ctest -LE slow`:** до merge T-257 — 101/101 PASS; после merge — PENDING
  (см. §5 п. 10).

## 7. Следующий шаг

1. Ревью и приёмка T-257 оркестратором (PR #293: код-ревью, прогон полного `ctest -LE slow`
   и CI; проверить `mt_app_smoke`/`bf_pid` на актуальном `main` — вероятно, базовая проблема
   merge T-258/T-259 или среды, не audio).
2. T-258/T-259: wall-clock `max_block_us`/`cpu_load` в реальном выводе; T-260 — калибровка
   по железу/прослушивание PO; проверка sidechain/приоритета на реальных стартовых писках
   (уже покрыто интеграционным тестом `test_render_bus_integration`).

---

# handoff: postfx T-261 — anti-aliased нелинейная цепь (x2 oversampling)

**Дата:** 2027-01-01. **Ветка:** `task/T-261-audio-layers`. **Зона:** `src/audio/as_post.c`,
`src/audio/as_post_internal.h`, `src/audio/audio_internal.h`, `tests/unit/test_audio_post.c`,
`docs/handoff/audio_postfx.md`, `docs/handoff/audio.md`, `docs/perf/audio.md`.

- Вся нелинейная цепь (`EQ`/`tanh`-сатурация/linked-компрессор/sidechain-ducking/
  сложение шин/DC-block/soft limiter/мастер) выполняется на **2·Fs = 96 кГц** с
  polyphase FIR интерполяцией/децимацией (prototype 48 taps, Blackman windowed-sinc
  fc=21.5 кГц @96 кГц, DC gain 1; множитель 2 на интерполяции). `os_factor` в
  `as_post_state` = 2 (рабочий) или 1 (тестовый x1 override через
  `as__g.post_os_cur=1` / `as__g.os_override=1`). Фактор x2 фиксирован для Low/
  Medium/High — отклонение от x8 на High зафиксировано в `docs/perf/audio.md`
  (приоритет CPU-бюджета; alias-sweep показывает ~73 дБ подавления).
- Bypass (`AS_FLAG_DISABLE_POSTFX`) остаётся точным проходным трактом 48 кГц (без
  polyphase/линейных фильтров). При `channels=1` обрабатывается только L; mono/stereo
  эквивалентность сохранена.
- Оптимизации: полифазные FIR пропускаются для нулевых event/impact шин; одинаковые
  L/R impact-каналы (как в `as_render`) интерполируются один раз и дублируются;
  декватные состояния/коэффициенты — детерминированные, только float32; коэффициенты
  FIR строятся в `as_post_reset` через `mt_sin/mt_cos` (без аллокаций).
- Задержка/фаза: FIR N=48 линейно-фазный, задержка 23.5 отсчёта на 96 кГц на каждую
  сторону (интерполяция + децимация) ≈ **0,49 мс** (~23,5 отсчёта 48 кГц); с
  per-layer дециматорами суммарно ~0,5–0,6 мс; `test_audio_post` и
  `test_audio_layers` учитывают задержку в окнах анализа.
- Тест `test_post_nonlinear_alias_sweep` (тона 11/13/15/17 кГц, алиас 3-й гармоники
  tanh): x1=6.29e-06, x2=2.97e-13 (отношение 4.7e-8, ~73 дБ). THD/peak/компрессор/
  sidechain/anti-zipper/bypass детерминизм — все 267 checks PASS (Windows и WASM).
- CPU: Windows `audio_post` Low/Medium/High — 54.0/78.5/77.5 мкс/блок (1.01/1.47/
  1.45 % бюджета 5.33 мс); полный `as_render` Medium — 186–210 мкс/блок (3.5–3.9 %,
  ≤4.5 %); WASM Low `audio_layers` — 135 мкс/блок (2.53 %, ≤6 %). Подробная таблица —
  `docs/perf/audio.md`.

---

# T-263: профильный HPF 120/180/210 Гц, снятие low shelf и bypass impact-мод (мини-ресерч §15)

**Дата:** 2027-01-02. **Ветка:** `task/T-263-bass-hpf-rpm` (worktree
`C:\Temp\fpv-wt-T-263-bass-hpf-rpm`, база `main` `1f26e16`). **Зона:** `src/audio/as_post.c`,
`src/audio/as_post_internal.h`, `src/audio/audio_internal.h`, `src/audio/as_voice.c`,
`tests/unit/test_audio_{layers,post,synth}.c`, этот файл, `docs/handoff/audio.md`,
`docs/perf/audio.md`. `include/mt_api/audio_synth.h` не менялся.

- В `as_post_profile_params` добавлен `hpf_hz`: **Low 120, Medium 180, High 210 Гц**;
  в `as_post_state` — сглаженный `hpf_hz`, кэш `c_hpf_hz` и пересчёт коэффициентов на
  границе блока при изменении частоты/полок (`coef_transition` уже даёт anti-zipper).
  HPF — RBJ high-pass 2-го порядка Q=0.7071 (12 дБ/окт) на `fs_post` (96 кГц).
- `low_shelf_db` Medium/High снят: **+2 → 0 дБ** (identity-полка); Low остаётся 0 дБ.
  Peak +1.5 дБ @1.2 кГц и high shelf −3 дБ @6 кГц (Low −2 дБ) сохранены. Фильтры
  применяются только к шине роторов до сатурации/компрессора; event/impact добавляются
  после них и HPF/EQ не проходят; bypass/DC-block/лимитер/профили не затронуты.
- **Impact-моды отдельно от rotor HPF/EQ:** `mode_imp` (возбуждение мод ударом)
  обрабатывается отдельным банком `mode_imp_z1/z2` и суммируется в impact-шину;
  роторное возбуждение (`p_bus`/`bus_sq_lp`/gyro) остаётся в `mode_z1/z2` и rotor-шине.
  Это сохраняет impact thump 70–115 Гц (без HPF/EQ) при поднятом HPF роторной шины.
- Диагностика причины доводки: мода 118 Гц пренебрежимо мала в 20–150 Гц
  (`DISABLE_MODAL`: 271→274 у 7H, 155→169 у 5M); 5"/Medium 20–120 Гц — аэро-шум
  пропеллера (`prop_only` 43.3 из 41.9; `DISABLE_NOISE` 0.005), 7"/High 20–150 Гц —
  High-партиала `f_m` 121.75 Гц (`motor_only` 247 из 271).
- Фактические метрики против `main` до T-263: 5"/Medium висение 20–150 Гц **−9.07 дБ**,
  20–120 Гц **−12.85 дБ**; 7"/High висение 20–150 Гц **−10.28 дБ**, 20–120 Гц
  **−12.75 дБ**; 250–1000 Гц ±1.5 дБ (+0.07/−0.08), 1–4 кГц ±1 дБ (+0.09…+0.15);
  BPF +0.07/−0.39 дБ (freq без сдвига, ±0.5 %), high-RPM RMS −0.13/−0.05 дБ. Критерии
  §15.4/§15.5 выполнены; отклонений не осталось.
- Тесты: `test_filter_design_response` обновлён на HPF 120/180/210 и identity полки 0 дБ;
  `test_profiles_low_medium_high` — hpfs 120/180/210, low_shelf 0, Medium vs Low на
  120 Гц −4.80 дБ; `test_t263_bass_hpf` в `test_audio_layers.c` — строгие критерии
  §15.4/§15.5, BPF/high-RPM/event-impact без фильтра. `test_audio_post` OK (282 checks),
  `test_audio_layers` OK (496 checks). CPU postfx (последний прогон): Windows
  52.50/90.00/83.00 мкс/блок (0.98/1.69/1.56 %); WASM 67.07/92.17/91.63 мкс
  (1.26/1.73/1.72 %) — см. `docs/perf/audio.md`.

## T-264: armed idle и профильный HPF (2027-01-02)

- Профильный HPF **не менялся**: Low 120 / Medium 180 / High 210 Гц, RBJ Q=0.7071, до сатурации/
  компрессора; low shelf 0, peak +1.5 дБ @1.2 кГц, high shelf −3 дБ @6 кГц, impact-моды в отдельном
  банке и без HPF/EQ; критерии T-263 на висении/высоких оборотах сохранены (тесты не менялись).
- Слышимость idle обеспечена в `as_voice.c` (не в postfx): preset-aware idle floor при `cmd≤0.12` и
  `rpm` около 7.15% `rpm_max`, с компенсацией `sqrt(sqrt(ref/mag_hpf(BPF)))` к уровню 3" cinewhoop.
  На Medium фактические RMS: 3" −52.05 дБ, 5F −51.43, 5R −52.55, 7LR −53.29, 7R −53.70 дБ
  (все в пределах −1.65…+0.62 дБ от 3"). HPF остаётся активным и на idle (бас не возвращается),
  0 об/мин/дизарм и обороты ниже 0.85·idle тихи; hover/high RPM (`cmd>0.12`) идут прежним путём.
- `rpm_max` в desktop-дескрипторе теперь из пресета (`kv·cells·4.2·0.70`, как в web), fallback 40000;
  подробности и таблица — `docs/handoff/audio.md` §11, bench — `docs/perf/audio.md`.
## T-266: idle, Low-шум и независимый oversampling (2027-01-02)

- **`as_post.c` и профильные фильтры не менялись:** HPF остаётся Low 120 / Medium 180 / High 210 Гц
  (RBJ Q=0.7071), low shelf 0 дБ, peak +1.5 дБ @1.2 кГц, high shelf −3 дБ @6 кГц; нелинейная цепь — x2
  (96 кГц) как в T-261; event/impact-шины по-прежнему после компрессора и без rotor HPF/EQ.
- **Idle-калибровка (T-266 п.1, в `as_voice.c`):** idle_gain рассчитывается из спектральной мощности
  BPF+supersaw(+шум+моды) **после профильного HPF** (аналитическая магнитуда 2-го порядка Q=0.7071 и
  комплексная передача мод на fs_os), чтобы пост-HPF/пост-postfx RMS был одинаковым на всех 5 исходных пресетах
  (tinywhoop 75 мм, T-007-frames-fix, в замер T-266 не входил; всего поставляемых пресетов — 6).
  Замеры после postfx (Medium, master 0.8): 3" −37.35 dBFS, 5F −35.62, 5R −36.36, 7LR −36.42, 7R −36.53
  (разброс 1.73 дБ; ранее −51…−54 dBFS). При дефолтах PO (master 70/motors 70/props 100) 5" idle −36.87 dBFS,
  hover +13.42 дБ, full +18.37 дБ. T-263 метрики HPF/гейта (5in Medium −9.11/−12.94 дБ; 7in High
  −10.38/−12.03 дБ; 1–4 кГц ±1 дБ; BPF ±0.5 дБ) сохранены.
- **Low-шум:** 4-полюсный LP3200 + HP150 на общем шуме Low (вместо 1-полюсного) и амплитуда sqrt(Σbb²)
  вместо 0.75·Σbb; Low x2 сохранён. Шумовой остаток: Low RMS 0.01023 vs Medium 0.01332, >4 кГц доля
  0.0152 vs 0.0087, 0.15–3.2 кГц 0.949 vs 0.973.
- **Независимый oversampling (ADR-050):** postfx остаётся фиксированно x2 (os_factor post = 2; только
  внутренний тестовый override x1 даёт 1); per-layer OS синтезных слоёв управляется отдельно
  (`Auto/x2/x4/x8`), на postfx не влияет. Public API v1.3 append-only, структуры не изменены.
- **Проверки:** `test_audio_post` OK (282 checks), `test_audio_layers` OK (687), `test_audio_synth` OK (499);
  алиасный postfx sweep x1=6.29e-06 / x2=2.36e-13; bench postfx Windows 52/81.5/79.5 мкс/блок
  (0.98/1.53/1.49 %). Подробности — `docs/handoff/audio.md` §12 и `docs/perf/audio.md`.
