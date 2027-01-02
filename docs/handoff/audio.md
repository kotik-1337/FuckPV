# handoff: audio_synth (T-254 каркас/API v1.1 + T-256 слои и событийный голос)

**Дата:** 2027-01-01. **Задачи:**
- **T-254** — append-only API v1.1 `include/mt_api/audio_synth.h` (ADR-048 п. 6, RESEARCH-16 §7.3)
  и каркас/инфраструктура модуля `audio_synth` (`src/audio/`); ветка `task/T-254-audio-synth-api`.
- **T-256** — полная процедурная модель слоёв (роторы/BLDC/ESC/шум/ветер/моды/удар/касание) и
  событийный голос (BLHeli_S/Bluejay/мелодия/arm/disarm/beacon/FC buzzer); ветка
  `task/T-256-audio-synth-core` (worktree `C:\Temp\fpv-wt-T-256-audio-core`, база `main` `bc55483`).

**Зона T-256:** `src/audio/as_voice.c`, `src/audio/as_events.c`, `src/audio/audio_internal.h`,
`tests/unit/test_audio_layers.c` (новый), `CMakeLists.txt` (только новый тест), `docs/handoff/audio.md`,
минимально `tests/unit/test_audio_synth.c` (тайминги стартовой мелодии, см. §6.1).
**Не менялись:** `include/mt_api/audio_synth.h` (API v1.1), `src/audio/as_post.c` (зона T-257),
`src/audio/as_core.c`, UI/app/platform/web, `research/`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`.

## 1. Что реализовано

### 1.1 T-254 (каркас, сохранён)

- **API v1.1 (append-only, `AS_API_VERSION 0x0110`)** — см. §2.
- **Модуль `src/audio/`** (статическая библиотека `audio_synth`, CMake
  `mt_add_deterministic_module(audio_synth DEPS core_math)`):
  - `audio_internal.h` — приватное состояние синглтона, атомарные примитивы (без публичного
    `<stdatomic.h>`), общие хелперы (таблица синусов, фазовый инкремент, xorshift32), состояние
    слоёв/событий T-256;
  - `as_core.c` — `as_init`/`as_shutdown`, валидация `as_config` и `as_drone_desc` (legacy 208/full
    348), `as_set_drone_desc` (двойной буфер), `as_set_profile`, `as_set_master_gain`/
    `as_get_master_gain`, `as_set_muted`, `as_reset`, seqlock-снапшот (`as_push_telemetry`,
    `as_peek_telemetry`), `as_get_stats` (struct_size 0/72/56), `as_render` (блок-цикл 256..512,
    нарезка любых `frames`), `as_mic_*`, кольцо микрофона; **в T-256 не менялся**;
  - `as_events.c` — SPSC-очереди `as_push_impact` (16) и `as_push_event` (16), счётчики
    `dropped_impacts`/`dropped_events`/`events_processed`, почтовый ящик `as_trigger_beeper`
    (последняя команда перекрывает), drain до 4 записей за блок; в T-256 события передаются в
    событийный голос `as__voice_trigger_event`, удары — с `pos_frd` для возбуждения мод;
  - `as_post.c` — DC-block (0.998), мягкий лимитер (Паде-tanh, ceiling `limiter_ceiling`, по
    умолчанию 0.89), master/mute gain, финальный clamp, `peak_abs`/`limiter_blocks`; **T-256 не
    трогал** (полная постобработка — T-257);
  - `as_voice.c` — базовая генерация T-254, в T-256 заменена полной моделью слоёв и событийным
    голосом (см. §1.2).

### 1.2 T-256 — слои синтеза и событийный голос

Все входы телеметрии/дескриптора клампятся; при нулевых новых полях (`thrust_n`, `v_ax_m_s`)
используется детерминированный fallback.

**Роторы (4, equal-power панорама по `rotor_pos_frd.y`, ±0.6):**
- **BPF-гармоники:** `f_m = |rpm|/60`, `f_bp = B·f_m`, `B = blades` (`0 → 3`), до 6 гармоник.
  Веса `w_k(B)`: B=2 `{1, .34, .16, .08, .04, .02}`, B=3 `{1, .45, .24, .13, .07, .04}`,
  B=4 `{1, .55, .31, .18, .10, .06}`, B>4 — дополнительное затухание `(4/B)^(k−1)` (разумный
  спад, проверено B=6). Наклон гармоник зависит от `prop_pitch_m/prop_dia_m` и tip Mach
  (`bright`), амплитуда — от `cmd`, `rpm/rpm_max`, нагрузки (см. ниже), `motor_gain`.
  Партиалы `≥ 0.45·Fs` пропускаются.
- **Широкополосный аэро-шум:** отдельный xorshift32-сид на ротор (`0x9E3779B9`, `0x85EBCA6B`,
  `0xC2B2AE35`, `0x27D4EB2F`), полоса 0.15–3.2 кГц (1-полюсный HP 150 Гц + 4-полюсный LP
  3.2 кГц; High добавляет SVF-«горб» `f_hump = clamp(900·(pitch/D)/0.9, 700, 1800)` Гц, Q≈0.9).
  Амплитуда `0.30·bb_weight(B)·cmd^1.1·(0.3+0.7·min(rpm/rpm_max,1))·(0.6+0.4·clamp(Ma/0.55,0,1.5))
  ·(1+0.15·ibat_n+0.05·load)·J_mod·boost_mod`, `bb_weight = {B≤2:0.8, B=3:1.0, B=4:1.2, B>4:
  clamp(1.2+0.08·(B−4),1.2,1.6)}`, `Ma = v_tip/343`, `v_tip = π·D·f_m`. Турбулентное AM
  `1+0.15·LP30(white)` (Medium/High). Boost по `Δcmd/Δt > 0.5/с`: +10 % на 80 мс (сглаженно на
  блоке).
- **Ветер/порывы:** `g_w = wind_gain·min(v²·wind_gain_coeff, 1)` (`v=airspeed_m_s`, default
  coeff 1/900), `fc = clamp(wind_lp_hz_min + wind_lp_hz_per_ms·v, min, 2500)`, 2-полюсный LP.
  Medium/High — стерео (2 независимых PRNG) + порывы (2 LFO 0.11/0.23 Гц + LF-шум 2 Гц, ±25 %);
  Low — моно без порывов. `ambient` добавляет низкоуровневый шум.
- **Свист (Medium/High):** `w = clamp((v_tip−90)/160, 0, 1)`, `fc = clamp(whistle_hz_ratio·
  mean(f_bp), 1200, 8000)`, `Q = whistle_q` (default 18), SVF BPF от белого шума, gain
  `whistle_gain·w²·(0.5+0.5·cmd_mean)`. На Low выключен.
- **Prop-wash (Medium/High):** белый шум → HP 300 Гц + 4-полюсный LP 2.5 кГц, gain
  `0.05·Σ cmd_i^2.5`.
- **Моды рамы:** `frame_mode_count` (Low — 3, Medium/High — 6) BPF-биквады RBJ (constant peak
  gain) с коэффициентами на блоке из `frame_modes_hz/q/gain`; вход
  `bus + 0.25·LP4k(bus²) + gyro_term`, где `bus` — сухой суммированный сигнал роторов до
  панорамы; `gyro_body` даёт AM `1+0.10·clamp(|gyro|/20,0,1)` и слабое возбуждение модов.
  Импульс удара задаётся целевой амплитудой отклика и нормируется на `b0` биквада на блоке
  (`AS_MODE_IMP_SCALE=0.5`, микс `AS_MODE_MIX=0.6`).
- **Касание/скрейп:** при `contact > 0`: белый шум → HP 400 + LP 1600, AM «треск» LP 60 Гц,
  gain `contact·(0.15+0.25·min(v/15,1))`.
- **Удары (`as_push_impact`):** тон с падением частоты (70–115 Гц) + шумовой импульс (τ 20 мс),
  общий декей τ 80 мс; `surface` 0 — земля (моды), 1 — препятствие (×1.15, моды ×1.2),
  2 — пропеллер/трава (×0.6, только короткий шум, без мод). Направление по `pos_frd.x+y`.
- **Респавн:** сброс фаз/фильтров/PRNG и fade-in 100 мс.
- **Нагрузка/поток (fallback):** `load = thrust_n/15` если `thrust_n > 0`, иначе
  `clamp(0.65·cmd + 0.35·clamp(ibat_a/60,0,2), 0, 2)`; `v_ax` если ненулевой, иначе
  `airspeed_m_s`; `J = v_ax/(f_m·D)` клампится `[-2,3]`.

**BLDC/ESC (на ротор):**
- Партиалы: `f_e = p·f_m`, `2·f_e`, `3·f_e` (только High), `6·f_e`, `84·f_m`, `f_m` (High),
  `f_esc`. Амплитуды: `0.075·cmd^0.75·load` для `f_e`, `×0.35` для `2f_e`, `×0.18` для `3f_e`,
  `0.045·cmd^0.75·load` для `6f_e`, `0.010·√cmd` для `84f_m`, `0.15·base` для `f_m`;
  `load = 1+0.15·clamp(load_est,0,2)`. `p` из `pole_pairs` (0→7).
- ШИМ-алиас: `f_pwm = pwm_khz·1000`, `N = max(1, round(f_pwm/max(f_e,200)))`,
  `f_esc = |N·f_e − f_pwm|`; веса 24/48/96 кГц = `1.0/0.6/0.3`; амплитуда
  `esc_gain·w_pwm·cmd²·load` (см. §6.2), тон пропускается при `f_esc < 60 Гц` и `≥0.45·Fs`.
- Профили: Low — `f_e`, `f_esc`, любые партиалы `≥10 кГц` отключены; Medium — `f_e`, `2f_e`,
  `6f_e`, `84f_m`, `f_esc`; High — все + `3f_e`, `f_m`. Все партиалы `≥0.45·Fs` пропускаются.
- Синтез аддитивный (таблица синусов, целочисленные фазы) — без алиасинга.

**Событийный голос (ESC + FC buzzer):**
- **BLHeli_S (firmware=1):** f1/f2/f3/f4 = 835.6/972.0/1107.5/1220.9 Гц, длительности
  143.6/144.0/162.5/163.8 мс; последовательность §5.4: 200 мс pre → f1 → 30 мс → f2 → 30 мс →
  f3 → 30 мс → 350 мс → 3×f1 → 200 мс → 3×f4 → 150 мс (итого ≈2.3623 с).
- **Bluejay (2) / CUSTOM (4):** 100 мс pre → мелодия → 150 мс post. Мелодия — data-driven из
  `as_drone_desc.melody[128]` (4 байта метаданных + до 62 пар Temp4/Temp3): `Temp3=0` — пауза
  `Temp4` мс, иначе `period = 24.72·Temp3 + 399.3 мкс`, `f = 1e6/period`,
  `dur = Temp4·period`; при нулевом/некорректном блобе — встроенная мелодия
  `B4/E5/B4/F#5/E5/B5/B5` = 492.4/661.5/492.4/733.5/661.5/983.0/983.0 Гц с паузами 13/13/13/211 мс
  (байты `2,58,4,32, 52,66, 13,0, 69,45, 13,0, 52,66, 13,0, 78,39, 211,0, 69,45, 208,25, 52,25, 0`).
