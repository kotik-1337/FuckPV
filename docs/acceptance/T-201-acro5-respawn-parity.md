# T-201 (F-1): расхождение CR↔BF в `acro_5racing_bando` после 5-го respawn

Дата: 2026-12-27. Ветка: `fix/T-201-acro5-respawn-parity` (от `main` 6afa820).

## 1. Диагноз

### 1.1. Воспроизведение и сравнение логов T-194

Эталонные логи: `output/build/261227-090551-main/windows-x64/autotest_logs_long/acro_5racing_bando/{cleanroom,betaflight}/`.

| Сегмент | CR, мс | BF, мс | Δ, мс |
|---|---:|---:|---:|
| crash 1 / respawn 1 | 3504 / 3854 | 3505 / 3855 | −1 |
| crash 2 / respawn 2 | 4276 / 4626 | 4270 / 4620 | +6 |
| crash 3 / respawn 3 | 5027 / 5377 | 5018 / 5368 | +9 |
| crash 4 / respawn 4 | 6642 / 6993 | 6595 / 6945 | +47 |
| crash 5 / respawn 5 | 8329 / 8679 | 8340 / 8690 | −11 |
| далее | 17 крэшей до 43.6 с | крэшей нет до 43.6 с | — |

- Первые 5 сегментов совпадают лишь приближённо: время крэша уже дрейфует (1→6→9→47 мс).
- После 5-го respawn BF-лог: `armed=1`, `status=0x15` (ARMED|BLACKBOX|MSP), моторы
  реагируют на стики, но квад лежит на земле (поза = точка спавна, гироскоп ≈ 0) и
  новых крэшей нет — удар о землю не превысил порог `crash_energy_j`, квад остался
  лежать вверх ногами с работающими моторами. Это следствие расхождения траекторий,
  а не зависание FC.
- CR после 5-го respawn продолжает крэшиться.

### 1.2. Причины

1. **Разная семантика сброса состояния при respawn (дефект CR).**
   BF host-HAL (`patches/0035-host-hal-respawn-reset.patch`, `bf_host_on_respawn`)
   сбрасывает только `imuSetAttitudeQuat(1,0,0,0)` и `pidResetIterm()` (обнуление
   I-term PID). Cleanroom `fc_on_respawn` вызывал `fc_parity_ctrl_reset_pid()` +
   `fc_parity_ctrl_reset_filters()`: обнулялись PID/D-term/feedforward/RC-smoothing/
   gyro-фильтры/dyn LPF/anti-gravity/throttle LPF. На каждом respawn переходный
   процесс после телепорта получался другим (в логах первый тик после respawn:
   CR — моторы в idle/переходном процессе, BF — сохраняется накопленное состояние
   фильтров/D-term).

2. **Хаотическое усиление допустимых числовых различий (остаточная причина).**
   Даже при одинаковом сбросе CR и BF остаются различия в пределах допусков T-190/T-193:
   - BF-фасад отдаёт `motor_pwm` как int16 усечение float `exact` (1 мкс), CR — float;
     в сегменте 1 измерен систематический сдвиг `dshot(CR) − dshot(BF)` в среднем
     +1.5 LSB (гистограмма: +1…+4);
   - RC CRSF-квантование BF (≤1 мкс) и задержка ARM BF ≈6 мс;
   - численные различия фильтров/PID.

   В длинных полных стиках (autotest-acro, 43.6 с непрерывных флипов) эти различия
   усиливаются: крэши в сегментах 2–5 сдвигаются на единицы–десятки мс, а на 5-м
   respawn траектории расходятся в разные ветви (BF «приземляется» без нового крэша,
   CR продолжает крэшиться). Проверено: выравнивание квантования моторного выхода CR
   до int16 мкс (как в BF-фасаде) дрейф не устраняет (крэши 3507/4275/5021/6645/8357
   против BF 3505/4270/5018/6595/8340), эксперимент откачен.

## 2. Исправление

Production-код (только cleanroom/паритет, BF не менялся, golden не менялся):

- `src/fc_sitl/fc_parity.h`, `src/fc_sitl/fc_parity.c`: добавлена
  `fc_parity_ctrl_reset_iterm()` — обнуляет только `i_term[0..2]`.
- `src/fc_sitl/fc_cleanroom.c`: `fc_on_respawn()` теперь вызывает
  `fc_parity_ctrl_reset_iterm()` вместо `reset_pid()` + `reset_filters()` (обновлён
  комментарий); сохранены обнуление telemetry-полей `pid_sum_bf/setpoint_bf` и
  выходов моторов, `armed`/arm-lock/калибровка IMU не трогаются.
