# 17 — Прошивка Bluejay v0.21: настройки, поведение, DShot-команды, телеметрия и соответствие модели `core_powertrain`

**Роль:** Deep Researcher
**Дата:** 2027-01-02
**Статус:** review
**Якоря:** `docs/PRODUCT_DECISIONS.md` (§2 «Звук», §3), `include/mt_api/core_powertrain.h` (`pt_esc_desc`, `pt_esc`, `pt_out`, `PT_CMD_*`, `PT_EDT_TYPE_*`), `src/core/powertrain/pt_esc.c`, `src/core/powertrain/pt_world.c`, `src/core/powertrain/pt_internal.h`, `presets/drone_*.json`, `research/03_powertrain_battery/bluejay_emulation.md`, `docs/current_research/14_drone_settings_storage/report.md`, `docs/current_research/16_procedural_audio/report.md`, `docs/adr/ADR-046-ui-betaflight-settings-projection.md`, `docs/adr/ADR-047-drone-settings-storage.md`, исходники Bluejay v0.21.0 (GitHub `bird-sanctuary/bluejay`, тег `v0.21.0`), ESC Configurator (`stylesuxx/esc-configurator`), спецификация EDT (`bird-sanctuary/extended-dshot-telemetry`), Betaflight 4.5.1 (`dshot.h`).
**Рабочая папка:** `docs/current_research/17_bluejay_firmware-esc_simulation_bluejay/`

Краткий вывод: Bluejay v0.21.0 (тег `v0.21.0`, коммит `93bf3e1`, релиз 2024-07-19) — прошивка с layout revisions **208** (FW 0.21), GPL-3.0, форк BLHeli_S rev 16.7. Реальных настроек в EEPROM **19 значимых полей + мелодия 128 Б**; «PWM Frequency» в v0.21 — **вариант сборки** (24/48/96 кГц в имени hex), а не настройка EEPROM; **PWM Dithering в 0.21 удалён**; «Bidirectional DShot» не настройка, а автоопределение инверсной линии; EDT — **runtime-флаг по DShot-команде 13/14** (не EEPROM), отдаёт кадры 0x02/0x08/0x0A/0x0C/0x0E (без напряжения/тока); ограничения тока в прошивке **нет**. Текущая модель `pt_esc.c` структурно поддерживает 4 независимых ESC (`pt_desc.esc[4]`, `pt_esc esc[4]`) и телеметрию на мотор, но в пресетах все 4 ESC **идентичны**, часть настроек Bluejay отсутствует в `pt_esc_desc`, а ключевые алгоритмы (RPM Power Protection, демодуляция, старт, таймаут, температура, EDT-расписание) реализованы иначе, чем в прошивке. Рекомендуется: (1) хранить настройки ESC в отдельном `settings_esc.json` (`format_version: 1`, общие для всех дронов + необязательные per-drone/per-motor overrides; web — `fuckpv.esc.v1`), (2) дополнить модель через приватный слой core_powertrain без изменения публичного `include/mt_api/` (либо отдельный ADR на append-only расширение `pt_esc_desc`), (3) привести алгоритмы защиты/старта/телеметрии к формулам прошивки и покрыть тестами; детали и расхождения `file:line` — ниже.

---

## 1. Вопросы и рамка исследования

- **Тема:** прошивка Bluejay v0.21 (база BLHeli_S rev 16.7): реальные настройки, поведение, DShot-команды, телеметрия и соответствие текущей модели `core_powertrain`; как обеспечить эмуляцию отдельного регулятора Bluejay на каждый мотор и сохранение настроек регуляторов.
- **Вопросы:**
  1. Полный список настроек Bluejay v0.21 (имена, диапазоны, дефолты, единицы/кодирование в EEPROM), сверка с `research/03_powertrain_battery/bluejay_emulation.md` и `include/mt_api/core_powertrain.h` (`pt_esc_desc`).
  2. Формат EEPROM/настроек Bluejay (раскладка, сигнатуры, чтение/запись конфигуратором), что делает DShot `CMD_SAVE_SETTINGS=12`, какие DShot-команды поддержаны, как настройки применяются.
  3. Поведение прошивки: arming/инициализация, стартовая последовательность (мелодия/писки), BEEP1, beacon, потеря сигнала, телеметрия eRPM/EDT, отсутствие ограничения тока, температурная защита, RPM Power Protection; насколько соответствует `pt_esc.c`/`pt_world.c` (расхождения `file:line`).
  4. «На каждый мотор свой регулятор»: независимы ли копии `pt_esc`/настройки в `pt_world.c` и пресетах; что нужно для независимой эмуляции 4 ESC Bluejay.
  5. Хранение настроек регуляторов: общие для всех дронов на старте + per-drone/per-ESC; предложить схему JSON, место хранения, применение к 4 ESC, связь с `app_settings.c`, `app_drone_control.c`, ADR-046/047, встраивание в UI.
  6. Рекомендации: изменения в `pt_esc_desc`/`pt_esc.c`/`pt_world.c` (с учётом append-only контракта `include/mt_api/` и ADR либо приватного пути), тесты/критерии приёмки, риски.
- **Входит в рамки:** анализ исходников Bluejay v0.21.0 (тег `v0.21.0`), Bluejay wiki, ESC Configurator (схемы Bluejay 208), спецификации EDT, Betaflight 4.5.1 `dshot.h`; аудит текущего кода/пресетов/UI/хранилищ проекта; предложение схемы хранения и плана изменений.
- **Не входит:** изменение кода, тестов, пресетов, `research/`, `docs/` вне папки отчёта; сборка/запуск прошивки Bluejay или эмуляция 8051; стендовые измерения/дамп реального EEPROM; принятие решений за оркестратора/PO; пересмотр объёма MVP; проверка v0.21.1-RC1/будущих 0.22 (упомянуты только как отличия).
- **Метод:** скачан архив исходников `v0.21.0` с GitHub и прочитаны ключевые файлы (`src/Bluejay.asm`, `src/Modules/*.asm`, `src/Layouts/Base.inc`); сверены wiki-страницы Bluejay, исходники ESC Configurator `src/sources/Bluejay/{settings,eeprom}.js`, спецификация EDT; прочитаны проектные `pt_esc.c`, `pt_world.c`, `pt_internal.h`, `presets/drone_*.json`, `app_settings.c`, `app_audio.h`, `app_web_storage.h`, UI-файлы, отчёт 14, ADR-046/047, `bluejay_emulation.md`, отчёт 16. Все URL проверены 2027-01-02; строки исходников Bluejay указаны по архиву `v0.21.0` (локальная копия во временном каталоге, в репозиторий не коммитилась).

## 2. Выводы