- **4 ESC:** детюн `{1.0, 0.994, 1.005, 0.996}` (±0.4–0.6 %), задержки старта `+0/+4/+8/+12 мс`,
  гейны `{1.0, 0.90, 0.95, 0.88}`; High — лёгкая панорама ESC, Low/Medium — центр.
- **ARM/DISARM/BEACON:** Bluejay/CUSTOM: ARM = f2_short 661.5 Гц/66.3 мс, DISARM = f1_short
  492.4 Гц/60.9 мс, BEACON = f4 983.0 Гц/211.6 мс; BLHeli_S: ARM f4 1220.9/163.8, DISARM f1
  835.6/143.6, BEACON f4 1220.9/163.8; AM32 (3) — placeholder 700/600/1000 Гц.
- **Флаги/поля дескриптора:** `beep_firmware` (0 — события молчат; FC buzzer отдельно),
  `beep_strength` (громкость `clamp(strength/40,0,2)`), `startup_beep_enable`,
  `beacon_enable`; `beacon_delay_s` — авто-маяк: после DISARM отсчёт по сэмплам (не wall-clock),
  затем тон f4 и повтор каждые 3 с, пока не придёт ARM; `AS_FLAG_DISABLE_BEEP` глушит всё;
  `AS_EVENT_RESPAWN` — сброс + fade-in. Cell-count не синтезируется.
- **Гармоники события/бипера:** до 8 гармоник `{1,.5,.33,.25,.2,.16,.12,.10}`, фазы `0.17k`,
  нормировка 1/2.66; профиль задаёт число гармоник 4/6/8; партиалы `≥0.45·Fs` пропускаются.
  События не сглаживаются как параметры, а гейтируются линейными attack 4 мс / release 8 мс
  (для коротких нот — масштабируются `dur/2`), огибающие не создают кликов.
- **FC buzzer (`as_trigger_beeper`):** почтовый ящик T-254, тот же гармонический тон и
  attack/release; поля `beep_active`/`beep_*` сохранены для контрактных тестов T-254.

**Профили Low/Medium/High/Auto (переключение `as_set_profile` на границе блока):**

| Подсистема | Low | Medium | High |
|---|---|---|---|
| BPF-гармоники | 2 | 4 | 6 |
| Аэро-шум | 1 общий моно (HP+LP) | 4 ротора (HP + 4-LP + турбулентность) | 4 ротора + «горб» 0.7–1.8 кГц |
| BLDC-партиалы | `f_e`, `f_esc`, >10 кГц off | `f_e`, `2f_e`, `6f_e`, `84f_m`, `f_esc` | все + `3f_e`, `f_m` |
| Моды рамы | 3 | 6 | 6 |
| Свист / prop-wash | выкл / выкл | вкл / вкл | вкл / вкл |
| Ветер | моно, без порывов | стерео + порывы | стерео + порывы |
| События: гармоники / ESC | 4 / 4 | 6 / 4 | 8 / 4 + ширина |
| `block_frames` (as_init) | 512 | 256 | 256 |

`AS_PROFILE_AUTO` — Medium на desktop, Low в WASM (`__EMSCRIPTEN__`). `active_voices` считается
как 4 ротора + событийный голос + FC-бипер + удар и клампится `max_voices` (шумовые/модовые слои
входят в голос ротора и отдельно не считаются — сохранена совместимость с T-254 тестом
`active_voices == 4`).

**Детерминизм и бюджеты:** фиксированные PRNG-сиды xorshift32, целочисленные фазовые
аккумуляторы, коэффициенты фильтров/амплитуды пересчитываются на границе блока через
`mt_sin/mt_cos/mt_exp/mt_sqrt`; в `as_render` — только float32, таблица синусов и арифметика;
0 malloc/libm/wall-clock/random. Память синглтона выросла примерно на 2–3 КБ (сегменты событий
64×8 Б, голоса ESC 4×~56 Б, состояния роторов/фильтров) при прежнем кольце микрофона 512 КБ.
Профильный bench (Windows x64 clang-cl Release, 600×256 stereo): Low ≈13–15 мкс/блок,
Medium ≈30–35 мкс/блок (0.6 % бюджета 5.33 мс), High ≈40–43 мкс/блок (0.8 %).

## 2. API v1.1 (append-only, без изменений в T-256)

Все существующие имена/поля/порядок сохранены; новые поля только в конец структур.
Глобальный `MT_API_VERSION` (`mt_types.h`) остался `0x0120`; версия заголовка —
`AS_API_VERSION 0x0110`.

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
  `AS_PROFILE_AUTO=0xFF`; `AS_FLAG_DISABLE_BEEP=0x0080`, `AS_FLAG_DISABLE_POSTFX=0x0100`.
- **`struct_size` и legacy-префикс** — см. T-254 handoff (без изменений): `as_config` 40,
  `as_drone_desc` 348/full или 208/legacy (дефолты новых полей), `as_stats` 0/72/56.
- **Функции** — без изменений: `as_init`, `as_shutdown`, `as_set_drone_desc`, `as_set_profile`,
  `as_set_master_gain`, `as_get_master_gain`, `as_set_muted`, `as_reset`, `as_push_telemetry`,
  `as_peek_telemetry`, `as_push_impact`, `as_push_event`, `as_trigger_beeper`, `as_get_stats`,
  `as_render`, `as_mic_enable/disable/read`.

## 3. Архитектура и состояние

- Один статический синглтон `as__g` (BSS, без кучи): ~0.53 МБ (кольцо микрофона 512 КБ,
  таблица синусов 4.1 КБ, дескрипторы 3×348 Б, кольца impact/event, состояния T-256).
  `as_init` заполняет состояние `memset`, таблицу синусов `mt_sin(2πk/1024)`, фиксированные
  PRNG-сиды; повторный `as_init` детерминированно переинициализирует.
- **Порядок блока `as_render`:** применить `as_reset`/profile/desc на границе блока →
  seqlock-телеметрия → сглаживание (alpha 0.35; `NO_SMOOTHING` => 1; первый блок синхронно;
  таймаут 500 мс => `underruns++`, alpha 0.1) → master/mute gain (τ 12 мс) → drain impact/event
  (до 4) и beep mailbox → `as__voice_update_block` (частоты/амплитуды/коэффициенты/авто-маяк) →
  пофреймовый рендер слоёв и событий → DC-block/мягкий лимитер/master/clamp (`as_post.c`) →
  выход + mic ring → статистика. `frames` дробится на блоки `block_frames`.
- **Слои/файлы под задачи:** T-257 дописывает постобработку в `as_post.c` (HPF 25 Гц, полки/
  пиковый EQ, tanh-сатурация, linked-компрессор, отдельная шина событий/ударов, sidechain,
  метрики THD/спектра). T-256 `as_post.c` не менял: сейчас в тракте только DC-block 0.998 +
  мягкий лимитер + master/mute. События и удары в T-256 микшируются в общий float32-микс до
  лимитера (отдельная шина — T-257).

## 4. Thread model и атомарность

Без изменений с T-254:
- **sim-поток:** `as_push_telemetry` (seqlock), `as_push_impact`/`as_push_event` (SPSC),
  `as_trigger_beeper` (seqlock-почтовый ящик).
- **audio-поток:** `as_render` — seqlock-чтение, drain очередей, генерация, post, mic push;
  без аллокаций/блокировок/libm/wall-clock.
- **any-поток:** `as_set_profile`, `as_set_master_gain`, `as_set_muted`, `as_reset`,
  `as_get_stats`, `as_peek_telemetry`, `as_mic_read`; `as_set_drone_desc` — двойной буфер.

## 5. Тесты

- `tests/unit/test_audio_synth.c` (`audio_synth_unit`, **290 checks**) — контракт/инфраструктура
  T-254; обновлены только ожидания таймингов стартовой мелодии Bluejay (§6.1).
- `tests/unit/test_audio_layers.c` (`audio_layers_unit`, **285 checks**):
  - FFT-пики BPF для B=2/3/4/6 при 30 000 об/мин (1000/1500/2000/3000 Гц, ±1 %; измерено
    999.76/1500.00/2000.24/3000.00 Гц), отношения 2-й гармоники (B2 0.117, B3 0.205, B4 0.306,
    B6 0.136 — спад >4);
  - BLDC/ESC: `f_e/2f_e/6f_e/84f_m/f_esc` при 12 000 об/мин (1400/2800/8400/16800/400 Гц, ±1 %);
    отсутствие компонент >0.45·Fs (энергия выше 21.6 кГц / max bin ≈ 2.5e-12); Low отключает
    6f_e=14 кГц (Medium/Low отношение >100);
  - широкополосный шум: разностный сигнал `noise_on − noise_off` — 96.0 % энергии в 150–3200 Гц,
    0.9 % выше 4 кГц; RMS шумового слоя ≈0.0109 при тональном 0.0437 (≈25 %);
  - влияния B (B4 шумнее B2), `prop_pitch_m`, `prop_dia_m`, нагрузки `ibat_a` (fallback),
    профилей (гармоники 1500/2500 Гц и хеши Low/Medium/High различаются), `as_set_profile` на
    границе блока;
  - события: Bluejay старт (100 мс pre, 7 нот ±1.5 %, пауза 211 мс, хвост, конец цикла),
    BLHeli_S старт (f1/f2/f3, 3×f1, 3×f4 ±1.5 %, пауза 350/200 мс, хвост), data-driven
    `melody[128]` (нота ≈720.4 Гц), ARM/DISARM/BEACON, авто-маяк по `beacon_delay_s=0.2`,
    `beacon_enable=0`/`startup_beep_enable=0`, `beep_strength` ×2, strength события 0.4/1.0,
    FC buzzer 2000 Гц/100 мс, `AS_FLAG_DISABLE_BEEP`;
  - удар: затухание, пик моды 118 Гц (m² modes_on=2.9e3 vs modes_off=121), surface 2 без мод
    (m²=13.5); касание: RMS растёт со скоростью (v15=0.0624 vs v0=0.0242), contact=0 затухает,
    свежий простой — точная тишина; респавн fade-in (первый сэмпл −0.0013, max delta 0.036);
  - детерминизм: скрипт 50 блоков stereo (телеметрия, удары, beeper, ARM/STARTUP/DISARM/BEACON/
    RESPAWN, смена профиля/громкости) — одинаковый FNV-хеш и побайтовое равенство после
    `as_reset` и после повторного `as_init`;
  - плавность: FC buzzer и ARM — max delta 0.081/0.033 (порог 0.25); смена master_gain
    (0.8→0.1) max delta 0.053 vs 0.090; переключение профиля max delta 0.090; master 0.25/0.5
    peak ratio 2.000; mute → точный 0; `max_voices=2` ограничивает active_voices; 4 ротора
    активны при default;
  - профильный bench: Low ≈13.3 мкс/блок (0.25 %), Medium ≈35.0 мкс/блок (0.66 %), High
    ≈43.3 мкс/блок (0.81 %) бюджета 5.33 мс (600×256 stereo).

## 6. Отклонения / решения / открытые вопросы