- `src/fc_sitl/bf_host/fc_sitl_ext.h`: обновлён комментарий к `fc_on_respawn`.

## 3. Регрессионный парный тест CR↔BF

`tests/unit/test_flight_control_parity.c` + `tests/tooling/compare_flight_parity.py`:

- новый kind `K_RESPAWN = 9`, сценарии `r5_respawn5_roll_0.2` (fast) и
  `r5_respawn5_yaw_0.2` (full), пресет 5" Racing;
- сценарий: hover-hold, 5 циклов «возмущение стиком → `fc_on_respawn()`» (как
  `mt_app` по `CP_STATE_FLAG_RESPAWNED`), затем step по roll/yaw и замер
  устойчивого отклика (mean/rms), насыщения моторов, overflow/0x95, питания,
  post-реакции; в JSON добавлено `respawn_count`;
- comparator: ветка `kind == 9` — `respawn_count == 5/5`, знак, `steady mean`, `rms`,
  `rms diff`, `cross`, `post`, `armed` + `check_racing_metrics` (насыщение,
  overflow, моторы, vbat/ibat).

Результат (команда):
`python tests/tooling/compare_flight_parity.py --filter respawn5 --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe`

```
PASS  r5_respawn5_roll_0.2   respawn=5/5 mean=+0.6633/+0.6645 rms=0.0000/0.0004 post=0.663/0.665 ovf=0/0
PASS  r5_respawn5_yaw_0.2    respawn=5/5 mean=+0.6526/+0.6537 rms=0.0199/0.0183 post=0.666/0.664 ovf=0/0
--- Summary: cases=2 checks_passed=50 n/a=0 LevelA_fails=0 LevelB_fails=0
```

Пересборка логов `acro_5racing_bando` CR после фикса (`build/windows-clangcl-cleanroom/mt_app.exe`,
frames=3000, throttle-us=1242, preset `drone_5_racing.json`, level `bando.mtlvl`):
CR по-прежнему даёт ~24 крэша против BF 5 (дрейф сохраняется: respawn5 8715 мс против
8690 мс у BF), т.е. long-run хаотическое расхождение F-1 не закрыто полностью.

## 4. Прогоны и гейты

| Проверка | Команда | Результат |
|---|---|---|
| CR↔BF comparator, все сценарии | `python tests\tooling\compare_flight_parity.py --a build\windows-clangcl-cleanroom\test_flight_control_parity.exe --b build\windows-clangcl\test_flight_control_parity.exe` | cases=92, checks_passed=1105, LevelA_fails=0, LevelB_fails=0 |
| comparator self-test | `python tests\tooling\test_compare_flight_parity.py --script tests\tooling\compare_flight_parity.py` | checks=21, fails=0 |
| respawn CR | `build\windows-clangcl-cleanroom\test_fc_sitl.exe` | checks=379, fails=0 |
| parity CR | `build\windows-clangcl-cleanroom\test_fc_parity.exe` | checks=128391, fails=0 |
| respawn BF MSP | `build\windows-clangcl\test_fc_sitl_bf_msp.exe` | checks=212, fails=0 |
| check_flags | `python scripts\check_flags.py --compile-commands build\windows-clangcl-cleanroom\compile_commands.json` | OK (32 файла) |
| check_symbols | `python scripts\check_symbols.py --build-dir build\windows-clangcl-cleanroom --platform windows` | OK (9 библиотек, 77802 инструкции) |
| check_deps | `python scripts\check_deps.py` | OK (14 модулей, граф ацикличен) |
| check_mojibake | `python scripts\check_mojibake.py` | OK (793 файла) |

## 5. Остаточные риски / что не закрыто

- **F-1 закрыт частично**: исправлен реальный дефект семантики respawn-сброса CR, но
  долгосрочное расхождение `acro_5racing_bando` (CR 24 крэша против BF 5) сохраняется
  из-за хаотического усиления допустимых числовых различий двух реализаций контура
  (квантование RC CRSF/int16 PWM, ARM BF +6 мс, округления фильтров/PID).
- Чтобы закрыть F-1 по количеству крэшей/RMS в 43-секундном полном стике, нужен
  отдельный этап: либо дальнейшее выравнивание численного контура (квантование
  RC/моторов, порядок операций фильтров), либо пересмотр методики приёмки T-194
  (сравнение на выровненных окнах без длительных полных стиков).