| Вывод | Значение/факт | Источник |
|---|---|---|
| Версия и лицензия | Bluejay v0.21.0, релиз 2024-07-19, тег `v0.21.0` (коммит `93bf3e1`), GPL-3.0; база — BLHeli_S rev 16.7; MCU EFM8BB1/BB2/BB51; EEPROM: FW main 0, sub 21, layout revision **208** | Release `v0.21.0`; `src/Bluejay.asm:351-355` (архив v0.21.0); `COPYING` |
| Значимых настроек Bluejay 0.21 | 19 полей EEPROM + мелодия (128 Б) + layout/MCU/name; дефолты: RPM slope 9, timing 4 (22.5°), demag 2 (Low), direction 1, beep 40, beacon 80, beacon delay 4 (10 мин), temp prot 0 (off), power rating 2 (2S+), brake on stop 0, startup power min 21, max 5, braking 255, startup melody — 7-нота, safety arm 0 | `src/Bluejay.asm:154-176`; `src/Modules/Settings.asm:31-76`; `esc-configurator/src/sources/Bluejay/settings.js` |
| PWM Frequency | В v0.21 — **вариант прошивки (hex)**, не настройка EEPROM: `PWM_FREQ`/`PWM_BITS_H` вычисляются на этапе сборки; байт `Eep_Pgm_Pwm_Freq` (0x0A) — «temporary method for display», прошивкой не читается | `src/Bluejay.asm:132-146, 367`; имена ассетов релиза `A_H_0_24_v0.21.0.hex`, `..._48_...`, `..._96_...`; в `COMMON['208']` ESC Configurator поля `PWM_FREQUENCY` нет (оно появляется только в `COMMON['209']` для 0.22) |
| PWM Dithering | **Удалён в 0.21** (в 0.20 отключён по умолчанию; в 0.21 убран из настроек); байты `_Eep_Pgm_Dithering` (0x06) и `_Pwm_Dither` (0x26) — неиспользуемые 0xFF | Release notes v0.21.0/v0.20.0; `esc-configurator settings.js` (`DEFAULTS['208']`, `COMMON['208']` без `DITHERING`); `src/Modules/Settings.asm:36,70` |
| Bidirectional DShot | Не настройка EEPROM: прошивка сама определяет инверсную линию (`detect_rcp_level`, 50 семплов/25 мкс); телеметрия отправляется только на инверсном DShot | `src/Modules/DShot.asm:38-54`; `src/Bluejay.asm:564-569`; `src/Modules/Isrs.asm:476` |
| EDT | Runtime-флаг `Flag_Ext_Tele`: включается DShot-командой 13 (6 раз подряд), выключается 14 (6 раз); ответ-подтверждение 0x0E/0x00 и 0x0E/0xFF; в EEPROM не хранится, сбрасывается при выходе из run-режима (кроме turtle reverse) и при старте. Кадры 0.21: 0x02 температура, 0x08 debug1=0x88, 0x0A debug2=0xAA, 0x0C stress/demag metric, 0x0E status; **напряжения/тока нет** | `src/Modules/DShot.asm:138-158`; `src/Modules/Scheduler.asm:156-360`; `src/Bluejay.asm:1092-1120`; EDT spec |
| DShot-команды | 1..5 — beep тонами f1..f5 сразу (1 кадр); 7/8/20/21 — направление; 9/10 — 3D off/on; 12 — save settings (сохраняет в EEPROM только direction/bidir и перезаписывает EEPROM целиком); 13/14 — EDT on/off; все, кроме 1..5, требуют 6 повторов подряд; команда 6 (ESC_INFO) в 0.21 не реализована; команд 32/33 нет | `src/Modules/DShot.asm:58-216`; `src/Modules/Enums.asm:53-69` |
| Arming/сигнал | DShot-сигнал ищется перебором 150 (BB1)/300/600 (BB2/BB51) с паузой 100 мс на попытку; затем `beep_f1_short`; ожидание нулевого газа ~10 тиков Timer2 (~0.32 с при 24.5 МГц), `beep_f2_short`; при газе >0 — проверка 100 мс на глитч; опционально safety arm требует EDT. Таймаут сигнала — 10 тиков Timer2 (~0.32 с при 24.5 МГц; ~0.16 с при 49 МГц в полёте), не 250 мс | `src/Bluejay.asm:585-742, 771-772`; `src/Modules/Isrs.asm:473, 523-536` |
| Стартовая мощность | EEPROM: min 0..255 (UI 1000..1125), max 0..255 с ограничением прошивки **≤80** (UI 1004..1300); max напрямую задаёт 8-битный предел ШИМ `Pwm_Limit_Beg`; min — нижний порог газа при `Flag_Initial_Run_Phase`; при повторных неудачах старта +40 к газу на каждый stall (до 3 попыток, затем fault/переарм) | `src/Modules/Settings.asm:94-99`; `src/Modules/Isrs.asm:286-318`; `src/Bluejay.asm:762-768, 1033-1107` |
| RPM Power Protection | Не slew-rate скважности, а **прямой предел ШИМ по периоду коммутации**: `Pwm_Limit_By_Rpm = min(255, (255 или 127 в initial run) / Comm_Period4x_H * slope)`, не ниже `Pwm_Limit_Beg`; slope 0 = off; при высоких оборотах отдельный лимитер держит `Comm_Period4x ≈ 160` (BB2/BB51, ~510k eRPM) или 228 (BB1, ~358k eRPM) | `src/Modules/Power.asm:50-134` |
| Демодуляция | Метрика — целочисленный leaky-интегратор 0..255: `m = (7*m + (demag ? 256 : 0)) / 8`, минимум 120; пороги среза: Off 255, Low 160, High 130; при превышении — снятие ШИМ и флаг desync; max-метрика уходит в EDT status как `(max-120)/9` (0..15); при срезе питание возвращается на следующей коммутации (в wiki — «до следующего DShot-кадра», расхождение) | `src/Modules/Timing.asm:803-850`; `src/Modules/Settings.asm:112-126`; `src/Modules/Scheduler.asm:214-248`; `src/Modules/Commutation.asm:62-185`; вики «Demag events» |
| Температурная защита | Off по умолчанию; enum 1..7 = 80..140 °C (шаг 10 °C); пороги АЦП: база 49 (2S+, Vref 3.3 В) или 92 (1S, 1.65 В), шаг 9 отсчётов/10 °C; 4 ступени setpoint PWM 200/150/100/50 (~78/59/39/20 %), пересчёт на чётных шагах планировщика, изменение `Pwm_Limit` на ±1 на нечётных; в старте защита ограничивает максимальную стартовую мощность; зависит от `Power Rating` (1S/2S+) | `src/Modules/Settings.asm:127-163`; `src/Layouts/Base.inc:321-325`; `src/Modules/Scheduler.asm:106-201`; `src/Bluejay.asm:945-952` |
| Ограничение тока | В прошивке **отсутствует** (нет датчика тока/шунта; wiki прямо говорит «no phase current feedback»); единственные ограничения — температура, brownout/питание, высокие обороты. Модель добавляет 60 А на ESC (`PT_ESC_CURRENT_LIMIT_A`) — это предохранитель симулятора, не Bluejay | wiki Bluejay «Setup»; `src/Modules/*.asm` (нет ADC тока); `src/core/powertrain/pt_internal.h:64` |
| Beacon | Только в состоянии «armed, газ 0» (`wait_for_start_loop`): счётчик +1 каждые ~3 с (94 тика Timer2), порог 1/2/5/10 мин (20/40/100/200), затем тон f4 (983 Гц) с `Beacon_Strength`, повтор каждые ~3 с; при потере DShot-сигнала beacon **не играет** — ESC уходит в `init_no_signal` и играет `beep_signal_lost` (f1,f2,f3) | `src/Bluejay.asm:657-724`; `src/Modules/Fx.asm:221-250`; `docs/current_research/16_procedural_audio/report.md` §4.4 |
| Стартовая мелодия | При включении всегда играется мелодия из EEPROM (128 Б, 62 пары; по умолчанию 7 нот B4/E5/B4/F#5/E5/B5/B5 ≈ 492.4/661.5/492.4/733.5/661.5/983.0/983.0 Гц, ~1.04 с + 100 мс до/после); поле `Startup Beep` в 0.21 из настроек убрано (байт 0x05 остался legacy) | `src/Bluejay.asm:496-502`; `src/Modules/Fx.asm:270-307`; `docs/current_research/16_procedural_audio/report.md` §4.4 |
| «Свой регулятор на мотор» | В модели уже 4 независимых `pt_esc` (`esc[4]`) с собственными состоянием, температурой, DShot-приёмом и телеметрией (`pt_out.esc_telem_frame[4]`), но: (а) во всех 6 пресетах 4 записи `esc` идентичны; (б) `pt_esc.c` жёстко использует `PT_DEFAULT_POLE_PAIRS=7` в старте/3D, хотя у 3" и tinywhoop `pole_pairs=6`; (в) часть настроек Bluejay отсутствует в `pt_esc_desc`; (г) DShot save/EDT/команды не доводятся до сохранения/звука | `include/mt_api/core_powertrain.h:288-316, 492-494, 537`; `src/core/powertrain/pt_world.c:287-290, 740-775, 1037-1076`; `presets/drone_5_freestyle.json:110-115`; `presets/drone_tinywhoop_75.json:109-118` |
| Хранение настроек ESC | Отдельный `settings_esc.json` (`format_version: 1`, `$schema: urn:fuckpv:schema:settings_esc:v1`) рядом с `settings_ui.json`/`settings_audio.json`: общий блок `defaults` (требование PO «общие для всех дронов на старте»), необязательные `by_drone` и `esc[4]` (FR/RL/FL/RR); web — `fuckpv.esc.v1`; отдельно `model`-блок для симуляторных параметров. Не смешивать с `drone_control` (ADR-047) и BF EEPROM — настройки ESC не входят в Betaflight NVM | `src/app/app_audio.h:14-17`; `src/app/app_web_storage.h:28-31`; ADR-046/047; §6 настоящего отчёта |

## 3. Альтернативы и сравнение

### 3.1. Где хранить настройки регуляторов

Критерии: **Общ** — общие значения для всех дронов по умолчанию (требование PO); **Per** — per-drone/per-ESC; **Совм** — совместимость с текущими файлами и ADR-046/047; **Web** — применимость в web; **Тест** — тестируемость/детерминизм; **Риск**.

| Вариант | Общ | Per | Совм | Web | Тест | Риск | Вердикт |
|---|---|---|---|---|---|---|---|
| **A. Отдельный `settings_esc.json`** (`format_version: 1`, `defaults` + `by_drone` + `esc[4]`), как `settings_audio.json` | Да, `defaults` один на все дроны | Да, overrides по `drone_id` и по мотору `0..3` | Не трогает `settings_ui.json` (4 КБ буфер), BF EEPROM и `drone_control`; ADR-046 не нарушается, т.к. ESC-настройки — не настройки BF | Да, `fuckpv.esc.v1` | Чистые build/parse/validate + round-trip; без плавающих полей | Средний: новый модуль/UI-подэкран | **Рекомендуется** |
| B. Секция `esc` в `settings_ui.json` | Да | Да | Ломает/раздувает существующий файл и его парсер (`src/app/app_settings.c` — ручной строковый JSON, буфер 4096 Б); смешивает UI и модель | Да, `fuckpv.ui.v1` | Сложнее | Средний/высокий | Отклонить |
| C. Секция `esc` в per-drone `drone_control` JSON / `presets/control/<id>.json` (ADR-047) | Нет по умолчанию (нужен fallback) | Да | Смешивает настройки BF (PID/рейты) и ESC-эмуляции; ADR-047 allowlist — только BF PG | Да | Средне | Средний: конфликт с «BF wins» | Не как основное; допустимо как per-drone overrides |
| D. «Настоящий» EEPROM-файл на ESC/дрон (`MTBF`-подобный) | Нет | Да | Дублирует общие настройки, лишний формат; BF EEPROM уже занят | Нет нативного NVM | Сложно | Высокий | Отклонить для MVP |
| E. Жёстко в коде/пресетах без пользовательского хранилища | Да | Нет | Просто | Нет | Просто | Не выполняет требование сохранения настроек | Только как fallback-дефолты |

### 3.2. Как встроить отсутствующие поля в модель

| Вариант | Публичный ABI | Объём работ | Риск | Вердикт |
|---|---|---|---|---|
| **A. Приватное расширение core_powertrain** (поля модели в `pt_world`/`pt_esc` через `pt_internal.h` или новый приватный `pt_esc_ext`), без изменения `include/mt_api/` | Не меняется | Средний: приватный сеттер/геттер, мост в `core_physics`/app | Средний: две структуры настроек (публичная `pt_esc_desc` и приватная), риск рассинхрона | **Рекомендуется для MVP** (как T-209/T-212 `pt_world_set_limits`/`pt_world_get_diag`) |
| B. Append-only расширение `pt_esc_desc` (+ опционально `pt_out`) через ADR оркестратора | Меняется (append-only + `struct_size` нет — нужен ADR и ревизия пресетов/валидатора) | Выше: ADR, обновление `pt_validate`, JSON-схемы пресетов, тестов | Средний/высокий: замороженный контракт, но чище по архитектуре | Рекомендуется как **целевое** решение после решения оркестратора; можно отложить |
| C. Пересоздавать `pt_world`/`pt_reset` при каждом применении настроек | Не меняется | Низкий | Высокий: сбрасывает батарею/моторы/тепло; неприменимо в полёте | Только для применения на земле/в меню, не как единственный путь |

## 4. Анализ/архитектура/механизмы

### 4.1. Источник и версия

- Репозиторий: `https://github.com/bird-sanctuary/bluejay` (ранее `mathiasvr/bluejay`), ветка по умолчанию `main`, тег **`v0.21.0`** (релиз 2024-07-19, коммит `93bf3e1a081ee87357aface06e535480dcc191d8`); следующий — pre-release `v0.21.1-RC1` (коммит `1b0802d`, 13 авг.), в его заметках удалены ссылки на BB1 и добавлены кастомные layout'ы; на момент исследования это не релиз.
- Лицензия: GPL-3.0 (`COPYING`); основа — BLHeli_S revision 16.7 (README; `src/Bluejay.asm:26`).
- Пакет исходников v0.21.0: скачан `https://github.com/bird-sanctuary/bluejay/archive/refs/tags/v0.21.0.tar.gz` (174 124 Б); структура: `src/Bluejay.asm`, `src/Modules/{Settings,Eeprom,DShot,Scheduler,Power,Isrs,Timing,Fx,Common,Codespace,Macros,Enums,Commutation}.asm`, `src/Layouts/*.inc`, `src/Layouts/BB51/*.inc`. В v0.21.0 поля настроек находятся в `src/Modules/Settings.asm` (не `src/Settings/BluejaySettings.asm`, как в `main`/старых описаниях).
- MCU: EFM8BB1/BB2/BB51 (CIP-51); частота 24/48 МГц в коде (фактически 24.5/49 МГц: `src/Bluejay.asm:34-35`; `src/Modules/Common.asm:237-255`). После `motor_start` на BB2/BB51 включается 49 МГц (`src/Bluejay.asm:771-772`), при выходе из run-режима — обратно 24.5 МГц (`src/Bluejay.asm:1045-1046`).
- В v0.21.0 часть процедур `Timing.asm` (`setup_comm_wait`, `evaluate_comparator_integrity`, `calc_new_wait_times`, `wait_advance_timing`, `wait_before_zc_scan`) в run-цикле **закомментирована** (`src/Bluejay.asm:828-904`), хотя этот же текст есть и в `main`. Это влияет на уверенность в деталях стартовой фазы/демодуляции/автоподстройки timing (см. §11 «Не проверено») — переносить в модель нужно с оговоркой и проверкой на железе/дампе.

### 4.2. Настройки Bluejay v0.21 (layout 208): полный список

Колонки: поле в EEPROM (offset), ключ ESC Configurator, диапазон/кодирование, дефолт v0.21.0 (исходник), комментарий и поле текущей модели.

| # | Смещение | Поле EEPROM (`Bluejay.asm`) | Ключ конфигуратора | Диапазон/кодирование | Дефолт v0.21.0 | Примечание / модель |
|---|---|---|---|---|---|---|
| 0 | 0x00 | `Eep_FW_Main_Revision` | `MAIN_REVISION` | 0 | 0 | FW 0.21 |
| 1 | 0x01 | `Eep_FW_Sub_Revision` | `SUB_REVISION` | 21 | 21 | |
| 2 | 0x02 | `Eep_Layout_Revision` | `LAYOUT_REVISION` | 208 | 208 | выбирает схему настроек 208 |
| 3 | 0x03 | `_Eep_Pgm_Gov_P_Gain` | `__P_GAIN` | 0xFF | 0xFF | не используется (legacy BLHeli_S) |
| 4 | 0x04 | `Eep_Pgm_Startup_Power_Min` | `STARTUP_POWER_MIN` | 0..255; UI 1000..1125 (шаг 5), `display = 1000 + raw*1000/2047` | **21** (≈1010) | нижний порог газа при старте (сравнение с младшим байтом 11-бит газа, если старший =0) + stall boost; в модели `startup_duty_min` (float 0.03..0.15), несоответствие |
| 5 | 0x05 | `Eep_Pgm_Startup_Beep` | — (в 208 удалено из UI; legacy) | 0/1 | 1 | в 0.21 не читается (`Pgm_Startup_Beep` только объявлен); мелодия играется всегда |
| 6 | 0x06 | `_Eep_Pgm_Dithering` | — (удалено в 208) | 0xFF | 0xFF | dithering удалён в 0.21; модель `dither` и пресеты `dither=1` — лишние |
| 7 | 0x07 | `Eep_Pgm_Startup_Power_Max` | `STARTUP_POWER_MAX` | 0..255, прошивка клампит **≤80** (`Settings.asm:94-99`); UI 1004..1300 (шаг 4), `display = 1000 + raw*4` | **5** (≈1020) | напрямую `Pwm_Limit_Beg` — 8-битный предел ШИМ на старте/initial run; модель `startup_duty_max` (float), несоответствие |
| 8 | 0x08 | `_Eep_Pgm_Rampup_Slope` | — | 0xFF | 0xFF | legacy (не используется) |
| 9 | 0x09 | `Eep_Pgm_Rpm_Power_Slope` | `RPM_POWER_SLOPE` | 0..13, прошивка клампит ≤13 | **9** | `Low_Rpm_Pwr_Slope`; 0=off; формула в `Power.asm`; модель трактует как slew-rate (float), несоответствие |
| 10 | 0x0A | `Eep_Pgm_Pwm_Freq` | `PWM_FREQUENCY` (только в 209; в 208 нет) | 24/48/96 (`24 SHL PWM_FREQ`) | вариант сборки (24/48/96) | только для отображения; реальная разрядность ШИМ — compile-time `PWM_BITS_H`; модель `pwm_khz` — параметр модели, но в UI/JSON его надо помечать как «вариант прошивки» |
| 11 | 0x0B | `Eep_Pgm_Direction` | `MOTOR_DIRECTION` | 1 Normal, 2 Reversed, 3 Bidir (3D), 4 Bidir reversed | **1** | может меняться DShot-командами и сохраняться командой 12; модель `direction` 0..3, несоответствие кодировки |
| 12 | 0x0C | `_Eep__Pgm_Input_Pol` | `__INPUT_PWM_POLARITY` | 0xFF | 0xFF | legacy |
| 13–14 | 0x0D–0x0E | `Eep_Initialized_L/H` | `MODE` (2 Б) | 0x55, 0xAA | 0x55, 0xAA | сигнатура инициализации EEPROM; при несовпадении прошивка записывает дефолты (`Eeprom.asm:42-60`) |
| 15 | 0x0F | `_Eep_Enable_TX_Program` | `_PROGRAMMING_BY_TX` | 0xFF | 0xFF | legacy |
| 16 | 0x10 | `Eep_Pgm_Braking_Strength` | `BRAKING_STRENGTH` | 0..255 (0..100 %); масштабируется под разрядность ШИМ | **255** (100 %) | ограничивает damping/braking PWM; `0xFF` → полный `Pwm_Braking_L=0xFF`; модель `brake_strength` 0..1, несоответствие масштаба |
| 17 | 0x11 | `_Eep_Pgm_Gov_Setup_Target` | `__GOVERNOR_SETUP_TARGET` | 0xFF | 0xFF | legacy |
| 18 | 0x12 | `_Eep_Pgm_Startup_Rpm` | `__STARTUP_RPM` | 0xFF | 0xFF | legacy |
| 19 | 0x13 | `_Eep_Pgm_Startup_Accel` | `__STARTUP_ACCELERATION` | 0xFF | 0xFF | legacy |
| 20 | 0x14 | `_Eep_Pgm_Volt_Comp` | `__VOLT_COMP` | 0xFF | 0xFF | legacy |
| 21 | 0x15 | `Eep_Pgm_Comm_Timing` | `COMMUTATION_TIMING` | 1=0° Low, 2=7.5° MediumLow, 3=15° Medium, 4=22.5° MediumHigh, 5=30° High | **4** (22.5°) | модель `timing` 0..4 (enum `PT_TIMING_*`), несоответствие кодировки; в UI подписи 5 ступеней |
| 22 | 0x16 | `_Eep_Pgm_Damping_Force` | `__DAMPING_FORCE` | 0xFF | 0xFF | legacy |
| 23 | 0x17 | `_Eep_Pgm_Gov_Range` | `__GOVERNOR_RANGE` | 0xFF | 0xFF | legacy |
| 24 | 0x18 | `_Eep_Pgm_Startup_Method` | `__STARTUP_METHOD` | 0xFF | 0xFF | legacy |
| 25 | 0x19 | `_Eep_Pgm_Min_Throttle` | `_PPM_MIN_THROTTLE` | 0xFF | 0xFF | legacy |
| 26 | 0x1A | `_Eep_Pgm_Max_Throttle` | `_PPM_MAX_THROTTLE` | 0xFF | 0xFF | legacy |
| 27 | 0x1B | `Eep_Pgm_Beep_Strength` | `BEEP_STRENGTH` | 0..255 | **40** | громкость обычных бипов; в модели отсутствует |
| 28 | 0x1C | `Eep_Pgm_Beacon_Strength` | `BEACON_STRENGTH` | 0..255 | **80** | громкость beacon; в модели отсутствует |
| 29 | 0x1D | `Eep_Pgm_Beacon_Delay` | `BEACON_DELAY` | 1=1 мин, 2=2 мин, 3=5 мин, 4=10 мин, 5=∞ | **4** (10 мин) | в модели нет поля (только упоминание для аудио в `bluejay_emulation.md`) |
| 30 | 0x1E | `_Eep_Pgm_Throttle_Rate` | `__THROTTLE_RATE` | 0xFF | 0xFF | legacy |
| 31 | 0x1F | `Eep_Pgm_Demag_Comp` | `DEMAG_COMPENSATION` | 1=Off, 2=Low, 3=High | **2** (Low) | пороги 255/160/130; модель `demag` 0..2, несоответствие кодировки и самой метрики |
| 32 | 0x20 | `_Eep_Pgm_BEC_Voltage_High` | `__BEC_VOLTAGE` | 0xFF | 0xFF | legacy |
| 33 | 0x21 | `_Eep_Pgm_Center_Throttle` | `_PPM_CENTER_THROTTLE` | 0xFF | 0xFF | legacy |
| 34 | 0x22 | `_Eep_Pgm_Main_Spoolup_Time` | `__SPOOLUP_TIME` | 0xFF | 0xFF | legacy |
| 35 | 0x23 | `Eep_Pgm_Temp_Prot_Enable` | `TEMPERATURE_PROTECTION` | 0=Off, 1=80 °C, 2=90 °C, …, 7=140 °C | **0** (Off) | модель `temp_prot_c` в °C (float), пресеты 120.0 → соответствует enum 5, но дефолт прошивки 0/off; нет `Power Rating` |
| 36 | 0x24 | `_Eep_Pgm_Enable_Power_Prot` | `_LOW_RPM_POWER_PROTECTION` | 0xFF | 0xFF | legacy (заменено `Rpm_Power_Slope`) |
| 37 | 0x25 | `_Eep_Pgm_Enable_Pwm_Input` | `__PWM_INPUT` | 0xFF | 0xFF | legacy |
| 38 | 0x26 | `_Eep_Pgm_Pwm_Dither` | `__PWM_DITHER` | 0xFF | 0xFF | legacy/удалено |
| 39 | 0x27 | `Eep_Pgm_Brake_On_Stop` | `BRAKE_ON_STOP` | 0/1 | **0** | при 1 удерживает торможение (все COM FET on) после остановки с задержкой ~100 мс; модель `brake_on_stop` 0/1 есть |
| 40 | 0x28 | `Eep_Pgm_LED_Control` | `LED_CONTROL` | 0..63 (2 бита на LED) | **0** | только для layout с LED; в модели нет |
| 41 | 0x29 | `Eep_Pgm_Power_Rating` | `POWER_RATING` | 1=1S, 2=2S+ | **2** | влияет на ADC reference и порог температуры (`Base.inc:321-325`); в модели нет |
| 42 | 0x2A | `Eep_Pgm_Safety_Arm` | `FORCE_EDT_ARM` | 0/1 (bit 0 — требовать EDT для старта) | **0** | EDT safety arm; в модели нет |
| — | 0x2B | `Eep_Dummy` | (в 209 — `THRESHOLD_48to24`, но в 208 dummy) | 0xFF | 0xFF | предохранитель |
| — | 0x40 | `Eep_ESC_Layout` | `LAYOUT` | 16 Б ASCII, напр. `#G_H_30#        ` | по сборке (layout/MCU/deadtime) | тег layout; читается/пишется EEPROM |
| — | 0x50 | `Eep_ESC_MCU` | `MCU` | 16 Б, `#BLHELI$EFM8B21#` | по MCU | тег MCU |
| — | 0x60 | `Eep_Name` | `NAME` | 16 Б, `Bluejay (.0)    ` | — | имя |
| — | 0x70 | `Eep_Pgm_Beep_Melody` | `STARTUP_MELODY` | 128 Б (62 пары item1/item2 + 4 Б метаданных); прошивка читает `MELODY_SIZE=140` Б (`Eeprom.asm:36,267-293`) | 25-байтный дефолт (7-нота), остальное 0xFF/0 | мелодия старта; в модели и `pt_esc_desc` отсутствует; в JSON хранить массив байт |
| — | 0xF0 | `STARTUP_MELODY_WAIT_MS` (208/209 UI) | `STARTUP_MELODY_WAIT_MS` | 2 Б; в 209 «dummy»; для 208 в исходнике своего байта нет (входит в 140 Б `MELODY_SIZE`) | 0 | в v0.21.0 кода использования нет; не хранить/игнорировать |

Итог по настройкам: **19 реально используемых полей** (startup min/max, rpm slope, direction, braking strength, comm timing, beep strength, beacon strength, beacon delay, demag comp, temp prot, brake on stop, LED control, power rating, safety arm) + 2 поля только для отображения (`Pwm_Freq`) + legacy/зарезервированные 0xFF + мелодия. `PWM Frequency` — не настройка EEPROM, а вариант прошивки; `Bidirectional DShot` — автоопределение; `EDT` — runtime-команда; `Dithering` — удалён.

### 4.3. Формат EEPROM и как его читают/пишут

- EEPROM эмулируется во флеш-памяти EFM8 (не настоящая EEPROM): BB1/BB2 — сегмент по `CSEG_EEPROM = 0x1A00`, layout tag 0x1A40, MCU 0x1A50, name 0x1A60, melody 0x1A70 (`src/Modules/Codespace.asm:40-48`); BB51 — 0x3000/0x3040/0x3050/0x3060/0x3070. Регионы и совместимость с ESC Configurator подтверждаются `esc-configurator/src/sources/Bluejay/eeprom.js` (offset 0x00..0x2C параметры, 0x40 LAYOUT 16 Б, 0x50 MCU 16 Б, 0x60 NAME 16 Б, 0x70 STARTUP_MELODY 128 Б, 0xF0 STARTUP_MELODY_WAIT_MS 2 Б; поле `LAYOUT_SIZE=0xFF`).
- При старте `read_all_eeprom_parameters` проверяет сигнатуру `0x55`/`0xAA` в `Eep_Initialized_L/H` (0x0D/0x0E). Если не совпала — `Unlock_Flash`, `set_default_parameters`, `erase_and_store_all_in_eeprom`, `Lock_Flash` (`Eeprom.asm:42-60`). Читает два блока: 10 параметров `_Eep_Pgm_Gov_P_Gain..Eep_Initialized_x` (с пропуском 2 байт-заглушек) и `EEPROM_B2_PARAMETERS_COUNT = 28` параметров от `_Eep_Enable_TX_Program` до `Eep_Pgm_Power_Rating` (`Eeprom.asm:62-90`; `Bluejay.asm:355`). Далее `decode_settings` вычисляет `Demag_Pwr_Off_Thresh`, `Temp_Prot_Limit`, `Beep_Strength`, `Pwm_Braking_*`, `Low_Rpm_Pwr_Slope`, флаги `Flag_Pgm_Dir_Rev/Flag_Pgm_Bidir` и клампит max startup power ≤80, slope ≤13 (`Settings.asm:85-207`).
- Запись: `erase_and_store_all_in_eeprom` отключает прерывания, сохраняет в RAM текущие layout/melody из EEPROM, стирает сегмент, пишет FW rev/layout rev, блок параметров из RAM, layout (48 Б), мелодию (140 Б), сигнатуру, ждёт 200 мс (`Eeprom.asm:95-150`). Прошивка использует значения из RAM, прочитанные на старте; менять их «на лету» можно только через DShot-команды (direction/3D), после чего нужен `save` (12) для записи в EEPROM.
- **Кто пишет EEPROM:** ESC Configurator — через загрузчик BLHeli (C2/4-way интерфейс к флеш-области EEPROM; отдельного DShot-протокола настройки в v0.21 нет, кроме команды сохранения 12). Изменения настроек конфигуратором вступают в силу после перезагрузки ESC (повторного включения), т.к. `read_all_eeprom_parameters` вызывается в `pgm_start` (`Bluejay.asm:492-494`). В симуляторе аналог — пересоздание/переинициализация `pt_esc` из JSON.
- **DShot `CMD_SAVE_SETTINGS = 12`** (`DShot.asm:191-209`): по 6 кадрам подряд, только в состоянии ожидания старта (`wait_for_start_loop`), берёт `Flag_Pgm_Dir_Rev` (бит 0) и `Flag_Pgm_Bidir` (бит 1), формирует `Pgm_Direction = 1 + dir_rev + 2*bidir` (1..4), пишет в RAM, затем `Unlock_Flash` → `erase_and_store_all_in_eeprom` (перезапись всего EEPROM, включая layout/melody/параметры) → `Lock_Flash`. **Другие настройки команда 12 не сохраняет** — только направление/режим 3D, изменённые командами 7/8/9/10/20/21; остальные настройки меняются только конфигуратором через загрузчик.
- **DShot-команды v0.21** (`DShot.asm:58-216`, `Enums.asm:53-69`): 1..5 — beacon beep тонами f1..f5 с `Beacon_Strength` (один кадр, без 6×; выполняется только в `wait_for_start_loop` при остановленном моторе); 7 — направление normal (clears `Flag_Pgm_Dir_Rev`); 8 — reversed; 9 — выключить 3D (`Flag_Pgm_Bidir=0`); 10 — включить 3D; 12 — save settings; 13 — EDT enable (ставит `Ext_Telemetry_H=0x0E`, `L=0x00` — ответ-подтверждение, `Flag_Ext_Tele=1`); 14 — EDT disable (0x0E/0xFF, `Flag_Ext_Tele=0`); 20 — направление из `Pgm_Direction`, сброс `Flag_User_Reverse_Requested`; 21 — обратное `Pgm_Direction`, установка `Flag_User_Reverse_Requested` (turtle reverse). Команда 6 (`CMD_ESC_INFO`) в `Enums.asm` есть, но обработчика в `DShot.asm` нет; команд 32/33 (`SIGNAL_LINE_TELEM_*`), присутствующих в `include/mt_api/core_powertrain.h:106-107`, в Bluejay v0.21 нет. Повторный счёт: в прерывании `t1_int` команда распознаётся только в специальном диапазоне 12-битного значения (после инверсии и вычитания 96; <96) при выставленном telemetry-бите; при совпадении с `DShot_Cmd` инкрементируется `DShot_Cmd_Cnt`, при другом — сброс (`Isrs.asm:196-230`). Команды обрабатываются только в `wait_for_start_loop` (`Bluejay.asm:722`), то есть при остановленном моторе (armed, газ 0); при вращении/до арминга не исполняются.

### 4.4. Поведение прошивки (что важно для модели)

#### 4.4.1. Включение и стартовая последовательность

1. `pgm_start` (`Bluejay.asm:430-503`): инициализация портов/таймеров, `call set_default_parameters`, `read_all_eeprom_parameters`, `decode_settings`; `wait100ms`; `play_beep_melody` (мелодия из EEPROM, 62 пары; если первый байт 0xFF — пропуск); `led_control`; `wait100ms`.
2. `init_no_signal` (`Bluejay.asm:507-543`): выключение FET, `Set_MCU_Clk_24MHz`, проверка «вход высокий ~150 мс» → `beep_enter_bootloader` (f2_short,f1) и переход в загрузчик. Если ранее был сигнал (`Flag_Had_Signal`), играет `beep_signal_lost` (f1,f2,f3) и ждёт 3×250 мс. Далее `setup_dshot`.
3. Определение DShot (`Bluejay.asm:585-631`): BB1 пробует DShot150 (25 МГц? — на BB1 24 МГц), все — DShot300, BB2/BB51 — DShot600 (на 48 МГц). Каждая попытка — 100 мс ожидания, критерий — счётчик `Rcp_Outside_Range_Cnt` обнулился (≥10 валидных кадров); иначе `init_no_signal` заново. DShot1200 не поддерживается. Тип линии (обычная/инверсная) определяется `detect_rcp_level` (50 одинаковых семплов, 25 мкс; `DShot.asm:38-54`).
4. `arming_begin` (`Bluejay.asm:633-655`): `beep_f1_short` (60.9 мс, 492.4 Гц — подтверждение обнаружения сигнала), ожидание `Rcp_Stop_Cnt >= 10` (нулевой газ ~10 тиков Timer2 ≈ 0.32 с при 24.5 МГц), `beep_f2_short` (66.3 мс, 661.5 Гц — подтверждение арминга).
5. `wait_for_start` (`Bluejay.asm:657-742`): цикл, в котором: сбрасывается `DShot_Cmd/Cnt`, счётчик beacon; каждые ~3 с проверяется beacon; при отсутствии pending-кадра формируется телеметрия 0 eRPM; вызывается `scheduler_run`; обрабатываются DShot-команды; при `Flag_Rcp_Stop` (нулевой газ/таймаут) — проверка `Rcp_Timeout_Cntd == 0` → `init_no_signal`; при появлении газа (`Flag_Rcp_Stop` снят) — `wait100ms` на глитч, если газ снова 0 — назад в цикл; затем проверка `Pgm_Safety_Arm` (если =1 и `Flag_Ext_Tele` не установлен — `beep_safety_no_arm` (f2_short,f1_short) и возврат в цикл); иначе `motor_start`.
6. `motor_start` (`Bluejay.asm:749-819`): `Set_MCU_Clk_48MHz` (BB2/BB51), масштабирование DShot-таймингов и telemetry; установка направления (`Flag_Motor_Dir_Rev` из `Flag_Pgm_Dir_Rev`, в bidir — из `Flag_Rcp_Dir_Rev`); `Pwm_Limit_Beg = Pgm_Startup_Power_Max`, `Pwm_Limit_By_Rpm = Pwm_Limit`, `Temp_Pwm_Level_Setpoint = Pwm_Limit_Beg`; `Flag_Startup_Phase=1`, `Flag_Initial_Run_Phase=1`, `Startup_Cnt=0`, `Initial_Run_Rot_Cntd=12`; начальная коммутация/тайминг; включение прерываний и run-цикл.
7. Выход из run-режима (`Bluejay.asm:1033-1135`):
   - нормальный останов (газ 0, `Flag_Rcp_Stop` установлен): снять питание, вернуть 24 МГц, сбросить флаги; если `Flag_Brake_On_Stop=1` — подождать ~100 мс (Rcp_Stop_Cnt ≥3) и затем включить все COM FET (brake), иначе сразу; вернуться в `wait_for_start` (без повторного 300-мс арминга и без повторного beep f2). При `Brake_On_Stop=0` — мотор свободно выбегает (FET выключены).
   - stall (сравнение zero-cross таймаут, мотор не успел раскрутиться): установить `Flag_Stall_Notify`; `Startup_Stall_Cnt++`; если <3 — `wait100ms` и `motor_start` повтор (с boosted startup power); если ≥3 — `beep_motor_stalled` (f3,f2,f1) и `arming_begin` (нужен новый ~300 мс нулевой газ и beep f1/f2).
   - таймаут сигнала в run (`Rcp_Timeout_Cntd == 0`): `exit_run_mode` → `wait_for_start` (мотор останавливается, но армин остаётся; при таймауте уже в `wait_for_start` — `init_no_signal`).
8. Звуки (`Fx.asm:96-129, 186-206, 221-250, 270-307`; частоты — `docs/current_research/16_procedural_audio/report.md` §4.4): `beep_f1_short` 492.4 Гц / 60.9 мс; `beep_f2_short` 661.5 Гц / 66.3 мс; `beep_signal_lost` f1,f2,f3; `beep_motor_stalled` f3,f2,f1; `beep_safety_no_arm` f2_short,f1_short; `beep_enter_bootloader` f2_short,f1; beacon — f4 (983.0 Гц) с `Beacon_Strength`; melody — 7 нот B4/E5/B4/F#5/E5/B5/B5 (492.4/661.5/492.4/733.5/661.5/983.0/983.0 Гц, ~1.04 с + паузы ~1.14 с) с `Beep_Strength`; DShot 1..5 → f1..f5 с `Beacon_Strength` (нормальная громкость возвращается после beep).

#### 4.4.2. Arming/таймауты в числах

- Тик Timer2: системная частота /12, 16-битный счёт (прерывание по переполнению) → при 24.5 МГц ≈ 32.1 мс, при 49 МГц ≈ 16.05 мс (комментарий в `Isrs.asm:512`: «every 32ms before arming and every 16 ms after arming (on 48MHz MCUs)»). В `wait_for_start` МКУ на 24.5 МГц (после `exit_run_mode` или старта), в полёте (после `motor_start`) — на 49 МГц.
- `Rcp_Timeout_Cntd` при каждом валидном DShot-кадре = 10 (`Isrs.asm:473`), декремент в `t2_int` (`Isrs.asm:523-536`); при нуле `Flag_Rcp_Stop=1`. Отсюда таймаут сигнала ≈ 10–11 тиков: **~0.32–0.36 с** при 24.5 МГц (ожидание/armed idle) и **~0.16–0.18 с** при 49 МГц (мотор вращается). Это не 250 мс из текущей модели/пресетов.
- Ожидание нулевого газа для арминга: `Rcp_Stop_Cnt >= 10` (`Bluejay.asm:647-651`) — тот же порядок ~0.32 с при 24.5 МГц (комментарий «~300ms»).
- Глитч-фильтр старта: `wait100ms` (`Bluejay.asm:726-731`) — минимальная задержка от появления газа до `motor_start` ~100 мс (в модели отсутствует).
- Потеря сигнала в `wait_for_start`: `Rcp_Timeout_Cntd==0` → `ljz init_no_signal` (`Bluejay.asm:719-720`): полный цикл поиска DShot (100 мс на попытку × 2–3) + `beep_signal_lost` + 3×250 мс; в run-режиме `run6_check_timeout`: `Rcp_Timeout_Cntd==0` → `exit_run_mode` немедленно (`Bluejay.asm:977-978`).

#### 4.4.3. Старт и RPM Power Protection

- `Pwm_Limit_Beg = Pgm_Startup_Power_Max` (8-битный предел ШИМ 0..255, клампится ≤80). Во время `Flag_Startup_Phase` (по коду — до `Startup_Cnt >= 24`, если процедура `evaluate_comparator_integrity` активна; см. оговорку §4.1) `set_pwm_limit` возвращает `Pwm_Limit_Beg`. После стартовой фазы идёт `Flag_Initial_Run_Phase` с `Initial_Run_Rot_Cntd = 12` (12 электрических оборотов, decrement в run6), затем `Flag_Motor_Started=1` и снимаются стартовые ограничения (`Bluejay.asm:906-955`).
- Минимальная стартовая мощность: в `t1_int` при `Flag_Initial_Run_Phase && !Flag_Motor_Started`: если старший байт 11-бит газа = 0 и младший байт (`Temp4`) меньше `Pgm_Startup_Power_Min` — поднять до min; затем добавить `Startup_Stall_Cnt * 40` к газу (boost при повторных попытках; ограничение 11 бит). `Startup_Stall_Cnt` инкрементируется в `exit_run_mode_on_timeout`, если `Flag_Motor_Running` не установлен, и сбрасывается при нормальном старте/стопе (в `arming_begin` =0) (`Isrs.asm:286-318`; `Bluejay.asm:1033-1107`).
- RPM Power Protection (`Low_Rpm_Pwr_Slope`, 0..13; 0=off) — в `set_pwm_limit_low_rpm` (`Power.asm:50-100`): при низких оборотах (`!Flag_High_Rpm`): если `Flag_Startup_Phase` → `Pwm_Limit_By_Rpm = Pwm_Limit_Beg`; иначе `limit = (255 / Comm_Period4x_H) * slope` (в `Flag_Initial_Run_Phase` берётся 127 вместо 255); если произведение > 0xFF → `Pwm_Limit_By_Rpm = 255`; иначе `limit = max(limit, Pwm_Limit_Beg)`. `Comm_Period4x` — время 4 коммутаций в тиках Timer2 (0.5 мкс при 24 МГц; на 49 МГц делится на 2 перед записью, т.е. тоже 0.5-мкс единицы). Значение `Pwm_Limit_By_Rpm` далее сравнивается с 8-битным газом и `Pwm_Limit` (температурный) в `t1_int` (`Isrs.asm:347-415`).
- Высокие обороты (`Flag_High_Rpm` выставляется при `Comm_Period4x_H < 2`, т.е. выше ~156k eRPM; `Timing.asm:219-224`): `set_pwm_limit_high_rpm` (`Power.asm:109-134`) сравнивает `Comm_Period4x` с 160 (BB2/BB51; комментарий «~510k erpm») или 228 (BB1; «~358k erpm») и инкрементирует/декрементирует `Pwm_Limit_By_Rpm` на 1, пытаясь удержать обороты около цели. Отдельной настройки `max_erpm` в прошивке нет.
- Важно: `Pwm_Limit` (температурный) и `Pwm_Limit_By_Rpm` — оба 8-битные пределы; реальный применённый ШИМ = минимум из газа, этих лимитов, с учётом разрядности. Никакого ограничения `d(duty)/dt` в прошивке нет; «провал при резком газе» — это следствие низкого `Pwm_Limit_By_Rpm` на низких оборотах (обратная зависимость от периода).

#### 4.4.4. Демодуляция (demag) и desync

- `wait_for_comm` (`Timing.asm:803-850`) обновляет метрику на каждой коммутации: `Demag_Detected_Metric = (7*old + (Flag_Demag_Detected ? 256 : 0)) / 8`, минимум 120 (clamp). `Flag_Demag_Detected` ставится по умолчанию в `comp_init` и сбрасывается при нормальном чтении компаратора; в стартовой/начальной фазе (`Flag_Initial_Run_Phase`) он принудительно сбрасывается (`Timing.asm:608-615`), т.е. демодуляция не учитывается в старте. `Demag_Detected_Metric_Max` хранит максимум.
- Порог `Demag_Pwr_Off_Thresh` из `Settings.asm:112-126`: `Pgm_Demag_Comp == 2 (Low)` → 160; `==3 (High)` → 130; иначе (1/Off) → 255 (никогда). При `metric >= thresh`: `Flag_Desync_Notify=1` и `All_Pwm_Fets_Off`/`Set_All_Pwm_Phases_Off` (снятие ШИМ). Коммутационные процедуры в `Commutation.asm` при следующей коммутации заново включают PWM-фазу (`Set_Pwm_Phase_*`, комментарии «Reapply power after a demag cut»), т.е. по коду срез действует до следующей коммутации, а не до следующего DShot-кадра (в wiki фраза «power is cut until next dshot frame arrives» — расхождение; см. §11).
- В EDT status-кадре (0x0E, шаг 1) уходят флаги: бит 7 — demag event, бит 6 — desync event, бит 5 — stall event; младшие 4 бита — `max_stress = (Demag_Detected_Metric_Max - 120) / 9` (0..15) (`Scheduler.asm:214-248`). Кадр 0x0C (stress/demag metric) каждые 2 шага планировщика содержит `Demag_Detected_Metric` (0..255).
- В `Timing.asm:367-388` есть `adjust_comm_timing`: при metric ≥130 timing +1, ≥160 +1 (максимум 5); но в v0.21.0 вызов `calc_new_wait_times` в run-цикле закомментирован (`Bluejay.asm:828-904`), поэтому фактическое действие автоподстройки timing на релизном hex не подтверждено (см. §11).

#### 4.4.5. Температурная защита

- `Pgm_Enable_Temp_Prot`: 0 = off, 1..7 = 80..140 °C (шаг 10 °C). `decode_settings` (`Settings.asm:127-163`) вычисляет `Temp_Prot_Limit` как порог младшего байта АЦП: база `TEMP_LIMIT_2S - TEMP_LIMIT_STEP = 49 - 9 = 40` для 2S+ (Vref 3.3 В) или `TEMP_LIMIT_1S - 9 = 92 - 9 = 83` для 1S (Vref 1.65 В), затем +9 на каждую ступень (9 = 10 °C, `Base.inc:321-325`). Для 2S+ 80 °C ≈ 49, 90 °C ≈ 58, …, 140 °C ≈ 103.
- Планировщик (`Scheduler.asm:106-201`): на чётных шагах (при 16-мс тике Timer2 — шаг 128 мс, полный цикл 1024 мс; на 24 МГц интервалы вдвое больше) при включённой защите и `ADC0L >= Temp_Prot_Limit` выставляет `Temp_Pwm_Level_Setpoint`: 200 (~78 %), затем на +4 отсчёта (≈+4.4 °C) → 150, +4 → 100, +4 → 50 (~20 %); на каждом нечётном шаге `Pwm_Limit` сдвигается на ±1 к setpoint (плавное изменение без скачков тока). Вне защиты setpoint остаётся 255 (полный). Пока `Flag_Initial_Run_Phase` активен, `Pwm_Limit` не поднимается выше `Pwm_Limit_Beg` — температурная защита работает и как ограничитель стартовой мощности (`Bluejay.asm:945-952`).
- Телеметрия температуры (EDT 0x02) снимается с АЦП при каждом шаге 7 (раз в цикл): для 2S+ — приблизительно `ADC0L + 20` при `ADC0H != 0`, иначе clamp; для 1S — `(ADC0L - 0x14)` при `ADC0H != 0`, иначе 0 (`Scheduler.asm:291-360`). Температура в прошивке не хранится как °C, а вычисляется из АЦП; в модели используется непрерывная температура `e->temp_c` — оценочное приближение.
- `Power Rating` (1S/2S+) влияет и на АЦП-опору, и на пороги; его нет в модели.

#### 4.4.6. Торможение, 3D (bidirectional), stall

- PWM всегда «damped light» (complementary PWM, рекуперативное торможение) — `Bluejay.asm:54`. `Braking_Strength` (0..255) масштабируется под разрядность ШИМ (`Settings.asm:167-203`) и задаёт максимальную скважность braking/damping PWM; `0xFF` → полное торможение (`Pwm_Braking_L=0xFF`). В модели `brake_strength` 0..1 не имеет прямого соответствия из-за разрядности/масштаба.
- `Brake_On_Stop=0` (дефолт): при газе 0 в run-режиме мотор немедленно останавливается (питание снято), задержки нет. `Brake_On_Stop=1`: ждёт ~100 мс (3 тика `Rcp_Stop_Cnt`) и затем включает все COM FET, удерживая торможение (`Bluejay.asm:965-973, 1126-1135`).
- Bidirectional/3D (`Flag_Pgm_Bidir`, направление `Flag_Pgm_Dir_Rev`/`Flag_Rcp_Dir_Rev`): в run-режиме при несовпадении направления включается `Flag_Dir_Change_Brake`, `Pwm_Limit_By_Rpm = Pwm_Limit_Beg`, торможение идёт до `Comm_Period4x_H >= 0x40` (комментарий «~5000 erpm»), затем меняется направление, ставится `Flag_Initial_Run_Phase` и `Initial_Run_Rot_Cntd = 18`, и мотор раскручивается в обратную сторону (`Bluejay.asm:980-1024`). Release notes v0.21.0 предупреждают: «3d mode appears to be having performance issues … use of 3d mode cannot be advised».
- Таймаут zero-cross / desync в run-режиме: `evaluate_comparator_integrity` → `exit_run_mode_on_timeout` → `Startup_Stall_Cnt++` и повтор старта (до 3 раз), затем stall-beep и переарм (`Timing.asm:771-794`; `Bluejay.asm:1033-1107`) — при условии активности этой процедуры (оговорка §4.1).

#### 4.4.7. Таймаут сигнала и beacon

- Таймаут: см. §4.4.2; в `wait_for_start` по нулю счётчика — `init_no_signal` (полный сброс состояния, `beep_signal_lost` f1,f2,f3, ожидание 3×250 мс, повторный поиск DShot и арм-последовательность). В run-режиме — `exit_run_mode` (мотор останавливается, возврат в `wait_for_start` без beep; повторный запуск по газу возможен без нового 300 мс ожидания, но `Flag_Ext_Tele` при этом сбрасывается, если не turtle reverse — значит EDT safety arm потребует снова включить EDT командой 13).
- Beacon (`Bluejay.asm:667-708`; `Fx.asm:221-250`): только в `wait_for_start_loop` (armed, газ 0, DShot-кадры идут). `Timer2_X` инкрементируется в `t2_int` каждый тик (~32.1 мс при 24.5 МГц); при накоплении ≥94 тиков (~3 с) он сбрасывается, `Beacon_Delay_Cnt++`; пороги 20/40/100/200 (~60/121/302/604 с ≈ 1/2/5/10 мин); при `Beacon_Delay_Cnt >= порог` — `dec Beacon_Delay_Cnt` (чтобы повторять каждые ~3 с) и `beacon_beep(4)` (тон f4, 983.0 Гц, `Beacon_Strength`), предварительно `switch_power_off`. Опция 5 (`Infinite`) сбрасывает счётчик и не пикает. Вне `wait_for_start` (до арминга/в `init_no_signal`/при вращении) beacon не работает. Важное отличие от `bluejay_emulation.md` §3.4: beacon привязан к «armed + нулевой газ», а не к таймауту DShot-сигнала; при реальной потере DShot-кадров (failsafe FC перестал слать DShot) ESC уходит в `init_no_signal` и beacon не звучит, пока нет DShot-кадров.

#### 4.4.8. Телеметрия eRPM и EDT

- Ответ телеметрии отправляется только при инверсном DShot (`Flag_Rcp_DShot_Inverted`, т.е. bidirectional DShot): `Isrs.asm:476`; старт ответа — после `DShot_GCR_Start_Delay` (`Macros.asm:30-56`: ~5 мкс/16 мкс внутренней задержки, комментарий «~30 us after receiving DShot cmd»); скорость ответа = 1.25× битрейта DShot (`Set_DShot_Tlm_Bitrate 187500/375000/750000` для 150/300/600k; `Bluejay.asm:591,607,621`); кодирование 4b/5b GCR + дифференциальное 21 бит.
- eRPM-кадр: 12-битное поле `eee mmmmmmmmm` (3 бита экспоненты, 9 бит мантиссы; нормализация с bit8=1 для e>0) + 4 бита инверсной CRC; `e-period [мкс] = Tlm_Data_L/H` вычисляется как `Comm_Period4x * 3/4` (6 коммутаций по 0.5 мкс) с поправкой на ~489 нс Timer2; `eRPM = 60e6 / period`; period=0 → 0x0FFF invalid; кодирование `dshot_12bit_encode` (`DShot.asm:231-440`). В модели кодирование/декодирование вынесено в `pt_codec.c` и соответствует формату Betaflight/спецификации, но модель обновляет `telemetry_field12/frame16` на каждом тике `pt_esc_step` (8 кГц), а не по запросу/DShot-кадру (см. §4.5).
- EDT (`Flag_Ext_Tele`, runtime): DShot-команда 13 (6×) → `Ext_Telemetry_H=0x0E, L=0x00` (ответ-подтверждение state/event 0), `Flag_Ext_Tele=1`; команда 14 (6×) → `0x0E/0xFF`, `Flag_Ext_Tele=0`; при старте флаг очищен (`Bluejay.asm:575-576`), при выходе из run-режима очищается, кроме `Flag_User_Reverse_Requested` (turtle) (`Bluejay.asm:1092-1120`). В EEPROM не хранится.
- Кадры EDT в v0.21 (только эти; напряжения 0x04 и тока 0x06 **нет** — нет датчиков): 0x02 температура (°C, приближённо из АЦП), 0x08 debug1 (константа `0x88`), 0x0A debug2 (константа `0xAA`), 0x0C stress/demag metric (`Demag_Detected_Metric`), 0x0E status (биты 7/6/5 = demag/desync/stall event, биты 3..0 = max stress 0..15; бит 4 не используется). Планировщик (`Scheduler.asm`) на шагах цикла (8 шагов; комментарий — шаг 128 мс, цикл 1024 мс при 16-мс прерывании Timer2) выставляет `Ext_Telemetry_H/L`: чётные шаги — 0x0C; шаг 1 — 0x0E status; шаг 3 — 0x08; шаг 5 — 0x0A; шаг 7 — 0x02 температура. Когда `Ext_Telemetry_H != 0`, `dshot_tlm_create_packet` отправляет вместо eRPM EDT-кадр и обнуляет `Ext_Telemetry_H` (`DShot.asm:286-310`). При запросе телеметрии в момент, когда EDT-кадр готов, eRPM-кадр пропускается; в среднем EDT-кадр вклинивается в поток eRPM (при 1 кадре на шаг ~128 мс при 49 МГц). Точная частота ответов зависит от DShot-потока и момента вызова `dshot_tlm_create_packet` (`wait_for_start` / `Wait_For_Timer3` в `Macros.asm:70-82`).
- `Pgm_Safety_Arm` (configurator `FORCE_EDT_ARM`): при 1 мотор не стартует без `Flag_Ext_Tele` (EDT handshake) — см. §4.4.1.

#### 4.4.9. PWM-разрядность и частота

- `PWM_BITS_H = 2 + IS_MCU_48MHZ - PWM_CENTERED - PWM_FREQ` (`Bluejay.asm:143-146`; `PWM_8_BIT..PWM_11_BIT = 0..3` в `Enums.asm:42-50`). При BB2/BB51 (IS_MCU_48MHZ=1), `PWM_CENTERED=1` (deadtime>0), 24/48/96 кГц → 10/9/8 бит (1000/500/250 шагов); при deadtime=0 (нецентрированная ШИМ) → 11/10/9 бит (2000/1000/500). На BB1 (IS_MCU_48MHZ=0) значения на 1 бит ниже. Это не настройка, а отличающийся `.hex`-файл прошивки; `Pwm_Freq` в EEPROM (0x0A) — только отображение. Модель же задаёт `pwm_khz` и `dither` в `pt_esc_desc` и реализует 11-битный dither-аккумулятор (`pt_esc.c:108-137`), которого в v0.21 нет.

### 4.5. Соответствие текущей модели (`pt_esc.c`, `pt_world.c`, `pt_esc_desc`)

Сводка расхождений с конкретными `file:line`; «модель» — текущий код ветки `esc_simulation_bluejay` (коммит `d7596a9`).

| # | Аспект | Прошивка Bluejay v0.21.0 (источник) | Модель сейчас | Расхождение/последствие |
|---|---|---|---|---|
| 1 | Набор настроек | 19 реальных полей + мелодия 128 Б (§4.2; `src/Modules/Settings.asm:31-76`; `src/Bluejay.asm:357-407`) | `pt_esc_desc` (`include/mt_api/core_powertrain.h:288-316`): pwm_khz, timing, demag, direction, dither, brake_on_stop, bidirectional_telemetry, edt_enable, edt_div, startup_duty_min/max/ramp, rpm_power_slope, brake_strength, temp_prot_c, dshot_timeout_ms, arm_time_ms, idle_duty, rds_on_ohm, sw_loss, max_erpm, thermal_*, temp_init, v_brownout | Нет `beep_strength`, `beacon_strength`, `beacon_delay`, `power_rating`, `safety_arm`, `led_control`, мелодии; есть модельные поля (`dither`, `edt_div`, `dshot_timeout_ms`, `arm_time_ms`, `idle_duty`, `max_erpm`, `startup_ramp_s`), которых в EEPROM Bluejay нет. Кодировки enum сдвинуты: timing 0..4 vs 1..5, demag 0..2 vs 1..3, direction 0..3 vs 1..4, temp_prot °C vs enum 0..7, brake_strength 0..1 vs 0..255, rpm slope float vs int 0..13 |
| 2 | DShot-команды | 1..5 beep сразу (1 кадр); 7/8/9/10/12/13/14/20/21 — 6×; 12 сохраняет direction/bidir и перезаписывает EEPROM; 13/14 — runtime EDT + ответ 0x0E00/0x0EFF; 20/21 — direction от `Pgm_Direction` + turtle reverse; 6 не реализована; 32/33 нет (`DShot.asm:58-216`; `Enums.asm:53-69`) | `pt_esc.c:16-52` (`esc_execute_cmd`): 1..5 не обрабатываются (default no-op); 12 no-op; 13/14 меняют `desc.edt_enable`; 20/21 приравнены к 7/8; 9/10 меняют `desc.direction`; 32/33 обрабатываются (`pt_esc.c:42-47`); все команды требуют 6 повторов (`pt_esc.c:83-97`); исполняются в `IDLE/DISARMED` (`pt_esc.c:90-93`), прошивка — только в `wait_for_start` (armed, газ 0) | Нет сохранения настроек по команде 12; неверная семантика direction/3D/EDT; нет событий звука BEEP1..5/сигнала; поддержаны несуществующие команды 32/33; beep 1..5 в модели требуют 6× и не звучат |
| 3 | Arming | Обнаружение DShot (перебор 150/300/600), `beep_f1_short`, ожидание нулевого газа ~10 тиков Timer2 (~0.32 с), `beep_f2_short`, затем `wait_for_start`; при газе >0 — `wait100ms` глитч-фильтр; опционально safety arm по EDT (`Bluejay.asm:585-742`) | `pt_esc.c:221-230` — 300 мс нулевого газа по валидным кадрам (`arm_time_ms`), сразу `armed=1`; нет `beep_f1_short/f2_short`, нет 100 мс глитч-фильтра, нет EDT safety arm, нет отдельной фазы обнаружения DShot/таймаута переарминга | При газе, поданном сразу после арминга, модель стартует на 100 мс раньше прошивки; safety arm/EDT handshake не воспроизводится; при `esc_enable=0` модель принудительно сбрасывает `armed` (`pt_world.c:696-705`) — в прошивке такого понятия нет (это симуляторный disarm) |
| 4 | Таймаут сигнала | 10 тиков Timer2: ~0.32 с при 24.5 МГц (idle) и ~0.16 с при 49 МГц (run); в idle — `init_no_signal` + `beep_signal_lost` + 3×250 мс + повторный поиск/арм; в run — `exit_run_mode` → `wait_for_start` (`Isrs.asm:473, 523-536`; `Bluejay.asm:719-720, 977-978`) | `pt_esc.c:232-246`: `dshot_timeout_ms=250` (пресеты), при превышении `armed=0`, `SIGNAL_LOST`; нет разницы 24/49 МГц, нет beep/перезапуска DShot-детекта, при возврате кадров сразу `IDLE` | Таймаут модели (250 мс) не совпадает с ~0.32/0.16 с; потеря сигнала в модели сбрасывает armed навсегда до 300 мс нуля, в прошивке после `init_no_signal` требуется снова арм-последовательность, а после `exit_run_mode` (при вращении) — нет |
| 5 | Стартовая фаза | `Flag_Startup_Phase` (по коду до 24 коммутаций) + `Flag_Initial_Run_Phase` (12 электрических оборотов); `Pwm_Limit_Beg = max startup power` (8-битный предел ШИМ, ≤80); min startup power — floor газа (младший байт) + `Startup_Stall_Cnt*40`; при >3 неудачах stall-beep и переарм (`Bluejay.asm:761-808, 906-955`; `Isrs.asm:286-318`; `Bluejay.asm:1033-1107`) | `pt_esc.c:321-357`: open-loop рампа 120→500 Гц за `startup_ramp_s` (0.08 с), `startup_duty_min/max` (0.08/0.22 в пресетах), `spin_ok` по 0.5*omega_target, 3 попытки, boost `duty_start *= 1+0.3*attempts`, `PT_FAULT_STALL` | Модель не соответствует механике прошивки: другой закон старта (рампа частоты вместо предела ШИМ/коммутаций), другие числа (0.08/0.22 доли vs 21/5 raw), нет 12 оборотов initial run, нет floor/boost +40, нет отдельного stall-beep/переарма; поведение «жёсткий старт/залипание» будет отличаться |
| 6 | RPM Power Protection | Прямой предел ШИМ: `limit = (255 или 127 в initial run) / Comm_Period4x_H * slope`, clamp `[Pwm_Limit_Beg, 255]`, slope 0=off; на высоких оборотах отдельный лимитер ±1 к `Pwm_Limit_By_Rpm` вокруг `Comm_Period4x = 160` (BB2/BB51) / 228 (BB1) (`Power.asm:50-134`) | `pt_esc.c:382-391`: ограничение скорости изменения скважности `max |Δduty| = 200*(slope+1)/13 * dt`, `rpm_power_slope` float (9.0 в пресетах) | Принципиально другой алгоритм; текущая модель даёт «провал»/плавность иначе; значения slope надо перекалибровать/переписать; при этом формула прошивки даёт гораздо более сильное ограничение на низких оборотах (например, H=100/slope 9: 255/100*9 ≈ 22 из 255 ≈ 9 % ШИМ) |
| 7 | Высокие обороты / `max_erpm` | Настройки `max_erpm` нет; `Flag_High_Rpm` при `Comm_Period4x_H < 2` (~156k eRPM); лимитер целится в ~510k eRPM (BB2/BB51) / ~358k (BB1) (`Timing.asm:219-224`; `Power.asm:109-134`) | `pt_esc.c:392-404`: при `|erpm| > max_erpm` скважность умножается на `max_erpm/erpm`; значения пресетов 250000/400000/700000 (`drone_5_racing.json:111-114`, `drone_tinywhoop_75.json:115-118`) | `max_erpm` — модельный параметр, не настройка Bluejay; 700k у tinywhoop выше реального потолка BB2 (~510k) и не подтверждено; нужно либо пересчитать как модельный предел, либо реализовать лимитер прошивки |
| 8 | Демодуляция | Целочисленная метрика `(7*m + (demag?256:0))/8`, floor 120, 0..255; пороги Off 255 / Low 160 / High 130; при превышении снятие ШИМ и `Flag_Desync_Notify`, питание возвращается на следующей коммутации; max-метрика → EDT status/stress (`Timing.asm:803-850`; `Settings.asm:112-126`; `Scheduler.asm:214-248`; `Commutation.asm:62-185`) | `pt_world.c:746-761`: физическая метрика `t_demag / T_window`, `t_demag = L*|I|/(V_bus+|E|)`; `pt_esc.c:257-283`: пороги 1.0 (Off), 0.95 (Low), 0.75 (High); `demag_cut` сбрасывается при приёме DShot-кадра (`pt_esc.c:80`) | Другая метрика/единицы/пороги; модель не воспроизводит поведение прошивки (накопление, floor 120, срез до следующей коммутации, статусные биты EDT); физическая метрика полезна для физики, но должна быть отделена от firmware-метрики или откалибрована |
| 9 | Температурная защита | Discrete: enum 0 off / 1..7 = 80..140 °C; ADC-пороги (49 + 9*(n-1) для 2S+; 92 + 9*(n-1) для 1S); setpoint 200/150/100/50 обновляется на чётных шагах, `Pwm_Limit` ±1 на нечётных; действует как стартовый лимит до конца initial run; дефолт off; зависит от `Power Rating` (`Settings.asm:127-163`; `Scheduler.asm:106-201`; `Bluejay.asm:945-952`) | `pt_esc.c:285-292`: линейный `temp_mult = 1 - (T - temp_prot_c)/10`, clamp 0..1, fault при `> temp_prot_c+10`; пресеты `temp_prot_c=120.0` (включено) | Нет ступенчатой логики, нет slew ±1, нет `Power Rating`, дефолт модели (120 °C включено) расходится с дефолтом прошивки (off); температура модели — непрерывная, прошивки — ADC-оценка |
| 10 | Торможение / Brake on stop | PWM всегда damped light; `Braking_Strength` 0..255 (масштаб под разрядность); `Brake_On_Stop=1` — через ~100 мс после стопа включить все COM FET; дефолт 0 (`Bluejay.asm:54, 965-973, 1126-1135`; `Settings.asm:167-203`) | `pt_esc.c:411-440`: отдельное состояние `BRAKE` с `duty_target=0` и ожиданием `|ω|<40`, затем `IDLE`; `brake_strength` 0..1 в модели не применяется в формуле момента (сохранён только в desc) | Модель не воспроизводит damped light/braking strength и 100-мс задержку `Brake_On_Stop`; при `brake_on_stop=0` прошивка просто выключает FET, модель держит состояние BRAKE и ждёт omega<40; нужно упростить/привести к прошивке |
| 11 | 3D / bidirectional | При смене направления торможение до `Comm_Period4x_H >= 0x40` (~5000 eRPM), затем смена направления и `Initial_Run_Rot_Cntd=18`; команды 9/10/20/21; в v0.21 3D не рекомендуется (`Bluejay.asm:980-1024`; release notes) | `pt_esc.c:312-314, 372-380, 418-438`: переключение при `throttle_norm < 0`, BRAKE до `|ω| < 40 рад/с` (~382 об/мин), `STARTUP`; `turtle_mode` инвертирует кадр в `pt_world.c:712-729` | Порог скорости (~5000 eRPM vs 40 рад/с), число оборотов после реверса (18 vs нет), семантика `turtle_mode` (в прошивке — команды 20/21 и `Flag_User_Reverse_Requested`); `PT_DIR_BIDIR_REVERSED` и `direction` — модель |
| 12 | Телеметрия/EDT | Runtime EDT по команде 13/14; 5 типов кадров (0x02/0x08/0x0A/0x0C/0x0E), планировщик 8 шагов; ответ 0x0E00/0x0EFF; нет 0x04/0x06; обновление кадра по запросу/DShot, eRPM-период из `Comm_Period4x` (`DShot.asm:231-348`; `Scheduler.asm`; `Isrs.asm:476`) | `pt_esc.c:139-159`: только кадр температуры 0x02 с делителем `edt_div` по фазе `edt_phase` на каждом 8-кГц тике; `edt_enable` — поле desc (не runtime-команда), сбрасывается только `pt_reset`; `telemetry_frame16` обновляется каждый тик; типы 0x04/0x06/0x08/0x0A/0x0C/0x0E объявлены в заголовке (`core_powertrain.h:116-124`), но не формируются (кроме 0x02) | Нет handshake/статуса/stress/debug кадров, нет расписания; `edt_div` и «температура каждый N-й тик» не соответствуют прошивке; `telemetry_field12` не привязан к DShot-запросу; для Betaflight-совместимого EDT нужны все 5 кадров и ответ 0x0E00/0x0EFF |
| 13 | Ограничение тока | Нет измерения/ограничения тока в Bluejay (нет шунта/АЦП тока); только температура/brownout/высокие обороты (wiki «Setup»; исходники) | `pt_internal.h:64` `PT_ESC_CURRENT_LIMIT_A 60.0f`; `pt_world.c:808-925` ограничивает ток ESC 60 А и АКБ через снижение скважности; `bt_*` лимиты | Не ошибка симулятора (защита от взрыва модели), но это **не поведение Bluejay**; нужно явно задокументировать в отчёте/UI как «лимит симулятора»; `esc_current_limit_a` задаётся пресетом (`powertrain_limits`), не путать с настройкой ESC |
| 14 | `pole_pairs` в ESC | Число пар полюсов — свойство мотора, прошивка оперирует электрическим периодом; старт/скорость не завязаны на фиксированное 7 | `pt_esc.c:105, 273-274, 294, 338`: `PT_DEFAULT_POLE_PAIRS` (=7, `core_powertrain.h:57`) в `erpm_meas` (перезаписывается в `pt_world.c:763`), пороге `low_w` и целевом `omega_target` старта; `pt_world.c` использует реальные `pole_pairs` в других местах (`pt_world.c:743-745`) | Для 3" cinewhoop и tinywhoop (`pole_pairs=6`, `presets/drone_3_cinewhoop.json:109-112`, `presets/drone_tinywhoop_75.json:109-112`) пороги старта/desync в `pt_esc` смещены на 7/6 ≈ +16.7 %; нужно передавать `pole_pairs` в ESC-модель |
| 15 | PWM-разрядность/dither | Частота — вариант сборки; разрядность `2+IS_MCU_48MHZ-PWM_CENTERED-PWM_FREQ`; dither удалён (`Bluejay.asm:132-146`; release notes) | `pt_esc.c:108-137`: nbits 10/9/8 по `pwm_khz` независимо от MCU/deadtime/centered; dither-аккумулятор 11 бит при `dither=1`; в пресетах `dither=1` | Модель «включает» несуществующую в 0.21 функцию dither и игнорирует deadtime/MCU; для модели 5-дюймовых (BB2, deadtime>0) 10/9/8 совпадает случайно, но при deadtime=0/BB1 — нет |
| 16 | `pt_hash`/детерминизм | — | `pt_world.c:1123-1180`: в хеш входят состояние/armed/fault/reverse/throttle/CMD/скважность/dither/таймеры/attempts/desync/demag/temp/telemetry/duty_target/last_cmd/cmd_repeat/desc.direction/edt_enable/bidirectional/edt_phase; не входят новые поля (если добавить) и `telemetry_frame16` (производное от field12) | При добавлении настроек ESC и новых состояний (beep, beacon, EDT frame, pole_pairs) нужно расширить хеш (иначе два разных состояния дадут одинаковый хеш); при этом сохранение старых golden-хешей потребует версии/ADR |

Вывод по п. 3 задания: модель — **поведенческая аппроксимация**, а не точная эмуляция v0.21; для игрового эффекта она покрывает основные явления (старт, desync, температура, 3D, телеметрия), но алгоритмы RPM Power Protection, демодуляции, старта, arming/таймаута, торможения/3D и EDT расходятся с прошивкой. `bluejay_emulation.md` (архив) содержит ошибки/непроверенные места: «Bidirectional DShot — настройка», «EDT voltage/current опционально» (в 0.21 их нет), «dither on/off» (удалён), «Default 250 мс timeout» (не 250), «beacon по потере сигнала» (фактически только armed + нулевой газ), «demag power cut until next DShot frame» (по коду — до следующей коммутации), «RPM protection = ограничение d(duty)/dt» (фактически предел ШИМ по периоду) — архив не редактируется, поэтому изменения нужно оформлять в новой документации/ADR.

### 4.6. «На каждый мотор свой регулятор»: что уже есть и чего не хватает

**Что уже есть (проверено):**
- `pt_desc.esc[PT_MAX_MOTORS]` — массив из 4 независимых `pt_esc_desc` (`include/mt_api/core_powertrain.h:492-494`); `pt_desc.motor[4]`, `pt_desc.prop[4]` — тоже per-motor.
- `pt_world_s.esc[4]` — 4 независимых `pt_esc` (`src/core/powertrain/pt_internal.h:121-127`), каждый инициализируется своим `d->esc[i]` в `pt_reset` (`pt_world.c:287-290`).
- Вход — 4 отдельных DShot-кадра `pt_in.dshot[4]` + битмаска `dshot_valid` (и `turtle_mode[4]`) (`core_powertrain.h:505-510`); приём независимый по каждому ESC в цикле `pt_world.c:707-732`.
- Шаг ESC, демодуляционная метрика, потери/тепло — независимы по i (`pt_world.c:737-775`, `975-992`), у каждого ESC своё состояние FSM, температуры, `demag_metric`, `dither_acc`, телеметрия (`pt_esc` в `core_powertrain.h:318-358`).
- Телеметрия отдаётся на мотор: `pt_out.esc_telem_frame[4]`, `pt_out.esc_state[4]`, `esc_fault[4]`, `esc_temp_c[4]` (`core_powertrain.h:521-537`); `pt_hash` включает состояние каждого ESC (`pt_world.c:1145-1178`).
- В `pt_world.c:775-806` шина общая для всех (как в реальном 4-в-1 ESC/AIO), но каждый ESC получает собственную скважность/ток/тепло.

**Чего не хватает для полноценной независимой эмуляции 4 Bluejay:**
1. **Индивидуальные настройки в пресетах:** сейчас в каждом из 6 пресетов 4 записи `esc` идентичны (например, `presets/drone_5_freestyle.json:111-114`; отличаются только классовые `max_erpm`/электрика у tinywhoop — `presets/drone_tinywhoop_75.json:115-118`). Требование «на каждый мотор эмулировался свой регулятор» структурно выполнено, но данных для разных настроек нет — нужен per-motor JSON/override (см. §6.1) и применение к `pt_desc.esc[i]` / приватному расширению.
2. **Полнота настроек Bluejay в модели:** см. §4.5 №1 — отсутствуют beep/beacon/melody/power rating/safety arm/LED; кодировки не совпадают с EEPROM; при хранении JSON лучше использовать EEPROM-кодировку Bluejay (1..5, 1..3, 1..4, 0..7, 0..255, 0..13, 0..80) и конвертировать в поля модели на границе.
3. **`pole_pairs`:** `pt_esc.c` жёстко зашивает `PT_DEFAULT_POLE_PAIRS` в стартовых порогах и `erpm_meas`; для 6-парных моторов (3", tinywhoop) это ошибка. Нужно передавать `pole_pairs` из `pt_motor_desc` в `pt_esc` (например, через `pt_esc_set_operating_point`/`pt_esc_step_ex` или поле desc) — без изменения ABI это можно сделать приватным полем/сеттером; альтернативно вычислять `omega_target` через `f_e` (электрическая частота), а не через 7 пар.
4. **Звук на каждый ESC:** сейчас модель не выдаёт события «beep/мелодия/beacon/stall beep» в `pt_out`; `audio_synth` (RESEARCH-16) уже умеет синтезировать Bluejay-мелодию/beacon/писки, но ему нужны события от `core_powertrain`/`audio` с номером ESC и типом. Нужен приватный канал событий (очередь/маска событий в `pt_out` или функция `pt_world_poll_esc_events`) без ломания `mt_api` (или append-only ADR).
5. **DShot-команды и сохранение:** `pt_esc` должен различать runtime-флаги (`Flag_Pgm_Dir_Rev`, `Flag_Pgm_Bidir`, `Flag_Ext_Tele`) и EEPROM-значения (`desc.direction` и т.п.); команда 12 должна сообщать приложению, что нужно сохранить direction/bidir в JSON конкретного ESC (если пользователь/FC их менял). Сейчас `desc.direction` мутируется командами без сохранения; `save` — no-op.
6. **EDT/телеметрия:** нужен планировщик EDT на ESC (8 шагов, 5 типов кадров, ответ 0x0E00/0x0EFF), привязка выдачи телеметрии к DShot-кадру (а не к тику 8 кГц), отдельный runtime-флаг EDT на каждый ESC, поддержка `Pgm_Safety_Arm` (EDT handshake). Сейчас `edt_enable` — поле desc, общий шаблон для всех, а `pt_esc_step` обновляет телеметрию на каждом тике.
7. **Индивидуальное состояние DShot/сигнала:** `pt_in.dshot[4]`/`dshot_valid` уже независимы, но `pt_world` применяет `esc_enable` ко всем ESC сразу (`pt_world.c:696-705`); для «свой регулятор на мотор» нужно сохранить независимость (не сбрасывать все ESC при ошибке одного), а также отдельные `demag_cut`, `armed`, `reverse`, `temp_c`, `telemetry`, `beacon/beep` таймеры — сейчас они уже в `pt_esc`, но новые поля надо добавить per-ESC.
8. **Проверка независимости в тестах:** unit-тест, что изменение настроек/состояния ESC #2 (направление, demag, температура, EDT, ошибка CRC) не меняет состояния и телеметрию ESC #0,#1,#3; `pt_hash` меняется только при реальном изменении.

## 5. Математика и алгоритмы

### 5.1. RPM Power Protection (низкие обороты)

Из `src/Modules/Power.asm:50-100` (обозначения: `H = Comm_Period4x_H` — старший байт времени 4 коммутаций в единицах 0.5 мкс при 24 МГц (на 49 МГц измеренное время делится на 2 перед записью, `Timing.asm:67-73`), `s = Low_Rpm_Pwr_Slope` 0..13, `B = Pwm_Limit_Beg` = max startup power, кламп ≤80):

```
if Flag_Startup_Phase: Pwm_Limit_By_Rpm = B
elif s == 0:           Pwm_Limit_By_Rpm = 255            # защита выключена
elif H == 0:           Pwm_Limit_By_Rpm = 255            # защита от деления на 0
else:
    C = 255 if !Flag_Initial_Run_Phase else 127
    prod = (C / H) * s            # целочисленно, 8-бит mul; если переполнение (>0xFF) -> 255
    Pwm_Limit_By_Rpm = clamp(max(prod, B), 0, 255)
```

Высокие обороты (`Flag_High_Rpm`: `H < 2`, `Timing.asm:219-224`):
```
target = 160 (BB2/BB51) или 228 (BB1)     # Comm_Period4x_L в тех же тиках
if Comm_Period4x < target: Pwm_Limit_By_Rpm++  (если не 0)
else:                      Pwm_Limit_By_Rpm--
```
Пример (модель, оценка): при `H=100` (`Comm_Period4x ≈ 25 600` тиков = 12.8 мс на 4 коммутации → период эл. ≈ 19.2 мс → ~3120 eRPM), `s=9`, не старт: `255/100*9 = 22` (≈8.6 % ШИМ). При `H=10` (≈31k eRPM): `229` (≈90 %). Это плавный «провал» на низких оборотах, а не ограничение производной.

Для модели: формула переводится в `float` без потери смысла: `limit = clamp(max(min(1, (255 or 127)/H * s / 255), B/255), 0, 1)`, где `H` вычисляется из `f_e` (электрической частоты) и `dt`/периода; либо в целых, чтобы сохранить детерминизм (рекомендуется целочисленная арифметика с фиксированной шкалой, как в прошивке, и пересчёт в момент изменения периода, а не каждый тик).

### 5.2. Метрика демодуляции

Из `Timing.asm:803-850` (8-битная целочисленная):
```
m = ((7 * m) + (demag_event ? 256 : 0)) >> 3   # old*7/8 + 32 при событии, old*7/8 иначе
m = max(m, 120)                                 # floor
m_max = max(m_max, m)
if m >= thresh: снять ШИМ; Flag_Desync_Notify = 1
```
`thresh = 255 (Off) / 160 (Low) / 130 (High)` (`Settings.asm:112-126`). `demag_event` = `Flag_Demag_Detected` (в старте/initial run принудительно 0, `Timing.asm:608-615`). Устойчивое значение при постоянных demag-событиях: `m → 256`; при отсутствии — быстро падает до floor 120 (за ~35 событий). `status` EDT: `max_stress = clamp((m_max - 120) / 9, 0, 15)`.

### 5.3. Температурная защита (АЦП → setpoint → PWM)

```
# 2S+ (Power Rating = 2): Temp_Prot_Limit = 49 + 9*(n - 1), n=1..7 (80..140 °C)
# 1S  (Power Rating = 1): Temp_Prot_Limit = 92 + 9*(n - 1)
if ADC0L >= limit:      setpoint = 200
if ADC0L >= limit + 4:  setpoint = 150
if ADC0L >= limit + 8:  setpoint = 100
if ADC0L >= limit + 12: setpoint = 50
# на каждом нечётном шаге: Pwm_Limit += sign(setpoint - Pwm_Limit)
```
(9 отсчётов ≈ 10 °C; полшага = 4 отсчёта ≈ 4.4 °C; `Scheduler.asm:132-152`.)

### 5.4. Тайминги и телеметрия

- `Timer2` (переполнение, системная частота/12): `T_tick = 65536*12/f_sys`; для 24.5 МГц ≈ **32.1 мс**, для 49 МГц ≈ **16.05 мс**. Таймаут DShot = 10 тиков → **~0.321 с / ~0.161 с**; арм-ожидание нуля = 10 тиков `Rcp_Stop_Cnt` → ~0.32 с; beacon-квант = 94 тика → 3.02 с (24.5 МГц); пороги 20/40/100/200 → ~60.4/120.8/301.9/603.8 с.
- `Comm_Period4x` в единицах 0.5 мкс (24 МГц-эквивалент); `eRPM = 60 / (Comm_Period4x * 0.5e-6 * 1.5)`? Проверка: 4 коммутации = 4/6 электрического оборота; `Comm_Period4x * 0.5 мкс` = время 4 коммутаций; период электрический = `Comm_Period4x * 0.5 * 6/4 = 0.75 * Comm_Period4x мкс`; `eRPM = 60e6 / (0.75 * Comm_Period4x) = 80e6 / Comm_Period4x`. В прошивке: `Comm_Period3x = 3/4 * Comm_Period4x` (в тиках), `Tlm_Data = Comm_Period3x - 4*Comm_Period4x_H` (поправка на ~489 нс Timer2) → значение в мкс, затем 12-битное нормализованное кодирование `<eee><m9>` (`m << e = период`), `eRPM = 60e6 / period` (`DShot.asm:246-284, 350-440`). Курьёз: в коде вычитается `4*Comm_Period4x_H` (поправка на 4 тика? комментарий: «Timer2 ticks are ~489ns (not 500ns)»); модель использует `erpm = omega * pp * 60 / 2π` — для телеҗметрии это допустимо как физическая величина, но при воспроизведении firmware-кадра нужно учитывать квантование/округление.
- `dshot_12bit_encode`: для `period` (16-бит, мкс) находит старший бит в `Tlm_Data_H` (биты 7..1) и сдвигает мантиссу влево, выставляя код экспоненты `0x03,0x05,0x07,0x09,0x0B,0x0D,0x0F` (бит 8 = 1, экспонента 1..7); если `Tlm_Data_H == 0` — 12-бит значение как есть (e=0); `0xFFF` — invalid. Соответствует стандартному DShot-формату, который декодирует Betaflight (`value = (value & 0x1FF) << ((value & 0xFE00) >> 9)`; `dshot_telemetry.c`/`dshot.h`, Betaflight 4.5.1). Проверка конкретного примера из `bluejay_emulation.md`: 210 000 eRPM → период 285.71 мкс → код `e=0,m=286` даёт 209 790 eRPM (ошибка ~0.1 %) — арифметика верна (проверено).
- EDT: `Ext_Telemetry` — 12 бит (`type<<8 | value`), 4-bit CRC = `~(v ^ (v>>4) ^ (v>>8)) & 0xF`? В `DShot.asm:315-320`: `swap A; xrl A, Tlm_Data_L; xrl A, Tlm_Data_H; cpl A; &0xF` — инверсная CRC (как у BLHeli_S для телеметрии). В `include/mt_api/core_powertrain.h` комментарий у `pt_telemetry_frame16` говорит «без инверсии» (`core_powertrain.h:668`); нужно проверить `pt_codec.c` — возможно, модель кодирует CRC иначе, чем прошивка/Betaflight (см. §11).

## 6. Данные и форматы

### 6.1. Предлагаемая схема `settings_esc.json`

Назначение: хранить настройки эмуляции ESC Bluejay отдельно от UI/BF, с общими для всех дронов значениями по умолчанию и необязательными переопределениями по дрону и мотору. Новый файл рядом с `settings_ui.json` / `settings_graphics.json` / `settings_audio.json` (`APP_ESC_FILE "settings_esc.json"`, по аналогии `src/app/app_audio.h:14-17`), `$schema: "urn:fuckpv:schema:settings_esc:v1"`, `format_version: 1`. Web — ключ `fuckpv.esc.v1` (по аналогии `APP_WEB_STORAGE_KEY_AUDIO`, `src/app/app_web_storage.h:28-31`). Не входит в `betaflight_eeprom.bin` (BF NVM) и `fuckpv.drone_control.v1` (ADR-047).

```json
{
  "$schema": "urn:fuckpv:schema:settings_esc:v1",
  "format_version": 1,
  "profile_version": 1,
  "defaults": {
    "firmware": "bluejay_v0.21_layout208",
    "pwm_khz_variant": 48,
    "startup_power_min": 21,
    "startup_power_max": 5,
    "commutation_timing": 4,
    "demag_compensation": 2,
    "direction": 1,
    "rpm_power_slope": 9,
    "braking_strength": 255,
    "brake_on_stop": 0,
    "temperature_protection": 0,
    "beep_strength": 40,
    "beacon_strength": 80,
    "beacon_delay": 4,
    "power_rating": 2,
    "safety_arm_edt": 0,
    "led_control": 0,
    "startup_melody": [2,58,4,32,52,66,13,0,69,45,13,0,52,66,13,0,78,39,211,0,69,45,208,25,52,25,0]
  },
  "by_drone": {
    "drone_tinywhoop_75": {
      "pwm_khz_variant": 48,
      "startup_power_min": 26, "startup_power_max": 8,
      "by_motor": {
        "2": { "direction": 2 }
      }
    }
  },
  "by_motor": {
    "0": {}, "1": {}, "2": {}, "3": {}
  },
  "model": {
    "board": "bb2",
    "max_erpm_limit": 510000,
    "thermal_c_j_per_k": 5.0,
    "thermal_r_k_per_w": 8.0,
    "thermal_r_static_k_per_w": 25.0,
    "v_brownout_v": 3.0
  }
}
```

Пояснения и правила:
- **Единицы — «сырые» EEPROM Bluejay** (`settings.js` / `Settings.asm`), чтобы JSON был прямо конвертируем в EEPROM и не зависел от float-представления модели:
  - `startup_power_min` 0..255 (UI: 1000..1125, шаг 5; `display = 1000 + raw*1000/2047`), дефолт 21 (1010);
  - `startup_power_max` 0..80 (UI: 1004..1300, шаг 4; `display = 1000 + raw*4`), дефолт 5 (1020);
  - `commutation_timing` 1..5 (0° Low … 30° High), дефолт 4;
  - `demag_compensation` 1..3 (Off/Low/High), дефолт 2;
  - `direction` 1..4 (Normal/Reversed/Bidir/Bidir reversed), дефолт 1;
  - `rpm_power_slope` 0..13 (0=off), дефолт 9;
  - `braking_strength` 0..255, дефолт 255;
  - `brake_on_stop` 0/1, дефолт 0;
  - `temperature_protection` 0..7 (0=off, 1=80 °C … 7=140 °C), дефолт 0;
  - `beep_strength` 0..255 (40), `beacon_strength` 0..255 (80), `beacon_delay` 1..5 (1/2/5/10 мин/∞; 4);
  - `power_rating` 1/2 (1S/2S+; 2), `safety_arm_edt` 0/1 (0), `led_control` 0..63 (0);
  - `startup_melody`: массив до 128 байт (62 пары + 4 метаданных; дефолт — 25-байтная 7-нота, дополнять 0xFF до 128 или хранить ровно 25 как в прошивке; в EEPROM `Eeprom.asm:267-293` читает 140 Б — при записи в EEPROM дополнить 0xFF);
  - `pwm_khz_variant` (24/48/96) — **вариант прошивки**, не EEPROM-настройка; в JSON хранить для выбора модели разрядности/имитации hex-варианта; в UI показывать справочно/заблокировать или дать выбор «вариант прошивки». В v0.21 не является live-настройкой; для эмуляции PWM-разрядности нужен ещё `mcu`/`deadtime` (можно в `model`).
  - Поля `model` (не настройки Bluejay, а параметры симулятора: `board`, `max_erpm`/лимит, `thermal_*`, `v_brownout_v`, `rds_on_ohm`, `sw_loss_w_per_khz_a`, `dshot_timeout_ms` если оставлять модельный, `arm_time_ms`, `idle_duty`, `startup_ramp_s`, `startup_duty_min/max` — если не заменяются на firmware-поля): хранить отдельной секцией, в UI не редактировать (или в скрытом/служебном разделе), в пресетах можно держать как сейчас; при добавлении новых firmware-полей старые модельные поля не удалять до миграции.
- **Слияние:** `defaults` → `by_drone[active_drone_id]` → `by_drone[id].by_motor[i]` → верхнеуровневый `by_motor[i]` (или единый порядок: defaults → by_motor[i] → by_drone → by_drone.by_motor[i]; зафиксировать в коде/тестах). Отсутствующее поле наследуется; неизвестный ключ — предупреждение (как в `app_drone_control`); значения клампятся/валидируются (`startup_power_max ≤ 80`, `rpm_power_slope ≤ 13`, enum-диапазоны); битый JSON/неизвестная мажорная версия — дефолты в памяти + `corrupt=1`, файл не перезаписывается (паттерн `app_audio.c`).
- **Идентификатор дрона:** строковый `drone_id` из `app_settings.active_drone_id`/`app_presets` (как в ADR-047; `app_drone_control` использует `drone_id`), порядок моторов — Betaflight: `0=FR, 1=RL, 2=FL, 3=RR` (совпадает с `pt_desc.esc[0..3]`, см. `core_powertrain.h:504`).
- **Пути:** desktop — `settings_esc.json` в каталоге данных рядом с `settings_ui.json` (путь в `app_settings_state`/`app_paths.c`, по аналогии `audio_path`); поставляемые дефолты — либо в коде приложения (`app_esc_defaults`), либо `presets/esc/bluejay_v0.21.json` (если нужен редактируемый в репозитории файл); пользовательские overrides — только в `settings_esc.json`. Web — `fuckpv.esc.v1` в `localStorage` (лимит 64 КБ на значение, §14 отчёта 14; наш объём ~1–4 КБ).
- **Применение к 4 ESC:** при создании мира/`pt_reset` вычисляется эффективный набор для каждого i и переносится в `pt_desc.esc[i]` (EEPROM-кодировки → `pt_esc_desc`) или в приватное расширение; при изменении в UI — применить на земле/в меню (до следующего `pt_create`/`pt_reset` или через приватный `pt_world_set_esc_desc`), не в полёте; DShot `CMD_SAVE_SETTINGS=12` должен возвращать приложению «какие ESC запросили save и какие direction/bidir» — приложение обновляет `by_drone[drone_id].by_motor[i].direction` (или `by_motor[i]`) и пишет JSON атомарно.
- **Связь с ADR-046/047:** ADR-046 требует, чтобы настройки, управляющие дроном (PID/рейты/фильтры/привязки), имели источник истины в BF; ESC-настройки Bluejay в BF 4.5.1 не хранятся и в BF NVM не попадают — это настройки симулятора/эмуляции ESC (как графика/звук), поэтому отдельный локальный JSON корректен и не нарушает ADR-046. ADR-047 describes per-drone JSON `drone_control` для BF-PG allowlist (PID/rates/filters/motor endpoints); ESC-настройки туда не входят (смешивание BF и не-BF настроек в одном профиле противоречит «BF wins» и allowlist). Однако структура «defaults + per-drone JSON + web-карта» и атомарная запись/валидатор должны следовать тем же правилам, что T-218/T-219.
- **UI-встраивание:** сейчас вкладка «Дрон/VTX» (`tab 3`) имеет 12 строк (`src/ui/ui_core.c:319-333`; ключи `src/ui/ui_draw_screens2.c:70-73`: preset, camera_profile, vtx_power, antenna, frequency, mass_tw, pid_rates, garage_parts, bf_bridge, camera_fov, camera_tilt, vtx_snr). Рекомендуется добавить строку-действие `set.esc` (например, после `set.pid_rates`) → подэкран «ESC (Bluejay)» по образцу `ui_audio.c` (`audio_screen`, `UI_AUDIO_ROW_COUNT=10`, `ui_text.c:253-263`) или `ui_control.c` (`control_screen`, 22/40 строк, скролл). В подэкране: селектор «Мотор: Все / FR / RL / FL / RR» (per-motor override), поля: Стартовая мощность min/max, Motor Timing, Demag, RPM Power Protection, Brake On Stop, Braking Strength, Temperature Protection, Beep Strength, Beacon Strength, Beacon Delay, Power Rating, EDT Safety Arm, PWM Frequency (вариант, read-only/инфо), Startup Melody (сброс/инфо), «Сброс к дефолтам Bluejay»; 15–17 строк со скроллом (вкладка настроек имеет 7 видимых строк, `ui_internal.h:57`; подэкраны — свой `*_ROW_COUNT`/`*_VISIBLE_ROWS`, `ui_core.c:400-430`). Строки подписей — в `src/ui/ui_text.c` (RU/EN), клавиши/навигация — `ui_keys.c`, отрисовка — `ui_draw_screens2.c` (`ui_draw_screens2.c:49-54` уже диспетчеризует `audio`/`control`, добавить `esc`). Сохранение: по явному Apply/при выходе из подэкрана (или автосохранение как UI-настройки) — решить PO; применение — на следующем респавне/пересоздании мира, в полёте запрещено (как ARM-правило ADR-047 п.4).

### 6.2. Формат EEPROM Bluejay (для справки/round-trip)

EEPROM-образ (256+ Б, читается/пишется загрузчиком конфигуратора, не через DShot): см. таблицу §4.2 и `esc-configurator/src/sources/Bluejay/eeprom.js` (offset 0x00..0xF1). Ключевые сигнатуры/версии: FW main=0, sub=21, layout revision=208, init signature 0x55/0xAA (0x0D/0x0E), layout tag ASCII 16 Б (`#G_H_30#        `), MCU tag (`#BLHELI$EFM8B21#`), name 16 Б, melody 128 Б (район 0x70..0xEF), melody wait 2 Б (0xF0..0xF1, в 0.21 кода нет). Проверка: `Eeprom.asm:35-36, 42-90, 95-150, 220-293`; `Codespace.asm:40-48`.

## 7. Производительность

- Добавление полей настроек/состояний на ESC (19 настроечных полей + счётчики beacon/beep + планировщик EDT + флаги команд) не влияет на горячий путь `pt_step` заметно: ~несколько десятков байт на ESC, ≤ ~1–2 мкс на 4 ESC при 8 кГц (оценка; бюджет powertrain ≤10 мкс, `docs/ORCHESTRATOR.md` §3.6). Тяжёлые операции (парсинг JSON, валидация, запись файла, пересборка `pt_desc`) — только в меню/на старте, не в тике.
- Планировщик EDT: 8 шагов счётчика; вызов `scheduler_run` в `run6`/`wait_for_start` — несколько операций сложения/индексации; без делений кроме `(max-120)/9` (раз в 1024 мс). Можно реализовать целочисленно/через таблицы; на бюджет не влияет.
- Хранение: `settings_esc.json` ~1–4 КБ (4 ESC × поля + мелодия 128 Б × 4 при per-motor переопределении), запись атомарная, вне горячего пути. Для web — в пределах 64 КБ ключа localStorage.
- Оценка: замеров на целевом CPU не проводилось; проверка — профилирование `pt_step` до/после реализации и `bench` (см. §10).

## 8. Детерминизм и надёжность

- **Детерминизм:** все новые поля — целые/перечислимые значения; никаких `time()/rand()/malloc` в тике; `pt_step` уже детерминирован (R1–R15). Приватные/публичные поля, влияющие на будущее, должны входить в `pt_hash` (`pt_world.c:1123-1180`): настройки ESC, состояние beacon/beep-таймеров, EDT-фазу/`Ext_Telemetry`, `Flag_Pgm_Dir_Rev`/`Flag_Pgm_Bidir`/`Flag_Ext_Tele`, `Startup_Cnt`/`Initial_Run_Rot_Cntd`/`Stall_Cnt`, `pole_pairs`. Если новые поля не включить в хеш — два состояния с разными настройками дадут одинаковый хеш (нарушение R10). При изменении состава хеша и семантики существующих полей старые golden-хеши изменятся — нужна версия/ADR/обновление golden-эталонов (риск, §9).
- **Совместимость пресетов:** `pt_desc`/`pt_esc_desc` — публичный контракт (`include/mt_api/`), изменения только append-only + `struct_size` (сейчас у `pt_esc_desc` нет `struct_size`; добавление полей в середину ломает ABI) и через ADR оркестратора. Приватное расширение core_powertrain (аналог T-209/T-212 `pt_world_set_limits`/`pt_world_get_diag`, `pt_internal.h:68-104`) не меняет `mt_api`, но требует аккуратного моста через `core_physics`/app (как `pt_world_get_diag_raw`) и тестов.
- **Надёжность хранения:** атомарная запись `.tmp` → rename (как `app_audio`/`app_settings`), бэкап предыдущей версии (как `.bak` у `app_drone_control`), битый JSON/неизвестная мажорная версия → дефолты в памяти + `corrupt`/`warn`, файл не перезаписывается; дефолты из кода всегда доступны (файла нет — работаем на дефолтах Bluejay v0.21).
- **Взаимодействие с DShot save:** команда 12 приходит от FC (Betaflight) в любой момент, когда мотор остановлен; сохранение в JSON асинхронное, в тике нельзя писать файл — только зафиксировать событие/снимок в RAM, приложение сохранит вне тика. При ошибке записи — настройка остаётся в RAM до следующего сохранения (как в прошивке при сбое flash? — в прошивке запись синхронная; в модели предпочтительно не терять изменения).
- **Воспроизводимость:** при старте с одинаковым `settings_esc.json` и одинаковыми входами — одинаковый `pt_hash`; `profile_version`/метаданные в хеш не входят; порядок слияния overrides фиксирован.

## 9. Риски

| Риск | Вероятность | Влияние | Смягчение |
|---|---|---|---|
| Изменение семантики RPM Power Protection/демодуляции/старта меняет физику и ломает golden-реплеи (детерминизм, T-080/CI) | Высокая | Высокое (красные тесты/изменение полётных метрик пресетов) | Отдельная задача/ветка, явная версия модели/хеша, обновление golden-эталонов с согласованием оркестратора; поэтапно: сначала настройки/хранение, потом алгоритмы; рекалибровка пресетов и прогон харнесса |
| Рассинхрон публичного `mt_api` (попытка добавить поля в `pt_esc_desc` без ADR) | Средняя | Высокое (нарушение контракта, сборка/ABI) | Приватное расширение `pt_internal.h` + ADR только если нужно публичное расширение; проверить `scripts/check_symbols.py`, `check_flags.py` |
| Неполнота/ошибки в понимании прошивки из-за закомментированных вызовов `Timing.asm` в run-цикле (`Bluejay.asm:828-904`) и расхождений wiki/код | Средняя | Среднее (неверные пороги/поведение) | Пометить как непроверенное; сверить релизный hex v0.21.0 (дизассемблер/стенд), получить дамп EEPROM/логи EDT с реального ESC до калибровки; не выдавать модель за точную копию |
| Расхождение дефолтов: Bluejay v0.21 (startup 21/5, temp off, dither нет) vs текущие пресеты (0.08/0.22, temp 120, dither 1, slope 9 float) | Высокая | Среднее (игрок/тесты увидят другой характер) | Хранить дефолты Bluejay отдельно от пресетов; миграция явная, `settings_esc.json` с версией; тесты дефолтов сверяют с `Bluejay.asm` |
| Ошибка кодировки/диапазонов при записи EEPROM-образа (например, max startup >80, slope >13, мелодия 128/140 Б) | Средняя | Среднее | Валидатор на границе JSON, round-trip тесты с `eeprom.js` раскладкой (offset/размер), запрет записи вне диапазонов; хранить сырые значения |
| Per-motor overrides ломают независимость/детерминизм: порядок слияния, сброс при смене дрона, `turtle`/DShot save | Средняя | Среднее | Явный merge-порядок, unit-тесты на 4 ESC, события save с `esc_index`, запись только активного дрона, версия профиля/бэкап |
| UI: перегрузка подэкрана, отсутствие места в 7 видимых строках, конфликт со scroll/keys | Средняя | Низкое/среднее | Подэкран со скроллом по образцу `ui_audio`/`ui_control`; отдельные `UI_ESC_ROW_COUNT`/visible; RU/EN строки в `ui_text.c`; тесты навигации/скриншоты |
| Web: потеря/переполнение localStorage, несовместимость ключа | Низкая/средняя | Среднее | `fuckpv.esc.v1` с версией, fallback в память/дефолты + warn, лимит размера, тесты адаптера |
| Звук: модель не отдаёт события BEEP/beacon/melody, а `audio_synth` уже ждёт их (RESEARCH-16) | Средняя | Низкое/среднее (нет звуковых событий при старте/потере сигнала) | Приватный канал событий per-ESC (или расширение `pt_out` по ADR), привязка к `audio_synth`; не блокирует хранение настроек |
| Неверная трактовка `pole_pairs` (7 vs 6) | Средняя | Среднее (ранний/поздний старт, desync 3"/tinywhoop) | Передавать `pole_pairs` в ESC-модель, тесты для 6 и 7 пар |
| Юридические/лицензионные: копирование кода Bluejay (GPL-3.0) в проект | Низкая | Среднее | Модель пишется независимо по описанию поведения/формулам; ссылки на исходники и GPL-3.0 сохраняются; не встраивать бинарники/hex; юридический review перед релизом (B4) |
| Требования PO «общие для всех дронов на старте» поняты неверно (нужны отдельные файлы на дрон, а не overrides) | Низкая | Среднее | В схеме §6.1 `defaults` — общие для всех дронов; `by_drone`/`by_motor` — необязательные overrides; подтвердить у PO формат (один файл или per-drone файлы) |

## 10. Рекомендации и план проверки/внедрения

> Рекомендации — вход для решения оркестратора/product-owner, а не само решение.

1. **Зафиксировать целевую модель настроек:** принять v0.21.0/layout 208 как эталон (исходник + `esc-configurator` 208), завести отдельный документ/ADR обновлённой эмуляции Bluejay (архив `bluejay_emulation.md` не редактируется; его ошибки перечислены в §4.5). Для стендовой верификации — получить реальный дамп EEPROM/EDT-лог с ESC (хотя бы одного Bluejay v0.21.0), пока это открытый вопрос.
2. **Хранилище:** добавить приватный модуль `app_esc_settings` (или `app_esc`) по образцу `app_audio` (`app_audio.h/c`): `settings_esc.json`, `format_version: 1`, `$schema urn:fuckpv:schema:settings_esc:v1`, `defaults` (общие для всех дронов) + `by_drone` + `by_motor[4]` + `model`; атомарная запись, бэкап, `corrupt/warn`, валидация/клампы; web-ключ `fuckpv.esc.v1` в `app_web_storage`/JS-адаптер. Прописать путь в `app_paths`/`app_settings_state` рядом с `audio_path` (`src/app/app_settings.h:40-44`), не трогая `settings_ui.json` (4 КБ лимит) и BF NVM. Для per-drone overrides использовать `drone_id` из `active_drone_id` (как ADR-047).
3. **Модель (приватно, без изменения `include/mt_api/`):** расширить приватное состояние `pt_esc`/`pt_world` (`pt_internal.h`) полями Bluejay v0.21: `startup_power_min/max` (raw), `comm_timing` 1..5, `demag_comp` 1..3, `direction` 1..4 + runtime `dir_rev`/`bidir`/`ext_tele`, `rpm_power_slope` int 0..13, `braking_strength` 0..255, `brake_on_stop`, `temp_prot_enable` 0..7, `power_rating`, `beep_strength`, `beacon_strength`, `beacon_delay`, `safety_arm`, `led_control`, `melody[128]`, `pole_pairs`; модельные параметры (`rds_on_ohm`, `sw_loss`, `thermal_*`, `max_erpm`, `dshot_timeout_ms` и т.п.) оставить в `pt_esc_desc`/отдельной `model`-части, явно маркировать как не-Bluejay. Приватный сеттер `pt_world_apply_esc_settings(w, i, ...)` (по аналогии `pt_world_set_limits`) для применения на земле/в меню; при пересоздании мира — заполнение `pt_desc.esc[i]` из merged JSON на границе (app), без ABI-изменений. Если оркестратор решит расширять `pt_esc_desc` — отдельный ADR (append-only поля в конец + ревизия валидатора/пресетов).
4. **Алгоритмы (по приоритету):**
   - (a) RPM Power Protection переписать на формулу `Power.asm` (предел ШИМ от `Comm_Period4x_H`/электрического периода, clamp к `Pwm_Limit_Beg`, high-RPM лимитер 160/228) — это главное отличие по ощущениям;
   - (b) demag: ввести firmware-метрику 0..255 (leaky-интегратор, floor 120, пороги 130/160/255, max, флаги desync/demag/stall) и/или откалибровать существующую физическую метрику под неё; срез — до следующей коммутации; stress/status в EDT;
   - (c) старт: `Pwm_Limit_Beg`/min floor/stall boost +40/3 попытки, 100 мс глитч-фильтр, фаза 24 коммутаций + 12 оборотов (с оговоркой §4.1), `Startup_Stall_Cnt`; убрать нефизичную рампу 120→500 Гц или привязать к прошивочной;
   - (d) таймаут 10 тиков Timer2 (~0.32 с @24.5 МГц / ~0.16 с @49 МГц), отдельное поведение idle/run, звуковые события `beep_signal_lost`, переарм;
   - (e) EDT: runtime-флаг по команде 13/14 + ответ 0x0E00/0x0EFF, планировщик 8 шагов с кадрами 0x02/0x08/0x0A/0x0C/0x0E, привязка к DShot-ответу, `edt_div`/`edt_enable` убрать из «настроек»; safety arm;
   - (f) температура: enum 0..7, ступени 200/150/100/50, slew ±1/шаг, `Power Rating` (ADC 1S/2S+), дефолт off;
   - (g) торможение/3D: `Braking_Strength` 0..255 (damping/brake), `Brake_On_Stop` 100 мс + COM FET, 3D-порог ~5000 eRPM и 18 оборотов; предупреждение о нестабильности 3D в v0.21;
   - (h) DShot-команды: beep 1..5 без 6×, остальные 6× только в stopped/armed, 12 сохраняет direction/bidir и генерирует событие app, 20/21 turtle, убрать 32/33/6 из активной обработки (или оставить только для совместимости с Betaflight? проверить, кто их шлёт), runtime vs EEPROM;
   - (i) `pole_pairs` per-motor в `pt_esc`; `pt_hash` дополнить новыми полями (осознанно, с обновлением golden).
5. **UI:** вкладка «Дрон/VTX» (`tab 3`) — новая строка-действие `set.esc` (13-я строка; `ui_core.c:319-333`, `ui_draw_screens2.c:70-73`), подэкран «ESC (Bluejay)» со скроллом по паттерну `ui_audio.c`/`ui_control.c`: селектор мотора (Все/FR/RL/FL/RR), поля в человеческих единицах (стартовая мощность 1000..1125 / 1004..1300 с показом raw-значения или EEPROM-кода в подсказке), подсказка «PWM Frequency — вариант прошивки, не настройка EEPROM», «Dithering удалён в 0.21», кнопка «Сброс к дефолтам Bluejay v0.21»; строки в `ui_text.c` RU/EN; изменения применяются при следующем старте/пересоздании мира (или на земле), в полёте запрещены; отображение активного профиля/источника (defaults/drone/motor override).
6. **План проверки/внедрения (предложение):**
   - **Этап 0 (ресёрч/фикстуры, 1 задача):** зафиксировать эталон: JSON-схема `settings_esc` v1 + таблица соответствия EEPROM (offset/encode/decode) в отдельном доке; unit-тесты сериализации/валидации/round-trip; тест дефолтов v0.21 (21/5/4/2/1/9/255/0/0/40/80/4/2/0/0/мелодия).
   - **Этап 1 (модель/хранилище, без смены алгоритмов):** приватный модуль настроек + загрузка `settings_esc.json`/`fuckpv.esc.v1` + применение к `pt_desc.esc[i]` при создании мира; per-motor overrides; DShot save event → JSON; `pole_pairs`; тесты: 4 независимых ESC (изменение ESC #2 не влияет на #0/#1/#3; `pt_hash` чувствителен к настройкам); web-тесты adapter; UI-подэкран с навигацией.
   - **Этап 2 (алгоритмы, отдельные задачи с ревью):** (a) RPM protection + high-RPM лимитер, (b) demag firmware-метрика/пороги/срез, (c) старт/таймаут/arm/100 мс, (e) EDT-планировщик/фреймы/handshake/safety arm, (f) температура/Power Rating, (g) brake/3D; каждый — с unit-тестами и обновлением golden с согласованием.
   - **Этап 3 (интеграция):** звуковые события per-ESC → `audio_synth` (RESEARCH-16), телеметрия → Betaflight/fc_sitl (проверить, что EDT/телеметрия читаются в BF 4.5.1 при `dshot_edt=on`), прогон харнесса пресетов/детерминизма, документация (`docs/`, ADR при необходимости), PR оркестратору.
   - **Критерии приёмки (DoD):** (1) полный список настроек v0.21 покрыт JSON и моделью, дефолты совпадают с исходником; (2) 4 ESC имеют независимые настройки/состояние/телеметрию, тест независимости зелёный; (3) DShot 1..5/7..10/12/13/14/20/21 воспроизводят семантику (включая save и EDT handshake); (4) таймауты/arming/старт/демодуляция/RPM protection/температура проверены unit-тестами с числами из §5; (5) UI-подэкран сохраняет/загружает настройки, RU/EN, без влияния на `settings_ui.json`/BF NVM; (6) web-ключ `fuckpv.esc.v1` round-trip; (7) `pt_hash` детерминирован, golden обновлены/задокументированы; (8) `python scripts/check_mojibake.py --root .`, `git diff --check`, сборка/тесты проекта зелёные; (9) реальные ограничения (нет дампа железа/закомментированные вызовы) зафиксированы.

## 11. Источники

**Проверенное:**
- `https://github.com/bird-sanctuary/bluejay` (2027-01-02): репозиторий, README (GPL-3.0, «Based on BLHeli_S revision 16.7»), релиз `v0.21.0` (2024-07-19, коммит `93bf3e1a081ee87357aface06e535480dcc191d8`), заметки к релизу (temp protection off по умолчанию, EDT safety arm, dithering удалён, 96 кГц/G3D замечания, startup power defaults), pre-release `v0.21.1-RC1` (коммит `1b0802d`), ассеты `A_H_0_24_v0.21.0.hex`, `..._48_...`, `..._96_...`.
- `https://github.com/bird-sanctuary/bluejay/archive/refs/tags/v0.21.0.tar.gz` (скачано 2027-01-02): исходники v0.21.0:
  - `src/Bluejay.asm` — дефолты (154-176), RAM/структуры (191-345), EEPROM (351-407), `pgm_start`/`init_no_signal`/DShot setup/`arming_begin`/`wait_for_start`/`motor_start` (430-819), startup/initial/run checks/3D/exit (821-1135), комментированные вызовы Timing (828-904);
  - `src/Modules/Settings.asm` — `set_default_parameters`, `decode_settings` (31-207);
  - `src/Modules/Eeprom.asm` — чтение/запись/стирание/сигнатура/мелодия (35-293);
  - `src/Modules/DShot.asm` — команды (58-216), телеметрия/12-бит/GCR (231-585);
  - `src/Modules/Enums.asm` — DShot-команды, PWM-константы (33-69);
  - `src/Modules/Isrs.asm` — DShot ISR/команды/bidirectional/boost/PWM limit/timeout (97-553);
  - `src/Modules/Scheduler.asm` — планировщик/EDT-кадры/температура (47-370);
  - `src/Modules/Power.asm` — RPM limit low/high (50-134);
  - `src/Modules/Timing.asm` — период/тайминги/демодуляция/comparator (37-866);
  - `src/Modules/Fx.asm` — задержки/бипы/beacon/мелодия (40-307);
  - `src/Modules/Common.asm` — PCA/часы/tags (224-266); `src/Modules/Codespace.asm` — адреса EEPROM (40-48); `src/Modules/Macros.asm` — телеметрия/GCR/`Wait_For_Timer3` (30-101); `src/Layouts/Base.inc` — TEMP_LIMIT (321-325); `src/Modules/Commutation.asm` — reapply power after demag cut (62-185).
- `https://github.com/bird-sanctuary/bluejay/wiki/Setup` (2027-01-02): нет current sensing/«open loop»; min/max startup limits и motor idle; рекомендованные 1010/1020 для 4S+; пределы deadtime; EDT (`set dshot_edt=on`, `dshotprog 255 13`), temperature protection и Power Rating.
- `https://github.com/bird-sanctuary/bluejay/wiki/Settings` (2027-01-02): описания Motor Direction, Startup Melody, Minimum/Maximum Startup Power, Beep/Beacon Strength, Beacon Delay, Brake On Stop, RPM Power Protection (rampup), Commutation Timing, Demag, PWM Dithering (описание относится к старым версиям; в 0.21 удалён — см. релиз/конфигуратор).
- `https://github.com/bird-sanctuary/bluejay/wiki/Demag-events` (2027-01-02): C/D/Z-события, демодуляция, demag metric/EDT stress, «RPM Power Protection (rampup)», фраза о cut до следующего DShot-кадра (расхождение с кодом — см. §4.5/§11 «Не проверено»).
- `https://github.com/stylesuxx/esc-configurator` (2027-01-02): `src/sources/Bluejay/settings.js` (COMMON/DEFAULTS 200..209; в 208: STARTUP_POWER_MIN range 1000..1125 displayFactor 1000/2047, STARTUP_POWER_MAX 1004..1300 factor 1000/250, TEMPERATURE_PROTECTION 0..7, DEMAG 1..3, COMMUTATION_TIMING 1..5, RPM_POWER_SLOPE 0..13, BEEP/BEACON 0..255, BEACON_DELAY 1..5, BRAKE_ON_STOP, BRAKING_STRENGTH 0..255, POWER_RATING 1/2, FORCE_EDT_ARM, MOTOR_DIRECTION 1..4, STARTUP_MELODY; DEFAULTS['208']: MIN=51 (расхождение с исходником 21), MAX=5, timing 4, slope 9, beep 40, beacon 80, delay 4, demag 2, temp 0, power_rating 2, safety 0; `DITHERING` удалён в 208; `PWM_FREQUENCY` только в 209); `src/sources/Bluejay/eeprom.js` (offset/size всех полей 0x00..0x2C, LAYOUT 0x40, MCU 0x50, NAME 0x60, MELODY 0x70 128 Б, WAIT 0xF0 2 Б).
- `https://github.com/bird-sanctuary/extended-dshot-telemetry` README (2027-01-02): структура кадра 16 бит `eee mmmmmmmmm cccc`, нормализация eRPM, EDT-типы (0x02 temp, 0x04 voltage, 0x06 current, 0x08 debug1, 0x0A debug2, 0x0C stress, 0x0E status), CRC4, enable/disable по DShot 13/14 с ответом 0x0E00/0x0EFF, 30 мкс задержки ответа.
- `https://raw.githubusercontent.com/betaflight/betaflight/4.5.1/src/main/drivers/dshot.h` (2027-01-02): константы DShot (48/2047/1048), `dshotTelemetryType_t` (eRPM..STATE_EVENTS), `DSHOT_NORMAL_TELEMETRY_MASK`/`EXTENDED_TELEMETRY_MASK`.
- Проектные файлы (ветка `research/001-bluejay-firmware-esc_simulation_bluejay`, база `esc_simulation_bluejay` = `d7596a9`): `include/mt_api/core_powertrain.h` (`pt_esc_desc` 288-316, `PT_DEFAULT_POLE_PAIRS` 57, команды 95-113, EDT-типы 116-124, `pt_out` 518-540, `pt_desc` 492-494, телеметрия 660-681), `src/core/powertrain/pt_esc.c`, `pt_world.c`, `pt_internal.h` (`PT_ESC_CURRENT_LIMIT_A` 64, `pt_world_s` 121-153), `presets/drone_*.json` (ESC-блоки: 5F 110-115, 3" 114-118, 5R 110-114, 7LR/7R 110-114, tinywhoop 114-118; `pole_pairs=6` у 3" 109-112 и tinywhoop 109-112), `src/app/app_settings.c` (запись `"drone"`/VTX 1337-1383, загрузка 1217-1232), `src/app/app_audio.h`, `src/app/app_web_storage.h`, `src/ui/ui_core.c` (12 строк tab 3, 319-333; подэкраны 400-430), `src/ui/ui_draw_screens2.c` (70-73, 49-54), `src/ui/ui_audio.c`, `src/ui/ui_control.c`, `src/ui/ui_internal.h`, `src/ui/ui_text.c`, `docs/current_research/14_drone_settings_storage/report.md` (159-252), `docs/adr/ADR-046-ui-betaflight-settings-projection.md`, `docs/adr/ADR-047-drone-settings-storage.md`, `research/03_powertrain_battery/bluejay_emulation.md` (таблицы §2, §3.4-3.5, §4.3, §5.2, §6.1, §8), `docs/current_research/16_procedural_audio/report.md` (§4.4 — частоты/длительности писков/мелодии Bluejay).
- Арифметические проверки (выполнены в этом исследовании по коду/константам): Timer2 tick 32.1/16.05 мс, таймаут 10 тиков 0.32/0.16 с, beacon-квант 3.02 с и пороги ~60/121/302/604 с, eRPM-кодирование 210 000 → 209 790 (~0.1 %), startup power display 21→1010 и 5→1020, `PWM_BITS_H` 10/9/8 для BB2 centered 24/48/96.

**Не проверено (оценка/предположение):**
- Поведение релизного `.hex` v0.21.0 и соответствие исходников тегу: в `Bluejay.asm:828-904` вызовы `setup_comm_wait`, `evaluate_comparator_integrity`, `wait_advance_timing`, `calc_new_wait_times`, `wait_before_zc_scan` закомментированы (то же в `main`); не проверялось дизассемблированием hex/на стенде, выполняются ли эти процедуры фактически (через макросы/иную сборку). Поэтому детали «24 коммутации стартовой фазы», «12/18 оборотов initial run», «автоподстройка timing при demag ≥130/160» и «stall → evaluate_comparator_integrity» помечены как код-намерение, требующее проверки.
- Точные значения частот/длительностей мелодии и писков взяты из `docs/current_research/16_procedural_audio/report.md` (расчёт по ассемблеру/калиброванной формуле), реальная запись микрофоном отсутствует (указано в отчёте 16).
- Длительности/интервалы планировщика EDT в прошивке (128 мс/1024 мс) — из комментария `Scheduler.asm:64` и формулы `SCHEDULER_COUNTER_DIVIDER_POW2=3`; фактическая частота зависит от частоты Timer2 (16/32 мс) и момента вызова `scheduler_run` в run6/wait-цикле; точный средний интервал EDT-кадров при 8-кГц DShot не измерялся.
- Формула отображения `STARTUP_POWER_MAX` в исходнике (`value * (1000 / 2047) + 1000` в комментарии `Bluejay.asm:173`) противоречит ESC Configurator (`displayFactor 1000/250`, range 1004..1300); принято объяснение через 8-битный `Pwm_Limit_Beg` (display = 1000 + raw*4), но это вывод, не проверенный на реальном UI/EEPROM.
- Расхождение `DEFAULTS['208'].STARTUP_POWER_MIN = 51` в ESC Configurator против `DEFAULT_PGM_STARTUP_POWER_MIN = 21` в исходнике v0.21.0: возможно, баг/устаревшее значение конфигуратора или особенность отображения; рекомендовано принимать 21 (1010) по исходнику и вики (4S+ 1010/1020) и проверить на реальном ESC.
- Вопрос «до следующей коммутации или до следующего DShot-кадра» действует срез demag: в коде `Commutation.asm` комментарии «Reapply power after a demag cut» и `wait_for_comm` снимает ШИМ; в вики — «until next dshot frame». Стендового подтверждения нет; в отчёте показана расхождение.
- Текущая модель `pt_esc.c`: проверены только прочитанные строки; не проверялись `pt_codec.c` (CRC инверсия в `pt_telemetry_frame16`, GCR-кодирование, порядок бит) — комментарий в `core_powertrain.h:668` «без инверсии» может расходиться с `DShot.asm:315-320` (там CRC инвертируется `cpl A`); требует отдельной сверки/теста (в отчёте не утверждается как ошибка, только флаг).
- Оценки производительности (несколько десятков байт/1–2 мкс на 4 ESC; 1–4 КБ JSON) — без профилирования и замеров; проверять в задаче реализации.
- Влияние смены алгоритмов на лётные метрики/ощущения и калибровку пресетов не моделировалось; значения примеров в §5 — иллюстративные расчёты по формулам.
- Доступ к реальному Bluejay Configurator (standalone) и app.esc-configurator.com не проверялся; использованы исходники `esc-configurator` из GitHub.
- Лицензионная экспертиза использования GPL-3.0-исходников Bluejay как референса — вне рамок (юридический review по B4).

## Приложения

### A. Краткая таблица DShot-команд Bluejay v0.21

| Код | Назначение | Повторов | Где исполняется | Примечание |
|---|---|---|---|---|
| 1..5 | Beacon beep (f1..f5, `Beacon_Strength`) | 1 кадр | `wait_for_start_loop` (armed, газ 0) | `DShot.asm:84-96`; требует telemetry-bit в кадре команды |
| 6 | `CMD_ESC_INFO` | — | не реализовано в `DShot.asm` | есть только константа `Enums.asm:64` |
| 7 | Direction normal | 6 подряд | `wait_for_start_loop` | сбрасывает `Flag_Pgm_Dir_Rev` (runtime) |
| 8 | Direction reversed | 6 | там же | ставит `Flag_Pgm_Dir_Rev` |
| 9 | 3D off (`Bidir off`) | 6 | там же | `Flag_Pgm_Bidir=0` |
| 10 | 3D on (`Bidir on`) | 6 | там же | `Flag_Pgm_Bidir=1` |
| 12 | Save settings | 6 | там же | пишет `Pgm_Direction` из флагов в EEPROM (перезапись всего EEPROM) |
| 13 | EDT enable | 6 | там же | ответ 0x0E/0x00, `Flag_Ext_Tele=1` (runtime) |
| 14 | EDT disable | 6 | там же | ответ 0x0E/0xFF, `Flag_Ext_Tele=0` |
| 20 | Direction = programmed | 6 | там же | сброс `Flag_User_Reverse_Requested` |
| 21 | Direction = reverse of programmed (turtle) | 6 | там же | установка `Flag_User_Reverse_Requested` |
| 32/33 | Signal-line telemetry off/on | — | в Bluejay v0.21 отсутствуют | в модели `core_powertrain.h:106-107` и `pt_esc.c:42-47` есть — расхождение |

### B. Список параметров `settings_esc` v1 (для валидатора/схемы)

См. §6.1. Обязательные: `defaults` (все поля), `format_version=1`; опциональные: `by_drone`, `by_motor`, `model`, `profile_version`, `notes`. Диапазоны: `startup_power_min` 0..255, `startup_power_max` 0..80 (с предупреждением/клампом при >80 как в прошивке; в UI max display 1004..1300), `commutation_timing` 1..5, `demag_compensation` 1..3, `direction` 1..4, `rpm_power_slope` 0..13, `braking_strength` 0..255, `brake_on_stop` 0/1, `temperature_protection` 0..7, `beep_strength` 0..255, `beacon_strength` 0..255, `beacon_delay` 1..5, `power_rating` 1/2, `safety_arm_edt` 0/1, `led_control` 0..63, `pwm_khz_variant` {24,48,96}, `startup_melody` массив 0..128 байт (дополняется 0xFF до 128/140 при записи EEPROM). Неизвестные ключи — warn/игнор; неверные типы/версия — ошибка парсинга без перезаписи файла.

### C. Что проверять на реальном ESC (если появится доступ)

1. Считать EEPROM дампом через ESC Configurator/загрузчик: сверить deфолты (min=21, max=5, layout=208, FW 0.21, melody 25 Б + 0xFF) и offset'ы.
2. Снять логи Betaflight `dshot_telemetry_info`/EDT (`set dshot_edt=on`) при `dshotprog 255 13`: проверить кадры 0x02/0x08/0x0A/0x0C/0x0E, интервалы, 0x0E00/0x0EFF, отсутствие voltage/current.
3. Проверить времена: старт (100 мс глитч + повторы), таймаут DShot (~0.32 с idle / ~0.16 с run), beacon-задержку и повтор ~3 с, поведение при `FORCE_EDT_ARM=1`.
4. Проверить запись `CMD_SAVE_SETTINGS=12` после 7/8/9/10/20/21: какие байты EEPROM меняются (ожидается только `Pgm_Direction` + перезапись остальных тем же содержимым) и что остальные настройки не сбрасываются.
5. Проверить RPM Power Protection на стенде (осциллограф/ток/об/мин) для slope 9/0, high-RPM лимитер и 3D-переключение (ожидается ~5000 eRPM); проверить соответствие тега исходников и hex (закомментированные вызовы Timing.asm).