1. **Тайминги в `test_audio_synth.c`:** T-254 ожидал placeholder-старт (один тон ≤155 мс);
   T-256 по требованию играет полную мелодию Bluejay (100 мс pre + 1.041 с + 150 мс post ≈
   1.291 с), поэтому в тесте минимально обновлены 4 строки (20/240 блоков вместо 28, проверка
   активного голоса в первой ноте). Это единственное изменение вне заявленной зоны T-256
   (тест-файл), необходимое для зелёного `audio_synth_unit` без изменения контракта.
2. **`esc_gain`:** в заголовке `esc_gain` описан как амплитуда тона PWM-алиасинга (default
   0.05); в отчёте формула записана как `0.05·esc_gain·...`. В реализации используется
   `esc_gain·w_pwm·cmd²` (то есть 0.05 = амплитуда), иначе тон был бы −26 дБ и плохо
   наблюдался в спектре. При калибровке T-260 можно уточнить коэффициент.
3. **Амплитуда широкополосного шума:** множитель `AS_BB_COEFF=0.30` (в отчёте 0.13 при
   неопределённом `tone_gain`); выбрано по соотношению шум/тон (~25 % RMS на висении) и
   проверено спектральным тестом. Подлежит калибровке прослушиванием/записями T-260.
4. **Моды рамы:** импульс удара нормируется на `b0` биквада на блоке (целевая начальная
   амплитуда отклика), иначе при Q=12–18 и 118 Гц импульс был бы неслышим; микс мод 0.6.
5. **Масштаб предфильтра:** для выполнения полосы 0.15–3.2 кГц LP аэро-шума и prop-wash —
   4-полюсные (1-полюсный давал ~30 % энергии выше 4 кГц).
6. **Авто-маяк:** `beacon_delay_s` реализован как счётчик сэмплов после DISARM (детерминированно,
   без wall-clock), повтор каждые 3 с до ARM; явный `AS_EVENT_BEACON` срабатывает сразу.
7. **Low-профиль:** 1 общий моно-шум, 2 BPF-гармоники, `f_e`/`f_esc` (всё >10 кГц off), 3 моды,
   без свиста/prop-wash/порывов; 4 ESC в событиях сохранены (требование T-256), но гармоник 4.
8. **AM32:** детальные последовательности AM32 не исследованы — placeholder (startup 700 Гц/
   100 мс, ARM 700/80, DISARM 600/80, beacon 1000/150). Bluejay-мелодия по умолчанию —
   встроенный блоб; пользовательские мелодии — data-driven из `melody[128]`.
9. **`as_core.c`:** не менялся (интеграция T-256 не потребовала правок: профиль/дескриптор
   применяются на границе блока до drain событий и `voice_update_block`).
10. **Check-скрипты:** `check_flags.py`/`check_symbols.py` по-прежнему не включают `src/audio`
    в списки аудируемых путей (T-254); сборка идёт через `mt_add_deterministic_module`
    (strict-FP), отсутствие libm/malloc подтверждается ручным `llvm-nm` (см. §7).
11. **Звук Bluejay/мелодия:** юридическая проверка мелодии по умолчанию/производных GPL-
    констант остаётся риском T-260 (RTTTL-строка из esc-configurator; в коде — собственный
    синтез по таблице частот/длительностей).

## 7. Проверки T-256 (фактические)

- **Сборка `windows-clangcl`** (clang-cl 23.1.3, Release, clang-cl и C, и C++): полная сборка
  660 шагов PASS; `test_audio_synth` — **290 checks OK**, `test_audio_layers` — **285 checks OK**.
- **CTest Windows выборочно** (`-R "audio_synth_unit|audio_layers_unit|headers_compile|
  api_version"`): **4/4 PASS** (0.37 с; `audio_synth_unit` 0.10 с, `audio_layers_unit` 0.25 с).
- **Полный быстрый CTest Windows** (`ctest --test-dir build/windows-clangcl -LE slow -j 4`):
  **101/101 PASS** (176.35 с).
- **WASM (Emscripten 7.0.5)**: `test_audio_layers.js`, `test_audio_synth.js`, `test_headers.js`,
  `test_api_version.js` собраны; ctest `-R "audio_synth_unit|audio_layers_unit|headers_compile|
  api_version"` — **4/4 PASS** (0.62 с; `audio_synth_unit` 0.14 с, `audio_layers_unit` 0.37 с).
- **`check_deps.py --root . --modules modules.json`**: OK (13 модулей, граф ацикличен;
  предупреждение о `platform_fs` — путь отсутствует, как и в T-254).
- **`check_flags.py`**: desktop `build/windows-clangcl/compile_commands.json` — OK (144
  детерминированных файла, clang-cl); WASM `build/wasm-release/compile_commands.json --wasm` —
  OK (143 файла, emcc).
- **`check_symbols.py --build-dir build/windows-clangcl --platform windows`**: OK (10 библиотек,
  154370 инструкций); `src/audio` пока не входит в `DET_MODULES` скрипта (как в T-254).
- **Ручной `llvm-nm -u audio_synth.lib`**: внешние символы только `mt_cos`, `mt_sin`, `mt_exp`,
  `mt_sqrt`, `memset`, `memcpy`, CRT (`_fltused`, `__security_cookie`,
  `__security_check_cookie`, `__chkstk`) и внутренние `as__*`/`as__g` — без malloc/libm(maple)/
  времени/random/потоков.
- **`check_mojibake.py --root .`**: OK (981 файл, бинарных пропущено 175).
- **`git diff --check`**: чисто (только штатные LF→CRLF-предупреждения git).
- **`BENCH`**: `test_audio_layers` — Low 13.33 мкс/блок (0.25 %), Medium 35.00 мкс/блок (0.66 %),
  High 43.33 мкс/блок (0.81 %) бюджета 5.33 мс (600×256 stereo); `test_audio_synth` —
  29.50 мкс/блок (0.55 %). Полный бюджетный замер (`cpu_load`/`max_block_us`) — после T-257/258.

## 8. Следующий шаг

1. Ревью и приёмка T-256 оркестратором; CI на `main` после слияния волны.
2. T-257 — постобработка в `as_post.c` (HPF 25 Гц, EQ, tanh-сатурация, linked-компрессор,
   отдельная шина событий/ударов, sidechain Medium/High, профильные варианты, THD/peak/CPU).
3. T-258/T-259 — интеграция desktop (SDL3 Audio) и web (WebAudio/AudioWorklet), проводка
   телеметрии/событий/пресетных `prop_pitch_m`/`beep_firmware`/`melody`, стартовые писки.
4. T-260 — калибровка по записям реального ESC/стенда, A/B-баланс, приёмка; при остаточном
   питч-сдвиге — явный коэффициент (не молча).

---

# handoff: audio_synth — T-261 (слои/суперпила, per-layer oversampling, disarm-шум, писки v1.2 и PCM прошивки)

