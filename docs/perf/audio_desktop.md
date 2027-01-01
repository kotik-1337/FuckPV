# perf: desktop-вывод звука (T-258)

**Дата:** 2027-01-01. **Окружение:** Windows 10/11 x64, clang-cl 23.1.3, Release (`-O2`,
strict-FP для `audio_synth`/`core_math`), виртуализированное окружение; SDL3 3.4.22
(`SDL_AUDIO=ON`, драйверы `disk dsound dummy wasapi`). Замеры реального звукового устройства
в этой среде недоступны (headless/CI), поэтому цифры ниже — по unit-тесту синтезатора
(`audio_synth_unit`, T-254) и по headless null-sink прогонам `mt_app`; ручной замер в
аудио-колбэке на реальной карте — **PENDING (T-260)**.

| Показатель | Значение | Бюджет/примечание | Статус |
|---|---|---|---|
| `as_render`, каркас T-254 (Windows x64, Medium, 2000×256 stereo) | 9.0–10.5 мкс/блок (0.035–0.041 мкс/фрейм) | блок 5.33 мс; 0.17–0.20 % бюджета блока; Medium ≤ 4.5 % CPU (RESEARCH-16 §10) | PASS (справочно, T-254) |
| Вывод desktop (SDL3 AudioStream, F32 stereo 48 кГц) | компиляция/линк PASS; callback: `as_render` блоками 256/512 в фиксированный буфер + `SDL_PutAudioStreamData` | без аллокаций/блокировок/IO в нашем колбэке; SDL конвертирует в формат устройства | PASS (compile), реальное устройство PENDING |
| Headless null-sink (`mt_app --headless --start-flight`, 5", 130 кадров) | `audio_blocks=366`, `audio_events=2` (startup+arm), `audio_telemetry=16267`, `audio_dropped_events=0`, `audio_peak=0.3937` | 3×256 фреймов/кадр при активном полёте (768=16 мс при 48 кГц/60 FPS); события обрабатываются, потерь нет | PASS (детерминированно) |
| Headless меню (60 кадров) | `audio_blocks=0`, `audio_muted=1`, `audio_device=null` | в меню/паузе синтез приглушён и не рендерится | PASS |
| Применение настроек из UI (T-255 scenario) | `audio_desc=10`, `audio_apply=9` за 135 кадров; без ошибок/сохранений при `--no-save` | `as_set_master_gain`/`as_set_profile`/`as_set_drone_desc` на границе блока | PASS |
| Аллокации в аудио-колбэке | 0 в коде T-258 (scratch `512×2` float в структуре устройства, создаётся в `create`) | `as_render` T-254 без malloc/free; `SDL_PutAudioStreamData` — внутренняя очередь SDL | PASS по коду, профилирование PENDING |
| Память T-258 | `mt_audio_device` ~4.2 КБ (scratch 4 КБ + поля), `app_audio_output` ~0.6 КБ в `app_ctx` | C6 < 100 МБ; сэмплов/динамических буферов нет | PASS |
| CPU в реальном аудио-колбэке (`as_stats.cpu_load`/`max_block_us`) | в T-254 поля 0.0; замер wall-clock в T-258 не добавлялся | цель: Medium ≤ 4.5 % (ориентир ≤ 4 %), `max_block_us` < 1 мс на 2.4 ГГц; замер после T-256/T-257 и на реальном устройстве | PENDING (T-260) |

**Команды проверок:**

```powershell
# Конфигурация/сборка desktop (SDL_AUDIO=ON)
cmake --fresh --preset windows-clangcl -DCMAKE_CXX_COMPILER=clang-cl
cmake --build --preset windows-clangcl --target mt_app test_app_audio_output

# Headless без SDL (MT_AUDIO_SDL=0, stub)
cmake --preset windows-headless-nosdl
cmake --build --preset windows-headless-nosdl --target mt_app test_app_audio_output

# Тесты
ctest --test-dir build/windows-clangcl -R "mt_app_smoke|mt_app_e2e|app_audio|audio_synth|headers_compile|api_version" --output-on-failure
ctest --test-dir build/windows-headless-nosdl -R "mt_app_smoke|app_audio_output" --output-on-failure
build/windows-clangcl/test_app_audio_output.exe   # 181 checks

# Гейты
python scripts/check_deps.py --root . --modules modules.json
python scripts/check_flags.py --compile-commands build/windows-clangcl/compile_commands.json
python scripts/check_symbols.py --build-dir build/windows-clangcl --platform windows
python scripts/check_mojibake.py --root .
git diff --check
```

**Фактические результаты (2027-01-01):**
- `windows-clangcl`: SDL `Audio: ON` (`disk dsound dummy wasapi`), `mt_app` собран, ctest subset
  **7/7 PASS**: `mt_app_smoke` 9.66 s, `mt_app_e2e` 149.86 s (1121 проверка; включая T-258:
  startup→arm, 3"/5"/7" дескрипторы, `--no-audio`, `AUDIO_APPLY`), `app_audio_output_unit`
  181 проверка, `audio_synth_unit`, `app_audio_unit`, `headers_compile`, `api_version_contract`.
- `windows-headless-nosdl`: `mt_app_smoke` 8.29 s, `app_audio_output_unit` 0.01 s — PASS.
- Гейты: `check_deps` OK (13 модулей), `check_flags` OK (144 файла, clang-cl),
  `check_symbols` OK (9 библиотек, 149058 инструкций), `check_mojibake` OK (981 файл, бинарных
  175), `git diff --check` чисто.

**Бюджет и что остаётся измерить:**
- Целевой бюджет звука — RESEARCH-16 §10/§4: Medium ≈ 2.5–4.5 % CPU одного ядра 2.4 ГГц,
  `max_block_us` < 1 мс, `cpu_load` < 0.05 (цель ≤ 0.03); профили Low/Medium/High и
  постобработка T-257 добавят нагрузку поверх каркаса T-254 (10 мкс/блок = ~0.2 % бюджета блока).
- В headless null-sink на кадр приходится 3 вызова `as_render` по 256 фреймов (768 = 16 мс
  при 48 кГц/60 FPS); при 130 кадрах стартового полёта — 366 блоков (`block_frames=256`),
  без потерь событий/ударов (`audio_dropped_events=0`).
- **PENDING (T-260):** замер времени `as_render` в реальном SDL3 аудио-колбэке на целевом
  CPU/устройстве (WASAPI/DirectSound), underrun-статистика, пиковая нагрузка при 4 ESC-старте +
  ударе + полном газе (peak ≤ −1 dBFS), THD/спектр после T-256/T-257, а также ручное
  прослушивание на реальной звуковой карте (в этой среде нет вывода на устройство).