**Дата:** 2027-01-01. **Задача:** T-261 (ADR-049, пункты PO 1/3/5 + per-layer oversampling).
**Ветка:** `task/T-261-audio-layers` (worktree `C:\Temp\fpv-wt-T-261-audio-layers`, база `main`
`9e75831`). **Зона:** `include/mt_api/audio_synth.h`, `src/audio/**`,
`tests/unit/test_audio_synth.c`, `tests/unit/test_audio_layers.c`,
`tests/unit/test_audio_post.c`, `docs/handoff/audio.md`, `docs/handoff/audio_postfx.md`,
`docs/perf/audio.md`. Не менялись: app/web/ui-файлы (зона T-262), `research/`,
`docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, `docs/adr/ADR-049-*`, `MT_API_VERSION`.

## 1. Append-only API v1.2 (`include/mt_api/audio_synth.h`)

- `AS_API_VERSION 0x0110 -> 0x0120`; `MT_API_VERSION` не менялся.
- `as_drone_desc` 348 -> **356 байт**: в конец после `melody[128]` добавлены
  `float prop_gain` (offset 348; 0 => 1.0, диапазон 0..10 как у `motor_gain`) и
  `uint32_t beep_source` (offset 352; `AS_BEEP_SOURCE_SYNTH=0` дефолт,
  `AS_BEEP_SOURCE_FIRMWARE=1`; иное => `MT_ERR_INVALID`).
- Legacy `208` (v1) и `348` (v1.1) принимаются: новые поля получают дефолты
  `prop_gain=1.0`, `beep_source=SYNTH`; legacy 208 дополнительно заполняет поля v1.1
  дефолтами (Bluejay, strength 40, startup/beacon on, delay 600, melody=0).
- `AS_BEEP_PCM_RING_FRAMES 32768u` (моно 48 кГц, ~683 мс) и
  `uint32_t as_push_beep_pcm(const float* samples, uint32_t frames);` — SPSC-кольцо
  статической памяти (`pcm_buf[32768]` в `as_state`, +128 КБ BSS), без аллокаций и
  блокировок; значения санитизируются (NaN/±Inf => 0) и клампятся в `[-1, 1]`;
  возвращается число принятых фреймов, при переполнении новые фреймы теряются
  (принимается столько, сколько помещается).
- Поведение `beep_source`:
  - `SYNTH` (дефолт): встроенный синтез ESC-событий как раньше; кольцо PCM не
    воспроизводится (но `as_push_beep_pcm` принимает данные).
  - `FIRMWARE`: встроенные ESC-события не синтезируются, но состояние disarm/
    auto-beacon обновляется; принятый PCM подаётся в event-шину с gain
    `clamp(beep_strength/40, 0..2)` и с учётом `AS_FLAG_DISABLE_BEEP`; FC buzzer
    `as_trigger_beeper` остаётся встроенным при любом `beep_source`.
  - `as_init`/`as_reset`/`AS_EVENT_RESPAWN` очищают кольцо и состояние PCM
    детерминированно; `as_reset` применяет очистку на границе блока.
- `as_core.c`: `struct_size` 208/348/356, дефолты и валидация v1.2; `as_events.c`:
  `as_push_beep_pcm`, очистка кольца; `as_voice.c`: firmware-режим и PCM в event-шине
  (потребление 1 фрейма на 1 выходной фрейм 48 кГц).

### Как будущая прошивка моторов подаёт PCM

Прошивка/мост (sim или любой поток-производитель, **единственный производитель**)
формирует моно float32 PCM 48 кГц (startup/arm/disarm/beacon и т.п. — по своим
событиям), санитизирует значения и вызывает `as_push_beep_pcm(samples, frames)`.
В `as_drone_desc.beep_source` выставляется `AS_BEEP_SOURCE_FIRMWARE` (с обязательным
`struct_size=356`), после чего встроенные ESC-события синтаксически молчат, а
`as_render` (аудио-поток) сам забирает фреймы из SPSC-кольца и микширует их в
event-шину с gain `clamp(beep_strength/40, 0..2)`. При переполнении кольца
производитель получает меньшее число принятых фреймов и должен отбросить остаток
(новые фреймы теряются). `AS_FLAG_DISABLE_BEEP` глушит и PCM, и встроенные события/
бузер; FC buzzer (`as_trigger_beeper`) остаётся встроенным. Сброс/респавн/повторный
`as_init` очищают кольцо. Внутри `as_render` нет wall-clock/аллокаций: тайминг
генерации PCM — забота внешнего производителя.

## 2. Два слоя вращения и supersaw (PO п.1)

- **Моторный слой** (`motor_gain`): BLDC/ESC-партиалы `f_e`, `2f_e`, `3f_e`, `6f_e`,
  `84f_m`, `f_m`, ШИМ-алиас `f_esc` + gyro-модуляция. `prop_gain` его не масштабирует.
- **Пропеллерный слой** (`prop_gain`): BPF-гармоники `f_bp=B*f_m` (B-зависимые веса
  сохранены), умеренный band-limited supersaw-банк (3 голоса Low/Medium, 5 High;
  слегка расстроенные голоса вокруг `f_bp`, центральный доминирует; гармоники
  ограничены профилем K=2/4/6 через wavetable), широкополосный аэро-шум, whistle и
  prop-wash. `motor_gain` его не масштабирует.
- **Ветер/ambient** — отдельный слой `wind_gain_coeff`; ambient гейтится движением.
- Моды рамы возбуждаются prop-слоем, gyro и ударами; при `prop_gain=0` вклад роторного
  возбуждения отсутствует, удар/gyro независимы (проверено тестом).
- Дефолтный микс пропеллер-доминантный: RMS prop/motor = **4.17** на тесте разделения;
  cross-gain тест подтверждает независимость `motor_gain`/`prop_gain`.
- `prop_gain=0` в публичном API трактуется как дефолт 1.0 (как `motor_gain`, ADR-049);
  для «выключения» слоя приложение передаёт минимальный ненулевой gain (в тестах
  используется `1e-7`).

## 3. Per-layer oversampling (PO новое требование) — фактические факторы/оптимизации

- Профили: Low x2, Medium x4, High x8; `Auto` разрешается ядром (desktop Medium,
  WASM Low), факторы видны в `as__g.os_factor_cur` (тесты проверяют 2/4/8).
- **Пропеллерный слой** (BPF+supersaw) — OS x2/x4/x8, собственный anti-alias
  дециматор (4-й порядок Баттерворта, fc=20 кГц, 2 RBJ-биквада на канал, состояние в
  `as_decim_state`).
- **События/писки**, **удары/касание**, **моды рамы** — OS x2/x4/x8 с теми же
  дециматорами; событийный слой и его дециматор пропускаются, когда молчат.
- **Осознанные оптимизации стоимости (разрешены ADR-049, подавление алиасинга
  сохранено):**
  1. **Моторный слой** — чисто аддитивные синусы `<0.45*Fs` (алиасинга не создают
     математически); генерируется на базовой 48 кГц без дециматора (экономия CPU).
     Это отклонение от буквального «каждый слой на Fs*OSF»; фактические OS-факторы
     моторного слоя — 1 (base), при этом prop/event/impact/modal остаются x2/x4/x8.
  2. **Линейные шумовые под-слои prop-слоя** (аэро-шум, LOW-общий шум, whistle,
     prop-wash) и **ветер/ambient** — линейная фильтрация белого шума, алиасинга не
     создаёт; генерируются на 48 кГц (уровень PSD согласован). Это снижает стоимость
     x4/x8 без ухудшения спектра.
  3. Дециматор слоёв — 4-й порядок (2 биквада), fc=20 кГц (вместо 6-го порядка) для
     бюджета CPU; sweep-тест подтверждает подавление алиаса.
- **Нелинейная постобработка** (tanh-сатурация, компрессор/лимитер/мастер) — вся
  цепь на **x2 (96 кГц)** с polyphase FIR 48 taps (fc=21.5 кГц @96 кГц) и обратной
  децимацией; фактор x2 фиксирован для всех профилей (отклонение от x8 для High
  зафиксировано; обусловлено бюджетом CPU). Подробности и sweep — в
  `docs/handoff/audio_postfx.md` и `docs/perf/audio.md`.
- Детерминизм: только float32, целочисленные фазы, таблицы синусов/saw; коэффициенты
  на границе блока; 0 malloc/libm/wall-clock в `as_render`.

## 4. Белый шум / disarm / static-contact (PO п.3)

- `contact`/скрейп теперь гейтится движением (`airspeed` и `gyro_body`), а также
  `arm_gate`; статическое касание/стояние на земле (`contact=1`, airspeed=0, gyro=0)
  даёт точную тишину.
- `ambient` гейтится движением (airspeed); при стоянке/в disarm не шумит. Ветер уже
  масштабируется `airspeed^2`; аэро-шум/prop-wash зависят от rpm/cmd и гаснут.
- `arm_gate` (tau≈50 мс) плавно гасит моторный/пропеллерный/ветер/контакт после
  `AS_EVENT_DISARM`/`STARTUP`, даже если приходят stale-телеметрии; `AS_EVENT_ARM`/
  respawn возвращают звук; писки/beacon/FC buzzer и удары независимы.
- Регрессионные тесты: disarmed stationary `contact=1` + rpm/cmd/airspeed=0 => пик 0;
  disarm-переход затухает (`late=0.000000`); скрейп при движении слышен (RMS 0.067);
  `contact=0` — тишина.
- **T-262 (app/web-файлы не правились):** правка app-телеметрии для устранения шума
  **не требуется** — синтезатор сам гейтит static contact/ambient/wind; существующие
  `app_audio_output.c`/`app_web_audio.c` передают `contact`, `contact_flags`,
  `airspeed_m_s`, `gyro_body`, `wind_gain`, `ambient=0` корректно. T-262 должен:
  (а) провести настройки `motors`/`props` в `motor_gain`/`prop_gain` (для 0 % —
  минимальный ненулевой gain; fallback старого `rotors` на оба), 9 строк UI,
  `settings_audio.json`/`fuckpv.audio.v1` (`format_version 1`); (б) при включении
  firmware-режима выставлять `as_drone_desc.beep_source=AS_BEEP_SOURCE_FIRMWARE` и
  подключить производителя PCM через `as_push_beep_pcm` (desktop/web мост), не
  включая кольцо при SYNTH; (в) обновить app/web тесты и диагностику под v1.2
  (struct_size 356; `prop_gain`, `beep_source`), не меняя `MT_API_VERSION`.

## 5. Писки (PO п.4)

- Встроенный синтез событий: 12 гармоник (`AS_MAX_EV_HARM=12`, профили Low 6 /
  Medium 9 / High 12), спад `1/k^0.7` (HNORM 0.23077) вместо `1/k`; партиалы
  `<0.45*Fs` (базового 48 кГц) пропускаются; частоты/тайминги BLHeli_S/Bluejay
  сохранены (существующие FFT/time тесты ±1.5 % проходят); кликов/перегрузки нет
  (max delta buzzer 0.109, peak 0.159).
- Тест ВЧ: `HF/fund` (2–10 кГц / 1 кГц) = **0.919** (порог >0.75; прежний спектр ~0.49);
  энергия >0.45·Fs = 5.4e-15; высокий бипер 6000 Гц и удар не дают алиасных пиков.

## 6. Проверки T-261 (фактические)

- `test_audio_synth`: 352 checks PASS (Windows и WASM); `test_audio_layers`: 383 checks
  PASS; `test_audio_post`: 267 checks PASS. `headers_compile`/`api_version_contract` — PASS.
- `git diff --check` чисто; `check_mojibake` OK; `check_flags` windows/wasm OK (144/143
  файла); ручной `llvm-nm -u audio_synth.lib`: только `mt_sin/mt_cos/mt_exp/mt_sincos/
  mt_sqrt`, `memcpy/memset/memmove`, `_fltused`/security/`__chkstk`, внутренние `as__*`;
  без libm/malloc/time/random/потоков.
- Bench: `docs/perf/audio.md` (Windows Medium 3.5–3.9 % бюджета блока < 4.5 %;
  WASM Low 2.53 % < 6 %; High x8 5.81 % desktop / 7.60 % WASM зафиксировано).
- Alias sweep (prop-слой, RPM 27000..31000): x1=1.09e-09, OS=5.38e-16 (подавление
  >60 дБ); postfx sweep (тона 11–17 кГц): x1=6.29e-06, x2=2.97e-13 (~73 дБ).
- Следующий шаг: ревью/приёмка T-261; затем T-262 (UI/app/web/settings/PCM-мост),
  финальный CI на `main` после слияния волны.

## 7. T-262: UI/настройки/проводка T-261 API v1.2 (ветка `task/T-262-audio-layers`)

**Дата:** 2027-01-01. **База:** `main` `a5b3fb8` (T-261/ADR-049). **Ядро `src/audio/**` и
`include/mt_api/audio_synth.h` не менялись** — T-262 только проводит настройки, UI и
диагностику к готовому API v1.2; багов ядра при проводке не выявлено.

### 7.1 Настройки и UI (9 строк вместо 8)
- `ui_audio_settings`: `enabled`, `master`, `motors`, `props`, `wind`, `beeps`,
  `beep_profile`, `quality`, `mute_unfocused` (вместо `rotors` — два поля).
  Дефолты: master 70, **motors 70**, **props 100**, wind 60, beeps 80, Bluejay, Auto,
  mute_unfocused 1; шаг 5 %, клампы 0..100, enum-циклы как раньше.
- `ui_audio.c`: defaults/clamp/step/row_title_key/tip/row_get на 9 строк;
  `ui_text.c`: ключи `audio.motors`/`audio.props` (+tips) RU/EN, обновлены
  `set.audio_tip`/`audio.quality_tip` (OSF x2/x4/x8); `ui_draw_screens2.c`: подэкран
  показывает все 9 строк (`UI_AUDIO_VISIBLE_ROWS=9`, при уменьшении окна — скролл);
  `ui_keys/ui_input/ui_calib` работают через `UI_AUDIO_ROW_COUNT`/`FIELD_COUNT=9` без
  жёстких 8. Сценарий `audio-settings` в `mt_app.c` обновлён: master 75, **motors 65**,
  **props 95**, wind 65, beeps 75, BLHeli_S, quality Low, mute OFF.
- `settings_audio.json` / `fuckpv.audio.v1` (`format_version 1`): пишутся `motors` и
  `props`; старый `rotors` — fallback для обоих (если новых ключей нет; при наличии только
  одного нового второй берёт `rotors`/дефолт). `app_audio_get`/все использования обновлены.

### 7.2 Desktop (`app_audio_output`, `mt_app`)
- `motors -> as_drone_desc.motor_gain`, `props -> as_drone_desc.prop_gain` (0 % → `1e-4`,
  т.к. 0 в API = дефолт 1.0), `beep_source = AS_BEEP_SOURCE_SYNTH`,
  `struct_size = sizeof(as_drone_desc)` (356). `wind/beeps/beep_profile/master/quality/
  enabled/mute_unfocused` маппятся как раньше, с двумя исправлениями:
  - `beeps=0` (и `beep_profile=Off`) теперь дают `beep_firmware=NONE` — 0 % глушит и
    startup/arm/disarm/beacon, и FC-бипер (раньше ARM/DISARM оставались слышны на
    минимальной strength); `beep_profile=Off` уже давал NONE.
  - Смена `quality` на лету вызывает `as_set_profile`; ядро на границе блока применяет
    `profile_cur` и пересчитывает per-layer OSF (Low x2 / Medium x4 / High x8; Auto на
    desktop → Medium x4). Проверено `test_app_audio_output` через `as__g.profile_cur`/
    `as__g.os_factor_cur` после `as_render`.
- Логи/сводка: `AUDIO_CHANGE`/`AUDIO_APPLY` с `motors`/`props`/`motor_gain`/`prop_gain`,
  `AUDIO_DESC` с `beep_source` и `prop_gain`; `mt_app: OK` — `audio_motors`/`audio_props`
  вместо `audio_rotors`.
- Тесты: `test_ui_layer` (9 строк, значения/подсказки/отключение rows 1..8),
  `test_app_audio` (defaults/clamp/step/JSON/миграция `rotors`/fallback),
  `test_app_audio_output` (маппинг, 0 %, раздельность motors/props, достижение ядра,
  `beep_source`/struct_size 356, OSF x2/x4/x8/Auto, `beeps=0`), `test_mt_app.py`
  (UI-сценарий на 9 строк, reload, legacy `rotors` → `motors=props=85`, новые ключи +
  `quality=High` → `profile=2`/`block_frames=256`/`master_gain=0.50`, `beeps=0` → NONE).

### 7.3 Web (`app_web_audio`, `mt_web_runtime`, JS)
- `app_web_audio_build_desc`: `motors -> motor_gain`, `props -> prop_gain` (0 % → `1e-4`),
  `beep_source=SYNTH`, `struct_size=356`; diag: `prop_gain_permille`, `beep_source`.
- `mt_web_audio_info` расширен до **384 Б / 64 слов** (`last_error` на смещении 256):
  `rotors_pct` заменён на `motors_pct`(17) и `props_pct`(18); добавлены
  `desc_prop_gain_permille`(59), `desc_beep_source`(62), `os_factor`(63, из
  `as__g.os_factor_cur` через `audio_internal.h`); `mt_web_audio.js` обновлён
  (`INFO_WORDS=64`, `INFO_BYTES=384`, индексы), `mt_web_app.js` показывает
  моторы/пропеллеры и xN в статусе звука.
- Web-путь настроек: UI-события подэкрана «Звук» (`0x1600+field` для 9 полей и `0x1621`)
  → `rt_audio_ui_sync` → `rt_audio_sync_from_settings`/`rt_audio_apply_desc`/
  `rt_audio_refresh_gate` → `as_set_master_gain`/`as_set_profile`/`as_set_drone_desc`/
  `as_set_muted`; сохранение в `fuckpv.audio.v1`. Смена `quality` с изменением resolved
  профиля/блока переинициализирует синтезатор (`as_init` с новым profile/block), смена
  только target — через `as_set_profile`; в обоих случаях OSF обновляется (Low x2,
  Medium x4, High x8; Auto WASM → Low x2). Исправлено: `rt_audio_trigger_beeper` теперь
  не вызывает `as_trigger_beeper` при `beeps=0`/`beep_profile=Off` (паритет с desktop).
- `fuckpv.audio.v1`: формат версии 1 с `motors`/`props`; старый `rotors` мигрирует в оба
  при чтении (проверено `test_web_runtime` и e2e reload).
- Тесты: `test_web_audio` (`test_info_contract` 384/64 и смещения, `test_quality_profile_osf`
  — профиль/OSF 2/4/8/Auto в ядре, desc v1.2, 0 %/раздельность/`beeps=0`, diag),
  `test_web_runtime` (defaults, roundtrip motors/props, миграция `rotors`),
  `web_audio_test.js` (INFO 384/64, чтение motors/props/os_factor, error@256),
  `web_runtime_test.js` (статус-строка `motors_pct`/`props_pct`/`os_factor`),
  `tests/e2e/web_audio_e2e.js` (новые индексы/384 Б, дефолты motors 70/props 100/OS x2,
  reload motors 85/props 70/Medium x4, legacy `rotors`+High → 65/65 x8, saved JSON без
  `rotors`).

### 7.4 Будущий FIRMWARE-путь писков (как app/web вызовут `as_push_beep_pcm`)
Сейчас app и web выставляют `beep_source=AS_BEEP_SOURCE_SYNTH` (встроенный синтез T-261);
API v1.2 и `test_web_audio`/`test_audio_synth` уже проверяют приём/release PCM. При
будущем переходе на писки прошивки моторов:
1. Поставщик PCM (sim/прошивка-мост или отдельный поток-производитель, **единственный**)
   формирует моно float32 48 кГц (`startup/arm/disarm/beacon`), санитизирует значения и
   вызывает `as_push_beep_pcm(samples, frames)`; при переполнении кольца (32768 фреймов ≈
   683 мс) отбрасывает непринятый остаток.
2. App (`app_audio_output`/`mt_app`) или web (`mt_web_runtime`/JS-мост) при получении
   образов/событий от прошивки кладёт их в это кольцо и в дескрипторе выставляет
   `beep_source=AS_BEEP_SOURCE_FIRMWARE` (`struct_size=356` сохраняется). Встроенные
   ESC-писки при этом автоматически молчат; FC-бипер `as_trigger_beeper` остаётся
   встроенным. `as_reset`/`as_init` очищают кольцо; `AS_FLAG_DISABLE_BEEP` глушит PCM.
3. Текущий код готов к этому без правок контракта: `beep_source` уже в `as_drone_desc`,
   `beep_source`/`beep_strength` прокинуты в диагностику; при SYNTH кольцо не
   воспроизводится, поэтому безопасно оставить его пустым до включения FIRMWARE.
4. `src/app/*` и `web/mt_web_runtime.c` не должны вызывать `as_push_beep_pcm` из
   аудио-потока рендера; только main/sim-поток-производитель (при необходимости — по
   накоплению событий/буферов прошивки), чтобы сохранить SPSC-контракт.

### 7.5 Фактические проверки T-262 (2027-01-01)

- Windows `windows-clangcl`: полная сборка PASS; `ctest --test-dir build/windows-clangcl
  --output-on-failure -LE slow -j 4` — **105/105 PASS** (270.37 s), в т.ч.
  `ui_layer_unit` OK (2984 checks), `app_audio_unit` OK (62 checks),
  `app_audio_output_unit` OK (198 checks), `web_audio_unit` PASS (80 checks),
  `web_runtime_unit` PASS (186 checks), `web_audio_js_test` PASS (46 checks),
  `web_runtime_js_test` PASS (194 checks), `mt_app_smoke` PASS, `mt_app_e2e` PASS
  (1130 проверок, 129.13 s), `audio_synth_unit`/`audio_layers_unit`/`audio_post_unit` PASS.
- WASM `wasm-release`: сборка `mt_web`/`mt_web_bundle`/тестов PASS; бандл 49 файлов
  30 627 943 Б (29.21 MiB); `ctest --test-dir build/wasm-release -LE slow -j 4` —
  **87/87 PASS** (107.79 s); `node build/wasm-release/test_web_audio.js` PASS checks=80,
  `test_web_runtime.js` PASS checks=186.
- Браузерный e2e `web_audio_e2e.js` (Chrome headless) — **PASS 24/24** (включая новые
  motors/props/OSF 2/4/8, legacy `rotors` миграцию и отсутствие `rotors` в saved JSON).
- Гейты: `check_flags` windows OK (144 файла), wasm OK (143 файла); `check_mojibake` OK
  (1002 файла, 175 бинарных); `check_deps` OK (13 модулей); `check_symbols` windows OK
  (10 библиотек, 154370 инструкций); `check_symbols` wasm — PENDING (нет `wasm-objdump`);
  `git diff --check` чисто.
- Отклонение: `check_symbols --platform wasm` без `wasm-objdump` проверяет только
  наличие/экспорт библиотек (0 инструкций); как и в T-261/T-259 — PENDING на среде с
  `wasm-objdump`. Ядро `src/audio/**`/`include/mt_api/audio_synth.h` не правилось;
  выявленных багов ядра при проводке нет. Новые ключи `motors`/`props` и миграция
  `rotors` работают в desktop `settings_audio.json` и web `fuckpv.audio.v1`
  (`format_version 1`).

## 8. T-263: применение настроек звука на лету (fix ABA parity desc)

**Причина (подтверждена репро-тестом до фикса):** в `src/audio/as_core.c`
`as_set_drone_desc()` писал дескриптор в `desc_buf[1-(req&1)]` и переключал
`desc_requested` 0/1 (parity), а `as_render`/`as__update_controls` применял его только
при `req != desc_applied`. При остановленном/приглушённом в меню выводе несколько
изменений настроек подряд (несколько шагов слайдера/полей, несколько вызовов
`aao_rebuild_desc`/`as_set_drone_desc`) давали чётное число переключений — `desc_requested`
снова совпадал с `desc_applied`, последний desc терялся; при новом полёте/`set_preset`
очередной вызов desc-сета применял накопленное. В web-пути дополнительно
`mt_web_rt_audio_sync()` вызывал `rt_audio_sync_from_settings(1)` (который уже применяет
desc) и затем второй `rt_audio_apply_desc()` — двойной desc-сет при старом parity
обнулял применение.

**Исправление:**
- `src/audio/audio_internal.h`, `src/audio/as_core.c`: вместо двойного буфера с parity —
  seqlock-публикация дескриптора с 64-битной монотонной генерацией `desc_seq` (нечётный
  во время записи `desc_buf`, чётный после публикации); `desc_applied` хранит последний
  применённый чётный seq. `as__update_controls` читает консистентный снимок с ретраями
  (до 4 попыток) без блокировок/аллокаций и применяет его на границе блока при
  `seq != desc_applied`; любые серии обновлений без рендера сохраняют последний desc.
  `include/mt_api/audio_synth.h` не менялся.
- `src/app/mt_web_runtime.c`: удалён дублирующий `rt_audio_apply_desc()` в
  `mt_web_rt_audio_sync()`.
- Desktop-путь (`app_audio_output_apply_settings`: master/profile/desc; mute/пауза через
  `update_state`) и web-путь (`rt_audio_sync_from_settings`: master/profile/desc,
  переинициализация при смене quality) проверены для всех 9 настроек
  (`enabled`, `master`, `motors`, `props`, `wind`, `beeps`, `beep_profile`, `quality`,
  `mute_unfocused`); `as_reset`/`set_preset` не теряют отложенный desc.

**Тесты:**
- `tests/unit/test_audio_synth.c`, `test_desc_latest_update`: одиночный apply, серии
  2/4/16/101 обновлений (включая чётные), A→B→A, повторный рендер стабилен. До фикса —
  **6 FAIL / 499 checks**, после — **OK (499 checks)**.
- `tests/unit/test_app_audio_output.c`, `test_live_settings_paused_menu`: 3 изменения
  подряд при menu/muted без рендера (меняются все 9 полей), затем `mark_flight_start`
  (`as_reset`) + resume → первый рендер применяет последние master/profile/desc/beep;
  отдельно `set_preset` в паузе + серия настроек; `mute_unfocused` live. **OK (223 checks)**.
- `tests/unit/test_web_audio.c`, `test_live_settings_core`: 3 обновления при
  `as_set_muted(1)` без рендера → unmute/render применяет последние desc/master/profile;
  quality HIGH через переинициализацию. **PASS checks=108**.

**Фактические проверки T-263:**
- Windows `windows-clangcl`: полная сборка PASS; целевые ctest **8/8 PASS**:
  `headers_compile`, `audio_synth_unit`, `audio_layers_unit`, `audio_post_unit`,
  `app_audio_unit`, `app_audio_output_unit`, `web_runtime_unit`, `web_audio_unit`.
- WASM `wasm-release`: сборка затронутых целей PASS; бандл 49 файлов, 30 627 950 Б;
  целевые ctest **8/8 PASS**; `test_web_audio.js` PASS checks=108,
  `test_app_audio_output.js` OK (223 checks).
- `check_mojibake.py --root .` OK (1002 файла, 175 бинарных); `git diff --check` чисто;
  `check_flags` windows OK (144 файла), wasm OK (143 файла).

## 9. TODO (T-263, выполнено)

- **T-263 (выполнено, см. §10):** Моторы и пропеллеры слишком басят: добавить HPF
  (ослабить/срезать низы) или изменение громкости в зависимости от оборотов — при низких
  оборотах должно быть совсем тихо; проверить в калибровке/прослушивании T-260.

## 10. T-263: HPF баса и RPM-громкость моторов/пропеллеров (мини-ресерч §15)

**Дата:** 2027-01-02. **Ветка:** `task/T-263-bass-hpf-rpm` (worktree
`C:\Temp\fpv-wt-T-263-bass-hpf-rpm`, база `main` `1f26e16`). **Зона:** `src/audio/as_post.c`,
`src/audio/as_post_internal.h`, `src/audio/as_voice.c`, `src/audio/audio_internal.h`,
`tests/unit/test_audio_{layers,post,synth}.c`, `docs/handoff/audio*.md`,
`docs/perf/audio.md`. Публичный `include/mt_api/audio_synth.h` не менялся.

**1) HPF на шине роторов (до low shelf/сатурации/компрессора):**
- `as_post_profile_params`/`as_post_state` получили внутренние `hpf_hz`/`c_hpf_hz`:
  **Low 120 Гц, Medium 180 Гц, High 210 Гц** (RBJ high-pass 2-го порядка, Q = 0.7071,
  12 дБ/окт) на `fs_post` (96 кГц, как весь postfx). Частота сглаживается 15 мс на
  границе блока, кэш коэффициентов пересчитывается при изменении `hpf_hz`/полок;
  `coef_transition` интерполирует коэффициенты внутри блока (anti-zipper).
- `low_shelf_db` в Medium/High снят: **+2 дБ → 0 дБ** (identity-полка, Low уже 0 дБ);
  peak +1.5 дБ @1.2 кГц и high shelf −3 дБ @6 кГц (Low −2 дБ) сохранены.
- Фильтры применяются только к `rotor_l/r` до сатурации/компрессора; шины event/impact
  примешиваются после компрессора и HPF/EQ не проходят. `AS_FLAG_DISABLE_POSTFX`,
  DC-block, лимитер, компрессор и профили не ломались (обновлены ожидания
  `test_audio_post`/`test_profiles_low_medium_high`; 282 checks PASS).
- **Доводка после ревью §15.4 (фактическая диагностика):** мода 118 Гц практически не
  влияет на полосу 20–150 Гц (`DISABLE_MODAL` меняет 7H 271→274, 5M 155→169);
  5"/Medium 20–120 Гц доминируется аэро-шумом пропеллера (prop-only 43.3 из 41.9;
  с `DISABLE_NOISE` 0.005), 7"/High 20–150 Гц — High-моторной партиалой `f_m`
  121.75 Гц (motor-only 247 из 271). Поэтому: (1) HPF профилей поднят до Medium 180 /
  High 210 Гц; (2) impact-возбуждение мод (`mode_imp`) вынесено в отдельные состояния
  `mode_imp_z1/z2` и суммируется в impact-шину (не проходит rotor HPF/EQ), тогда как
  роторное возбуждение мод (`p_bus`+`bus_sq_lp`+`gyro`) остаётся в rotor-шине.
  Impact thump 70–115 Гц, писки, события, ветер RPM-гейтом не гейтятся; impact-моды
  теперь bypass-ят rotor HPF/EQ.

**2) RPM-гейт громкости (per-rotor):**
- `as_rotor.rpm_gate`: `t = clamp((abs(rpm_i) − 3000)/3500, 0, 1)`,
  `g = t²(3−2t)`; 0 при ≤3000 об/мин, 1 при ≥6500 (4000→0.198, 5000→0.606,
  5500→0.802, 6000→0.945). Сглаживание на блоке: attack τ=40 мс, release τ=120 мс;
  `AS_FLAG_NO_SMOOTHING` — мгновенно. 4 мотора независимы; stale/0 телеметрия
  отпускает гейт в 0 с release (проверено zero/stale).
- Гейт умножает только motor+prop слои: BLDC/ESC-партиалы, BPF/supersaw, аэро-шум,
  whistle (средний gate активных роторов) и prop-wash (cmd-взвешенный gate). Ветер,
  события/писки, касание/удары и gyro-моды не гейтятся; на высоких оборотах (висение
  5" 10735 / 7" 7305, полный газ) `g=1`, ослабления нет.

**3) Итоговые метрики против базы `main` до T-263 (Windows, 65536 кадров, FFT Hann):**
| Сценарий | 20–150 Гц | 20–120 Гц | 250–1000 Гц | 1–4 кГц | BPF | high-RPM RMS |
|---|---|---|---|---|---|---|
| 5" висение Medium (10735, gas 0.38) | **−9.07 дБ** | **−12.85 дБ** | +0.07 дБ | +0.10 дБ | +0.07 дБ / freq 536.865 Гц | — |
| 7" висение High (7305, gas 0.35) | **−10.28 дБ** | **−12.75 дБ** | −0.08 дБ | +0.09 дБ | −0.39 дБ / freq 365.479 Гц | — |
| 5" полный газ Medium (28050) | — | — | — | +0.05 дБ | +0.09 дБ / freq 1402.588 Гц | −0.13 дБ |
| 7" полный газ High (14000) | — | — | — | +0.15 дБ | +0.14 дБ / freq 700.195 Гц | −0.05 дБ |

- **Критерии §15.4/§15.5 выполнены:** Medium 20–150 ≥6 дБ (факт −9.07), High
  20–150 ≥10 дБ (−10.28), Medium/High 20–120 ≥12 дБ (−12.85/−12.75); 250–1000 Гц
  ±1.5 дБ; 1–4 кГц ±1 дБ; BPF ±0.5 %/±0.5 дБ (freq не изменился); high-RPM RMS
  ±0.5 дБ. Impact thump 70–115 Гц, event/impact и писки не фильтруются новым HPF;
  impact-возбуждение мод теперь в impact-шине.
- Event/impact при нулевой роторной шине Low/Medium дают байт-идентичный выход
  (HPF/EQ не применены), тона 1 кГц/90 Гц не ослаблены.

**4) Тесты и проверки:**
- Добавлены `test_t263_bass_hpf` (профильные HPF, band-метрики против baseline,
  BPF/частоты, high-RPM, event/impact без фильтра) и `test_t263_low_rpm_gate`
  (кривая 3000..6500, тишина ≤3000 `<1e-5`, high→low release, zero/stale, attack/release
  τ, `NO_SMOOTHING`, независимость 4 моторов, события/удары/ветер при 0 об/мин) в
  `tests/unit/test_audio_layers.c`.
- Обновлены существующие тесты: `test_broadband_and_profiles` (`rpm=600` → 10000,
  пороги RMS 1.01→1.0005 и 1.04→1.02 с комментарием факта), `test_audio_post`
  (HPF 120/180/210, low shelf 0, профильная АЧХ −4.8 дБ на 120 Гц, проверки design),
  `test_audio_synth` timeout-окно 100→120 блоков (release τ=120 мс).
- Windows `windows-clangcl`: полная сборка PASS; `ctest -R "audio|headers_compile|api_version"`
  **9/9 PASS**; `test_audio_synth` OK (499 checks), `test_audio_layers` OK (496 checks),
  `test_audio_post` OK (282 checks).
- WASM `wasm-release`: сборка затронутых целей PASS; бандл 50 файлов, 30 638 254 Б (29.22 MiB);
  `ctest` по audio/header/api **9/9 PASS**; `test_audio_synth` 499, `test_audio_layers`
  496, `test_audio_post` 282 checks (Node).
- Bench (последний прогон, виртуализированная среда — разброс): Windows `audio_synth`
  209.50 мкс/блок (3.93 %), `audio_layers` Low/Medium/High 103.33/193.33/335.00
  мкс/блок (1.94/3.63/6.28 %), `audio_post` 52.50/90.00/83.00 мкс/блок
  (0.98/1.69/1.56 %). WASM `audio_synth` 172.50 мкс (3.23 %), `audio_layers`
  152.04/273.14/439.20 мкс (2.85/5.12/8.24 %), `audio_post` 67.07/92.17/91.63 мкс
  (1.26/1.73/1.72 %). Детали — `docs/perf/audio.md`.
- `check_flags` windows OK (144 файла), wasm OK (143); `check_mojibake` OK (1002 файла,
  175 бинарных); `git diff --check` чисто; `llvm-nm -u audio_synth.lib` — только `mt_*`,
  `memcpy/memmove/memset`, CRT/security/`__chkstk`, внутренние `as__*`; libm/malloc/time/
  random/потоков нет.
- Осталось: ручное прослушивание/калибровка T-260 (при необходимости скорректировать
  HPF/пороги по §15.6); полный `ctest -LE slow` и CI на `main` после слияния волны.

## 11. T-264: слышимый armed idle на 5 исходных пресетах (2027-01-02; tinywhoop 75 мм — T-007-frames-fix, не входил)

**Ветка:** `task/T-264-audio-idle` (worktree `C:\Temp\fpv-wt-T-264-audio-idle`, база `main` `9c50922`).
**Зона:** `src/audio/as_voice.c`, `src/app/app_audio_output.c`, `tests/unit/test_audio_layers.c`,
`tests/unit/test_app_audio_output.c`, этот файл, `audio_postfx.md`, `docs/perf/audio.md`.
`include/mt_api/audio_synth.h`, UI/настройки, события/удары/ветер, HPF-коэффициенты T-263 не менялись.

**Диагностика (BF SITL, throttle=1000, AUX1 ARM, 8 кГц, 2 с idle после калибровки):** все 5 исходных пресетов
(3", 5F, 5R, 7LR, 7R; 6-й пресет — tinywhoop 75 мм — добавлен T-007-frames-fix позже и в замер T-264 не входил)
армятся с `dshot=143`, `motor_cmd_applied≈0.05284`; реальные механические обороты и BPF (3·rpm/60):

| Пресет | idle RPM | BPF, Гц | HPF@BPF (Medium 180), дБ | gate baseline → T-264 | RMS baseline → T-264 (Medium), дБ | Δ к 3" |
|---|---:|---:|---:|---|---|---:|
| 3" cinewhoop (4600KV 4S) | 3736 | 186.8 | −2.70 | 0.1141 → 0.1141 | −51.97* → −52.05 | 0 |
| 5" freestyle (1750KV 6S) | 2222 | 111.1 | −8.97 | 0 → 0.1365 | −∞ → −51.43 | +0.62 |
| 5" racing (1980KV 6S) | 2499 | 125.0 | −7.25 | 0 → 0.1299 | −∞ → −52.55 | −0.50 |
| 7" long-range (1000KV 6S) | 1295 | 64.8 | −17.84 | 0 → 0.1762 | −∞ → −53.29 | −1.24 |
| 7" racing (1500KV 6S) | 1889 | 94.5 | −11.52 | 0 → 0.1469 | −∞ → −53.70 | −1.65 |

\* baseline 3" измерен с legacy `rpm_max=0→40000` (desktop до фикса); после фикса `rpm_max` реальный (`54096`).
Причины: T-263 smoothstep 3000–6500 даёт **ровно 0** для 4 пресетов (idle 1295–2499 об/мин); BPF у них
64.8–125 Гц, где Medium-HPF 180 Гц режет −7.25…−17.84 дБ (у 3" BPF 186.8 Гц — лишь −2.70 дБ). 3" слышен,
потому что 3736>3000 (gate 0.114) и BPF около среза; слои motor/prop/шум гейтятся одинаково. Доля
idle/rpm_max у всех пресетов 6.9–7.3% (`rpm_max = kv·cells·4.2·0.70`).

**Решение (preset-aware idle floor, без изменения API/UI):** в `as_voice.c` при `0.01 < cmd ≤ 0.12`
и `rpm>0` считается оценка idle `norm = rpm/rpm_max` (рампа 0.85·0.0715 → 0.0715, smoothstep; ниже
0.85·idle — 0, 0/дизарм — 0). Floor: `0.114 · (ref_mag/mag(BPF, hpf_hz))^(1/4)`, где HPF-магнитуда
2-го порядка Q=0.7071 на частоте профиля (`Low 120/Medium 180/High 210`), `ref` — на 186.8 Гц; берётся
`max(T-263 smoothstep, idle_gate)`. Корень 4-й степени выбран по измерениям: полная компенсация
переусиливала гармоники/шум (+5.3 дБ 5F, +10.0 дБ 7LR), корень даёт −1.65…+0.62 дБ относительно 3".
Desktop `app_audio_output.c` теперь передаёт реальный `rpm_max` пресета (та же формула, что web уже
использовал; раньше было `0→40000`); fallback без пресета — 40000/30870 по контракту. Hover/высокие
обороты (`cmd>0.12`) идут по неизменённому T-263-пути; низкие обороты ниже 0.85·idle и 0 об/мин тихи;
события/удары/ветер и impact-моды не затронуты.

**Тесты/проверки:** `test_t264_armed_idle` в `test_audio_layers.c` — 5 исходных пресетов (T-264; tinywhoop 75 мм в тест не входит, всего поставляемых пресетов — 6): `gate>0.05`,
`RMS>5e-4`, `E150_4k > 4·E20_120`, уровень ±3 дБ от 3" (факт −1.65…+0.62), 0/дизарм и 0.7·idle тихи,
бит-в-бит детерминизм; T-263 HPF/gate-тесты не менялись и проходят. `test_audio_layers` OK (580 checks),
`test_app_audio_output` OK (223 checks, ожидание `rpm_max` обновлено с 0 на 30870 fallback). WASM-сборка
и audio-тесты (включая app/web audio) — PASS; `check_flags` windows 144/wasm 143 OK, `check_mojibake`
OK, `git diff --check` чисто, `llvm-nm -u audio_synth.lib` без libm/malloc/time/random (только `mt_*`,
CRT/security, `memcpy/memset`, `as__*`). Осталось: ручное прослушивание T-260; полный `ctest -LE slow`
не запускался в этой сессии.

## 12. T-266: слышимый armed idle, Low-шум, независимый oversampling, supersaw/throttle и проверка лопастей (2027-01-02)

**Ветка:** `fix/T-266-audio-review` (worktree `C:\Temp\fpv-wt-T-266-audio-review`, база `main` `bab4aa6`).
**Зона:** `src/audio/**`, `include/mt_api/audio_synth.h` (append-only v1.3, ADR-050), `src/ui/ui_audio.c`,
`ui_gfx.h`, `ui_text.c`, `src/app/app_audio.c`, `app_audio_output.*`, `app_web_audio.*`, `mt_web.h`,
`mt_web_runtime.c`, `web/mt_web_audio.js`, тесты, `docs/adr/ADR-050-*`, `docs/adr/README.md`, этот файл,
`docs/handoff/audio_postfx.md`, `docs/perf/audio.md`. `research/`, `docs/STATUS.md`, `main` не менялись.

### 12.1 Armed idle (PO п.1)

- **Причина тишины:** старый T-264 floor `0.114·(ref/mag_hpf)^0.25` давал −51…−54 dBFS: idle-BPF 65–125 Гц
  5"/7" пресетов резался HPF 180 Гц на −7…−18 дБ, а gate был мал; гармоники/шумы/моды/когерентность
  панорамы не учитывались. В T-264 3" cinewhoop был слышен только потому, что его BPF 186.8 Гц около среза HPF.
- **Инженерное решение (без тестового хака):** в `as_voice.c` idle_gain рассчитывается на границе блока из
  спектральной мощности слоёв на единицу gate: BPF-гармоники + supersaw (band-limited таблица K профиля и
  throttle-LP), боковые голоса (мощность), 4 ротора (некогерентны из-за детерминированных начальных фаз =>
  `pan_l_sq_sum`), broadband-шум (HP150+4-полюсный LP3200, RMS uniform white 0.137, после HPF) и **моды рамы**
  (комплексная передача банка мод на fs_os, возбуждение p_bus, HPF). Затем `idle_gate = AS_IDLE_TARGET_RMS /
  rms_unit · smoothstep`, `AS_IDLE_TARGET_RMS = 0.0175` (до мастера). `max(T-263 smoothstep, idle_gate)`:
  T-263 HPF/гейт на полёте не менялись; gate в idle может быть >1 (верхний предел 8, ниже idle 0.85·idle и
  rpm=0/дизарм дают 0). HPF 120/180/210 Гц остаётся активным в idle (бас не возвращается), но RMS после
  postfx выровнен по спектру.
- **Замеры после postfx (Medium, master 0.8, motors 1, props 1, 65536 кадров, RMS во второй половине):**

| Пресет | idle RPM | BPF, Гц | gate | RMS | dBFS | Δ к 3" |
|---|---:|---:|---:|---:|---:|---:|
| 3" cinewhoop | 3736 | 186.8 | 0.675 | 0.013568 | −37.35 | 0 |
| 5" freestyle | 2222 | 111.1 | 0.821 | 0.016559 | −35.62 | +1.73 |
| 5" racing | 2499 | 125.0 | 0.899 | 0.015199 | −36.36 | +0.99 |
| 7" long-range | 1295 | 64.8 | 1.563 | 0.015109 | −36.42 | +0.93 |
| 7" racing | 1889 | 94.5 | 1.139 | 0.014912 | −36.53 | +0.82 |

  Разброс 1.73 дБ (цель ≤2–3 дБ); ранее было −51.4…−53.7 дБ (фактически неслышимо). 0 об/мин/дизарм и
  0.7·idle — тишина (`test_t264_armed_idle`, детерминизм бит-в-бит).
- **Дефолтные настройки PO (master 70, motors 70, props 100, 5" freestyle):** idle RMS **0.014335 = −36.87 dBFS**
  (слышимо, тихо; 3"/7" в том же диапазоне ±1.5 дБ), hover (10735 об/мин, cmd 0.38) **−23.45 dBFS** (+13.42 дБ
  к idle), полный газ 28050 об/мин **−18.50 dBFS** (+18.37 дБ), клиппинга нет. `test_t266_idle_audibility_defaults`.
  Hover/high остаются по T-263 пути (тесты T-263 проходят без изменения базовых констант).

### 12.2 Low-профиль: шум (PO п.2)

- **Причина шипения:** Low использовал один общий xorshift, HP 1-го порядка + **один** LP 1-го порядка на
  3200 Гц и амплитуду `0.75·Σbb` по роторам: мягкий спад LP пропускал ВЧ (до −17 дБ на 24 кГц), а
  когерентная сумма 4 роторов давала +3.5 дБ. Medium/High — независимый шум на ротор через 4-полюсный LP.
- **Исправление (без роста CPU вне бюджета):** Low использует тот же HP150 + каскад **4× LP3200** и
  амплитуду `sqrt(Σ bb_i²)` (эквивалент некогерентной суммы роторов Medium) с equal-power панорамой 0.7071;
  Low x2 oversampling сохранён, профильные различия (гармоники/писки/моды) не тронуты. Стоимость: +3 one-pole
  LP на кадр в 48 кГц ветке; bench Low 103.33 мкс/блок (1.94 %) — в бюджете.
- **Замер шумового остатка (разность «с шумом − DISABLE_NOISE», rpm 10000, cmd 0.6):** Low RMS 0.01023,
  Medium 0.01332 (разница −2.3 дБ объясняется prop-wash Medium, который в Low по дизайну отсутствует);
  доля >4 кГц: Low **0.0152**, Medium 0.0087; доля 0.15–3.2 кГц: Low 0.949, Medium 0.973; клиппинга нет.
  `test_t266_low_noise_spectrum`: Low не шипит, спектр/уровень эквивалентны Medium, x2 активен.
  До фикса одно-полюсный LP давал существенно больший ВЧ-хвост (шипящий шум).

### 12.3 Независимый per-layer oversampling (PO п.3, ADR-050, API v1.3)

- `include/mt_api/audio_synth.h`: `AS_API_VERSION 0x0120 -> 0x0130`, append-only `AS_OVERSAMPLING_AUTO/X2/X4/X8`,
  `int as_set_oversampling(uint32_t)`, `uint32_t as_get_oversampling(void)`; размеры структур не менялись,
  legacy-совместимость сохранена. `x1` — внутренний тестовый hook, в API/UI не входит.
- `quality` теперь отвечает за профиль синтеза (гармоники/моды/постобработку), OS — отдельный фактор
  (Auto = Low x2 / Medium x4 / High x8; явные x2/x4/x8 переопределяют). Смена OS на лету пересчитывает
  anti-alias дециматоры и детерминированно масштабирует активные event/beep-голоса (`as__voice_rescale_os`).
- **UI/настройки:** 10-я строка «Оверсэмплинг» (RU/EN + tooltip; Авто/x2/x4/x8), `settings_audio.json`
  `"oversampling": "auto|x2|x4|x8"` при `format_version: 1`, старые файлы без ключа => Auto; web
  `fuckpv.audio.v1` тем же парсером; desktop `app_audio_output` и web `mt_web_runtime` применяют на лету;
  диагностика: web `mt_web_audio_info` (65 слов/388 Б) — `os_setting` (0..3) и эффективный `os_factor`
  (x2/x4/x8), desktop логи `AUDIO_INIT/AUDIO_APPLY/AUDIO_DESC` (`oversampling`, `os_factor`),
  сводка `mt_app: OK` — `audio_oversampling` (UI 0..3) и `audio_os_factor` (целевой 0/2/4/8).
- **Проверка факторов/алиасинга/CPU:** `as_set_oversampling` валидирует (1/3/16 => `MT_ERR_INVALID`),
  Auto следует профилю (2/4/8), явные X2/X4/X8 видны в `as_get_oversampling()`/`as__g.os_factor_cur`.
  Alias sweep публичным API (Medium, prop-only): x2=3.57e-13, x8=2.13e-13 (**−40 %, ratio 0.60**; общий
  floor алиасинга уже подавлен старым x2/x4 трактом). Существующий sweep x1 vs OS: 6.79e-07 vs 2.21e-13
  (>60 дБ). CPU/bench: Low/Medium/High x2/x4/x8 — 103/192/335 мкс/блок (1.94/3.59/6.28 %); High x8
  фиксируется явно, Medium в бюджете ≤4.5 %. Тесты: `test_t266_oversampling_public`,
  `test_quality_profile_osf`, app/ui/web/JS/e2e (обновлены под 10 полей/388 Б и независимый OS).

### 12.4 Пропеллерный слой: supersaw-тембр и throttle-зависимость (PO п.4)

- **Было:** saw-таблицы K=2/4/6 (Low/Med/High), 3/5 голосов, боковые веса 0.22/0.18, расстройка ±0.6 %,
  тембр не зависел от газа; на низком газе Low/Med звучали как орган/синус.
- **Сделано:** таблицы K=2/4/6/8/12 (профили: Low K4, Medium K8, High K12; выбор ограничивается
  `K·f_bp < 0.45·Fs`), боковые веса W3 {0.42,1,0.42} (±1 %), W5 {0.28,0.42,1,0.42,0.28} (±0.8/1.6 %),
  throttle-зависимый one-pole LP тембра (`fc = f_bp·(4 + 26·gas_bright)`, `gas_bright` 0..1 на cmd
  0.08..0.33) и лёгкое затемнение BPF на низком газе (×0.85 → 1.0); на hover/full (cmd≥0.33) LP/яркость
  возвращаются к прежнему спектру, поэтому T-263 метрики не сдвинулись. Фазы/детерминизм сохранены.
- **Метрики (Medium, prop-only, DISABLE_POSTFX, 65536 кадров):** спектральный центроид (40–12 кГц) и
  доля >800 Гц: idle (2222/0.0528) **215.1 Гц / 0.006**, hover (10735/0.38) **1208.1 Гц / 0.736**,
  full (28050/1.0) **3060.4 Гц / 1.000** — низкий газ темнее/мягче, высокий ярче (не постоянный хор).
  Sidebands вокруг 900 Гц (rpm 18000, cmd 0.6, Medium): lo=8.42e4, hi=7.38e4 при fund=1.09e5 (порог теста
  усилен до >0.05·fund). Профильная градация: Low K4 (3-я гармоника без 5-й), Medium K8 (5-я/7-я без 9-й),
  High K12 (есть 9-я). Алиасинг >0.45Fs = 4.2e-05 max bin; T-263 HPF/гейт/RMS тесты проходят.

### 12.5 Число лопастей и низкий газ (PO п.5)

- **Проверка тракта:** `f_bp = B·rpm/60` (`fbp = blades·fm`), `rpm` в `cp_state`/`as_telemetry` — механические
  об/мин (`core_physics.h`), `blades` из `presets/drone_*.json` (на момент T-266 — 5 пресетов, включая оба 7" (7x3.5x3 и
  7x4x3) — **B=3**; после T-007-frames-fix добавлен tinywhoop 75 мм с 3 лопастями — всего 6 пресетов),
  `app_audio_output`/`app_web_audio` передают `blades[i]` и `rpm_max` без сдвигов индексов;
  `pole_pairs` используется только для `f_e = pp·f_m` (моторный слой, не BPF). 5" idle 2222 об/мин, B=3 =>
  f_bp=111.1 Гц — корректно.
- **Низкий газ/реализм:** прежняя «слишком высокая» окраска возникала из-за фиксированно яркого saw без
  throttle-тембра; после LP/весов (п.4) центроид низкого газа 5" снижен до 215 Гц (B=3), B=2/3/4/6 на
  rpm 2222: f_bp 74.07/111.10/148.13/222.20 Гц (ошибка пика 0.12–0.21 %), центроиды
  142.3/215.1/287.6/428.2 Гц (<900 Гц), гармоники BPF/веса B-зависимы (тест `test_t266_timbre_throttle_blades`,
  `test_bpf_blades` B=2/3/4/6). Ошибок единиц/маршрутизации не найдено; зафиксированы измерения и обоснование.

### 12.6 Тесты/проверки T-266 (фактические)

- Windows `windows-clangcl`: собраны все затронутые цели; `test_audio_synth` OK (499 checks),
  `test_audio_layers` OK (**687 checks**, добавлены `test_t266_idle_audibility_defaults`,
  `test_t266_low_noise_spectrum`, `test_t266_oversampling_public`, `test_t266_timbre_throttle_blades`),
  `test_audio_post` OK (282), `test_app_audio` OK (67), `test_app_audio_output` OK (228), `test_ui_layer`
  OK (3005), `test_web_audio` PASS (114), `test_web_runtime` PASS (167).
- **Desktop e2e (после доработки PR #312):** сценарий `audio-settings` в `mt_app.c` обновлён под 10 строк
  (добавлены `DOWN`→oversampling, `RIGHT` Auto→x2, `DOWN`→mute, `RIGHT` mute ON→OFF; 135 кадров).
  `test_mt_app.py` проверяет `oversampling="x2"` в `settings_audio.json`, `audio_oversampling=1`/
  `audio_os_factor=2` в сводке reload, `oversampling=1 os_factor=2` в `AUDIO_APPLY`/`AUDIO_DESC`, а также
  Auto (`0`/`0`) для legacy-файлов без ключа. Фактически: `mt_app_smoke` **PASS** (6.25 s),
  `mt_app_e2e` **PASS (1142 проверки, 118.03 s)**; unit `audio_synth`/`audio_layers`/`audio_post`/
  `app_audio`/`app_audio_output`/`ui_layer`/`web_runtime`/`web_audio` — 8/8 PASS.
- JS: `python tests/tooling/test_web_audio_js.py` → PASS 46 checks (mock обновлён на 388 Б/65 слов/os_setting).
- WASM `wasm-release`: сборка PASS; `ctest --test-dir build/wasm-release -R "audio|headers_compile|
  api_version|web_audio|web_runtime" -LE slow` **11/11 PASS**; Node: `test_audio_layers` OK 687,
  `test_audio_synth` 499, `test_audio_post` 282; bench WASM `audio_layers` Low/Medium/High
  183.17/313.50/535.67 мкс/блок (3.43/5.88/10.04 %), `audio_synth` 183.84 (3.45 %), `audio_post`
  68.05/108.95/110.99 (1.28/2.04/2.08 %). e2e `tests/e2e/web_audio_e2e.js` обновлён
  (388/65/os_setting, quality High + explicit oversampling x2 => os_factor 2, сохранение
  `oversampling`); если e2e-стенд Chromium недоступен в сессии — отмечено в отчёте задачи.
- Гейты: `check_deps` OK; `check_flags` windows OK (144 файла), wasm — см. ниже; `check_symbols` windows OK
  (9 библиотек, 149064 инструкций); `llvm-nm -u audio_synth.lib` — только `mt_*`, `memcpy/memset/memmove`,
  CRT/security/`__chkstk`/`as__*`, без libm/malloc/time/random/потоков; `check_mojibake` OK (1093 файла);
  `git diff --check` чисто.
- Bench Windows (последний прогон, виртуализированная среда): `audio_layers` Low/Medium/High
  103.33/191.67/335.00 мкс/блок (1.94/3.59/6.28 %); `audio_synth` 191.50 мкс/блок (3.59 %);
  `audio_post` 52.00/81.50/79.50 мкс/блок (0.98/1.53/1.49 %). Детали и WASM — `docs/perf/audio.md`.

## 13. T-006-esc_simulation_bluejay (2027-01-03): реальные писки BF/Bluejay, без синтетического маяка

- **Публичный API (append-only, ADR-004 — оформить оркестратору):** `AS_API_VERSION` поднят
  `0x0130u` → `0x0140u` (v1.4); добавлены типы событий `AS_EVENT_BEEP_1..5` = 6..10,
  `AS_EVENT_SIGNAL_LOST` = 11, `AS_EVENT_MOTOR_STALLED` = 12, `AS_EVENT_TYPE_LAST` = 12.
  Старые значения 1..5 и структуры/размеры не менялись. Обоснование: существующий API не
  выражает отчётливые тона f1..f5 Bluejay/BLHeli_S и отдельные ESC-события без потери смысла.
  `as_events.c` принимает типы до `AS_EVENT_TYPE_LAST`.
- **Голоса ESC (`as_voice.c`):** `as_ev_tone_id(fw, tone_id, &freq, &dur)` — Bluejay
  bj_f {492.4, 661.5, 746.8, 983.0, 1118.9} Гц / bj_d {107.6, 116.4, 123.2, 142.4, 156.4} мс;
  BLHeli_S bs_f {835.6, 972.0, 1107.5, 1220.9, 1220.9} Гц / bs_d {143.6, 144.0, 162.5, 163.8,
  163.8} мс. `BEEP_1..5` играют f1..f5, `SIGNAL_LOST` — f1,f2,f3 (паузы 30 мс), `MOTOR_STALLED`
  — f3,f2,f1. `DISARM` больше не запускает маяк; внутренний авто-маяк (`beacon_timer_left`)
  удалён (поле сохранено, всегда 0), `BEACON` играет только по явному событию и требует
  `beacon_enable`.
- **Desktop (`app_audio_output.c/.h`, `mt_app.c`):** новые `app_audio_output_set_esc_config`
  (реальная startup-мелодия и `startup_beep_enable=0` из настроек ESC),
  `app_audio_output_push_esc_event` (kind 1..8: beep, startup_melody, f1_short, f2_short,
  beacon, signal_lost, motor_stalled, save_settings; дедуп на `(тик, kind, tone)` для 4 ESC),
  `app_audio_output_push_beeper_edge` (пары on/off BF-бипера, глитч <1000 мкс игнорируется,
  длительность 1..2000 мс, `as_trigger_beeper`). Синтетические STARTUP/ARM/DISARM/BEACON,
  failsafe/bat_cutoff бипы и `pending_startup` удалены — при отсутствии реальных событий тишина.
  Диагностика: `AUDIO_EVENT ... source=esc kind=... tone=...`, `AUDIO_BEEPER ... source=bf`;
  `stat_esc_events`, `stat_esc_save_events`.
- **Web (`app_web_audio.c/.h`, `mt_web_runtime.c`):** `app_web_audio_map_esc_event`,
  `app_web_audio_apply_esc_config`; реальные ESC-события и BF-бипер вычерпываются в
  `rt_audio_poll_real_events`, `SAVE_SETTINGS` сохраняет `fuckpv.esc.v1`; синтетики и таймера
  маяка нет.
- **Тесты:** `test_audio_synth` OK (499; `_Static_assert` на 0x0140u), `test_audio_layers` OK
  (713; авто-маяк заменён тишиной, явный BEACON, CMD_BEEP1..5 Bluejay/BLHeli_S, SIGNAL_LOST/
  MOTOR_STALLED), `test_app_audio_output` OK (243), `test_web_audio` PASS (256; новый
  `test_esc_events_and_melody`), `mt_app_e2e` PASS в полном default ctest (109/109 passed,
  1 skipped `mt_app_gl_smoke`). WASM `wasm-release`: сборка OK, `ctest -LE slow` — 92/92 passed,
  `check_flags --wasm` OK.
