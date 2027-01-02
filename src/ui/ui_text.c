/* ui_text.c — localization tables, deterministic formatting, font metrics. */
#include "ui_internal.h"
#include "ui_font_data.h"

#include <string.h>

typedef struct {
    const char *key;
    const char *ru;
    const char *en;
} ui_tr_entry;

static const ui_tr_entry g_tr[] = {
    {"app.title", "FUCKPV // FPV ТРЕНАЖЁР", "FUCKPV // FPV SIM"},
    {"app.subtitle", "СВОБОДНЫЙ ПОЛЁТ · v0.1 MVP", "FREE FLIGHT · v0.1 MVP"},
    {"app.lang", "ЯЗЫК", "LANG"},
    {"app.mode_free", "СВОБОДНЫЙ ПОЛЁТ", "FREE FLIGHT"},
    {"menu.main", "ГЛАВНОЕ МЕНЮ", "MAIN MENU"},
    {"menu.flight", "ПОЛЁТ", "FLY"},
    {"menu.garage", "ГАРАЖ", "GARAGE"},
    {"menu.records", "РЕКОРДЫ", "RECORDS"},
    {"menu.settings", "НАСТРОЙКИ", "SETTINGS"},
    {"menu.quit", "ВЫХОД", "QUIT"},
    {"menu.preset", "ПРЕСЕТ", "PRESET"},
    {"menu.fly_hint", "ПРЕСЕТ И УРОВЕНЬ", "PRESET & LEVEL"},
    {"menu.settings_hint", "ИНТЕРФЕЙС · ГРАФИКА · ВВОД", "INTERFACE · GRAPHICS · INPUT"},
    {"menu.quit_hint", "ЗАКРЫТЬ ТРЕНАЖЁР", "CLOSE SIMULATOR"},
    {"menu.post_mvp_note", "Гараж, гонка, рекорды — post-MVP.",
     "Garage, race, records — post-MVP."},
    {"menu.note", "Enter — открыть · Esc — выход из приложения · L — язык",
     "Enter — open · Esc — quit app · L — language"},
    {"preset.active", "ТЕКУЩИЙ ПРЕСЕТ", "ACTIVE PRESET"},
    {"preset.auw", "AUW", "AUW"},
    {"preset.tw", "T/W", "T/W"},
    {"preset.time_mix", "ВРЕМЯ (МИКС)", "TIME (MIXED)"},
    {"preset.class", "КЛАСС", "CLASS"},
    {"preset.level", "УРОВЕНЬ", "LEVEL"},
    {"preset.input", "ВВОД", "INPUT"},
    {"preset.osd", "OSD", "OSD"},
    {"preset.osd_readable", "ЧИТАЕМЫЙ", "READABLE"},
    {"preset.input_keyboard", "КЛАВИАТУРА", "KEYBOARD"},
    {"preset.input_hid", "HID-ПУЛЬТ", "HID RADIO"},
    {"preset.note",
     "Пресеты 3\" / 5\" / 7\" выбираются на экране УРОВНИ. Профиль камеры и OSD — в НАСТРОЙКАХ.",
     "Presets 3\" / 5\" / 7\" are selected on LEVELS. Camera profile and OSD are in SETTINGS."},
    {"preset.name_3", "3\" CINEWHOOP", "3\" CINEWHOOP"},
    {"preset.name_5", "5\" FREESTYLE", "5\" FREESTYLE"},
    {"preset.name_7", "7\" LONG-RANGE", "7\" LONG-RANGE"},
    {"preset.sub_3", "1404 4600KV · 4S 850 LiPo · 3×2.5×3", "1404 4600KV · 4S 850 LiPo · 3×2.5×3"},
    {"preset.sub_5", "2306 1750KV · 6S 1300 LiPo · 51466", "2306 1750KV · 6S 1300 LiPo · 51466"},
    {"preset.sub_7", "2807 1300KV · 6S Li-Ion P45B 4.5 Ач · 7×4×3",
     "2807 1300KV · 6S Li-Ion P45B 4.5 Ah · 7×4×3"},
    {"preset.meta_3", "AUW 275 г · T/W ≈5.6 · VTX 23 дБм", "AUW 275 g · T/W ≈5.6 · VTX 23 dBm"},
    {"preset.meta_5", "AUW 600 г · T/W 9.3 · VTX 27 дБм", "AUW 600 g · T/W 9.3 · VTX 27 dBm"},
    {"preset.meta_7", "AUW 940 г · T/W ≈5.2 · VTX 30 дБм", "AUW 940 g · T/W ≈5.2 · VTX 30 dBm"},
    {"preset.selected", "ВЫБРАНО", "SELECTED"},
    {"preset.unknown", "ПРЕСЕТ", "PRESET"},
    {"levels.title", "УРОВНИ", "LEVELS"},
    {"levels.subtitle", "ПРЕСЕТ → УРОВЕНЬ", "PRESET → LEVEL"},
    {"levels.mode", "РЕЖИМ: СВОБОДНЫЙ ПОЛЁТ", "MODE: FREE FLIGHT"},
    {"levels.preset", "ПРЕСЕТ ДРОНА", "DRONE PRESET"},
    {"levels.preset_note",
     "Пресет применяется к следующему полёту. VTX/антенна задаются пресетом (T-082).",
     "The preset applies to the next flight. VTX/antenna come from the preset (T-082)."},
    {"levels.level", "УРОВЕНЬ", "LEVEL"},
    {"levels.type", "ТИП ", "TYPE "},
    {"levels.difficulty", "СЛОЖНОСТЬ ", "DIFFICULTY "},
    {"levels.fly_tag", "ENTER → ЛЕТАТЬ", "ENTER → FLY"},
    {"levels.note", "Все найденные уровни доступны сразу. Гонка, таймер и рекорды — post-MVP.",
     "Both levels are available at once. Race, timer and records are post-MVP."},
    {"levels.empty", "Нет уровней", "No levels"},
    {"levels.presets_empty", "Нет пресетов", "No presets"},
    {"levels.unknown", "Уровень", "Level"},
    {"garage.title", "ГАРАЖ", "GARAGE"},
    {"garage.tab.frame", "РАМА", "FRAME"},
    {"garage.tab.motors", "МОТОРЫ", "MOTORS"},
    {"garage.tab.props", "ПРОПЫ", "PROPS"},
    {"garage.tab.battery", "АКБ", "BATTERY"},
    {"garage.tab.esc", "ESC", "ESC"},
    {"garage.tab.camera", "КАМЕРА/VTX", "CAMERA/VTX"},
    {"garage.tab.summary", "СВОДКА", "SUMMARY"},
    {"garage.summary", "СВОДКА", "SUMMARY"},
    {"garage.auw", "AUW", "AUW"},
    {"garage.dry_mass", "СУХАЯ МАССА", "DRY MASS"},
    {"garage.thrust", "ТЯГА (4)", "THRUST (4)"},
    {"garage.tw", "T/W", "T/W"},
    {"garage.hover", "ГАЗ ВИСЕНИЯ", "HOVER THR."},
    {"garage.peak_current", "ТОК ПИК", "PEAK CURRENT"},
    {"garage.flight_hover", "ВРЕМЯ (ВИС.)", "TIME (HOVER)"},
    {"garage.flight_mixed", "ВРЕМЯ (МИКС)", "TIME (MIXED)"},
    {"garage.disk", "ДИСК. НАГРУЗКА", "DISK LOADING"},
    {"garage.status", "СТАТУС", "STATUS"},
    {"garage.can_fly", "К ПОЛЁТУ ГОТОВ", "READY TO FLY"},
    {"garage.no_fly", "ЕСТЬ ОШИБКИ", "HAS ERRORS"},
    {"garage.warn", "ПРЕДУПРЕЖДЕНИЕ", "WARNING"},
    {"garage.error", "ОШИБКА", "ERROR"},
    {"garage.mount", "КРЕПЁЖ", "MOUNT"},
    {"garage.stack", "СТЕК", "STACK"},
    {"garage.max_prop", "МАКС. ПРОП", "MAX PROP"},
    {"garage.postmvp_note",
     "ДИЗАЙН-МАКЕТ POST-MVP · 6 ВКЛАДОК (= UI_MAX_TABS) · СВОДКА — ПОСТОЯННАЯ ПАНЕЛЬ.",
     "POST-MVP MOCKUP · 6 TABS (= UI_MAX_TABS) · SUMMARY IS A PERMANENT PANEL."},
    {"garage.summary_note", "Сводка — постоянная панель (не вкладка).",
     "Summary is a permanent panel (not a tab)."},
    {"chk.prop_fit", "Проп не влезает в раму", "Prop does not fit frame"},
    {"chk.crate", "C-rate ниже пикового тока", "C-rate below peak current"},
    {"chk.esc_v", "Напряжение выше предела ESC", "Voltage above ESC limit"},
    {"chk.tw", "Слишком низкая тяговооружённость", "Thrust-to-weight too low"},
    {"chk.temp", "Перегрев мотора", "Motor overheating"},
    {"chk.short", "Малое время полёта", "Short flight time"},
    {"chk.part_missing", "Не выбрана деталь", "Part not selected"},
    {"chk.mount", "Крепёж не совпадает", "Mount mismatch"},
    {"chk.motor_v", "Напряжение выше предела мотора", "Voltage above motor limit"},
    {"chk.esc_i", "Ток выше предела ESC", "Current above ESC limit"},
    {"chk.pload", "Проп перегружает мотор", "Prop overloads motor"},
    {"chk.btemp", "Перегрев АКБ", "Battery overheating"},
    {"chk.disk", "Высокая нагрузка на диск", "High disk loading"},
    {"chk.tip", "Высокая скорость кончика", "High tip speed"},
    {"chk.weight", "Слишком тяжёлая сборка", "Build too heavy"},
    {"chk.vtx", "Напряжение вне диапазона VTX", "Voltage outside VTX range"},
    {"flight.live", "FUCKPV // LIVE", "FUCKPV // LIVE"},
    {"flight.osd_prefix", "OSD: ", "OSD: "},
    {"flight.osd_note",
     "OSD 30×16 — буфер FC (read-only), проход RR_FLAG_OSD; не команды ui_layer.",
     "OSD 30×16 — FC buffer (read-only), RR_FLAG_OSD pass; not ui_layer commands."},
    {"flight.osd_hidden", "OSD СКРЫТ", "OSD HIDDEN"},
    {"flight.fov", "FOV", "FOV"},
    {"flight.tilt", "УГОЛ", "TILT"},
    {"flight.pause", "пауза", "pause"},
    {"flight.restart", "рестарт", "restart"},
    {"flight.osd", "OSD", "OSD"},
    {"flight.stats", "статистика", "stats"},
    {"flight.lap", "Круг", "Lap"},
    {"flight.rec", "ЗАПИСЬ", "REC"},
    {"flight.hud_left", "L · ГАЗ/РЫСК", "L · THR/YAW"},
    {"flight.hud_right", "R · КРЕН/ТАНГАЖ", "R · ROLL/PITCH"},
    {"flight.armed", "ARMED", "ARMED"},
    {"flight.disarmed", "DISARMED", "DISARMED"},
    {"flight.mode", "MODE", "MODE"},
    {"flight.edge", "КРАЙ", "EDGE"},
    {"flight.corner", "УГОЛ", "CORNER"},
    {"pause.title", "ПАУЗА", "PAUSED"},
    {"pause.resume", "ПРОДОЛЖИТЬ", "RESUME"},
    {"pause.restart", "РЕСТАРТ", "RESTART"},
    {"pause.settings", "НАСТРОЙКИ", "SETTINGS"},
    {"pause.garage", "ГАРАЖ (POST-MVP)", "GARAGE (POST-MVP)"},
    {"pause.exit", "ВЫЙТИ В МЕНЮ", "EXIT TO MENU"},
    {"pause.exit_hint", "Смена дрона недоступна в гонке", "Drone change disabled in race"},
    {"pause.note",
     "Пауза замораживает симуляцию на текущем тике. Анимации UI идут по презентационному тику.",
     "Pause freezes the simulation at the current tick. UI animations run on the presentation "
     "tick."},
    {"modal.restart", "ПЕРЕЗАПУСТИТЬ ПОЛЁТ?", "RESTART FLIGHT?"},
    {"modal.exit", "ВЫЙТИ В МЕНЮ?", "EXIT TO MENU?"},
    {"modal.delete", "УДАЛИТЬ ПРЕСЕТ?", "DELETE PRESET?"},
    {"modal.quit", "ВЫЙТИ ИЗ ПРИЛОЖЕНИЯ?", "QUIT THE APP?"},
    {"modal.yes", "ДА", "YES"},
    {"modal.no", "ОТМЕНА", "CANCEL"},
    {"modal.yes_exit", "ДА, ВЫЙТИ", "YES, EXIT"},
    {"modal.restart_ok", "РЕСТАРТ", "RESTART"},
    {"modal.delete_ok", "УДАЛИТЬ", "DELETE"},
    {"modal.quit_ok", "ВЫХОД", "QUIT"},
    {"modal.exit_body",
     "Полёт будет остановлен. Текущая сессия не сохраняется (в MVP нет рекордов и таймера).",
     "The flight will stop. The current session is not saved (MVP has no records or timer)."},
    {"modal.exit_hint", "Фокус по умолчанию — «Отмена» (защита от случайного выхода).",
     "Default focus is Cancel (guards against accidental exit)."},
    {"modal.restart_body", "Полёт начнётся заново с той же точки старта и тем же seed.",
     "The flight restarts from the same spawn point with the same seed."},
    {"modal.restart_hint", "Показывается, если flight_ticks > 3 с; иначе рестарт сразу.",
     "Shown when flight_ticks > 3 s; otherwise restart is immediate."},
    {"modal.delete_body", "Пользовательский пресет будет удалён без возможности восстановления.",
     "The user preset will be deleted permanently."},
    {"modal.delete_hint", "Фокус по умолчанию — «Отмена».", "Default focus is Cancel."},
    {"modal.quit_body", "Настройки и выбранные пресет/уровень будут сохранены.",
     "Settings and the selected preset/level will be saved."},
    {"modal.quit_hint", "Фокус по умолчанию — «Отмена». Выход через UI_REQ_QUIT_APP.",
     "Default focus is Cancel. Quit is requested via UI_REQ_QUIT_APP."},
    {"modal.error_banner", "! ОШИБКА: УРОВЕНЬ НЕ НАЙДЕН", "! ERROR: LEVEL NOT FOUND"},
    {"modal.banner_note", "Некритичная ошибка: баннер/тост, фокус не блокируется.",
     "Non-critical error: banner/toast, focus stays usable."},
    {"modal.focus_hint", "Фокус по умолчанию — «Отмена».", "Default focus is Cancel."},
    {"results.title", "ПОЛЁТ ЗАВЕРШЁН", "FLIGHT COMPLETE"},
    {"results.crashed", "КРЭШ", "CRASHED"},
    {"results.new_record", "НОВЫЙ РЕКОРД !", "NEW RECORD !"},
    {"results.tab.overview", "Обзор", "Overview"},
    {"results.tab.laps", "Круги", "Laps"},
    {"results.tab.graph", "График", "Graph"},
    {"results.repeat", "Повторить", "Retry"},
    {"results.next", "Следующий уровень", "Next level"},
    {"results.to_menu", "В меню", "To menu"},
    {"results.distance", "Дистанция", "Distance"},
    {"results.max_speed", "Макс. скорость", "Top speed"},
    {"results.avg_speed", "Средняя", "Average"},
    {"results.energy", "Энергия", "Energy"},
    {"results.efficiency", "Расход", "Efficiency"},
    {"results.min_cell", "Мин. напр.", "Min cell"},
    {"results.time", "Время", "Time"},
    {"results.best_lap", "Лучший круг", "Best lap"},
    {"results.laps", "Круги", "Laps"},
    {"results.gates", "Ворота", "Gates"},
    {"results.crashes", "Крэши", "Crashes"},
    {"results.avg_throttle", "Газ средний", "Avg throttle"},
    {"results.race", "Трасса", "Track"},
    {"results.drone", "Дрон", "Drone"},
    {"results.energy_wh", "Энергия", "Energy"},
    {"results.max_current", "Макс. ток", "Max current"},
    {"results.esc_temp", "Темп. ESC", "ESC temp"},
    {"results.lap_col", "# / ВРЕМЯ / ДЕЛЬТА / СКОРОСТЬ", "# / TIME / DELTA / SPEED"},
    {"results.graph_empty", "Нет данных графика", "No graph data"},
    {"rec.title", "РЕКОРДЫ", "RECORDS"},
    {"rec.level", "УРОВЕНЬ", "LEVEL"},
    {"rec.class", "КЛАСС", "CLASS"},
    {"rec.time", "ВРЕМЯ", "TIME"},
    {"rec.lap", "КРУГ", "LAP"},
    {"rec.speed", "СКОРОСТЬ", "SPEED"},
    {"rec.drone", "ДРОН", "DRONE"},
    {"rec.empty", "Рекордов пока нет", "No records yet"},
    {"rec.filter.all", "Все", "All"},
    {"rec.filter.race", "Гонки", "Race"},
    {"rec.filter.free", "Фристайл", "Freestyle"},
    {"rec.note", "Оба уровня доступны сразу. Рекорды — post-MVP.",
     "Both levels are available at once. Records are post-MVP."},
    {"rec.class_race", "гонка", "race"},
    {"rec.class_free", "фристайл", "freestyle"},
    {"set.title", "НАСТРОЙКИ", "SETTINGS"},
    {"set.tab.ui", "ИНТЕРФЕЙС", "INTERFACE"},
    {"set.tab.gfx", "ГРАФИКА", "GRAPHICS"},
    {"set.tab.input", "ВВОД", "INPUT"},
    {"set.tab.drone", "ДРОН / VTX", "DRONE / VTX"},
    {"set.tab.a11y", "ДОСТУПНОСТЬ", "ACCESSIBILITY"},
    {"set.tab.sys", "СИСТЕМА", "SYSTEM"},
    {"set.tab.audio", "ЗВУК", "AUDIO"},
    {"set.ui", "ИНТЕРФЕЙС", "INTERFACE"},
    {"set.gfx", "ГРАФИКА / ВИДЕО", "GRAPHICS / VIDEO"},
    {"set.input", "ВВОД / УПРАВЛЕНИЕ", "INPUT / CONTROL"},
    {"set.drone", "ДРОН · КАМЕРА · VTX", "DRONE · CAMERA · VTX"},
    {"set.a11y", "ДОСТУПНОСТЬ", "ACCESSIBILITY"},
    {"set.sys", "СИСТЕМА / О ПРОГРАММЕ", "SYSTEM / ABOUT"},
    {"set.lang", "Язык", "Language"},
    {"set.units", "Единицы", "Units"},
    {"set.hud_scale", "Масштаб HUD", "HUD scale"},
    {"set.osd_alpha", "Прозрачность OSD", "OSD opacity"},
    {"set.hints", "Подсказки", "Hints"},
    {"set.show_fps", "Показывать FPS", "Show FPS"},
    {"set.flight_log", "Писать логи полёта", "Write flight logs"},
    {"set.flight_log_tip",
     "Сохранять диагностический CSV-лог полёта (output/logs/<дата>/flight.csv и meta.json). "
     "По умолчанию ВЫКЛ. Явные --flight-log / --no-flight-log имеют приоритет.",
     "Save a diagnostic flight CSV log (output/logs/<date>/flight.csv and meta.json). "
     "OFF by default. Explicit --flight-log / --no-flight-log take priority."},
    {"set.anim", "Анимации UI", "UI animations"},
    {"set.audio", "Звук", "Audio"},
    {"set.audio_off", "ВЫКЛ · POST-MVP", "OFF · POST-MVP"},
    {"set.audio_tip",
     "Процедурный звук: моторы и пропеллеры, ветер, стартовые писки и бипер, общая громкость. "
     "Открывается в отдельном подэкране; хранится в settings_audio.json независимо от пресетов "
     "графики.",
     "Procedural sound: motors and propellers, wind, start-up beeps and buzzer, master volume. "
     "Opens in a separate sub-screen; stored in settings_audio.json independently of graphics "
     "presets."},
    {"set.audio_note_title", "ЗВУК", "AUDIO"},
    {"set.audio_note",
     "Процедурный звук без сэмплов. Изменения применяются сразу и сохраняются в settings_audio.json "
     "(web: fuckpv.audio.v1). При выключенном звуке остальные строки неактивны, значения "
     "сохраняются. Настройки звука не сбрасываются пресетами графики.",
     "Procedural sound without samples. Changes apply immediately and are saved to "
     "settings_audio.json (web: fuckpv.audio.v1). When sound is off the other rows are inactive "
     "and keep their values. Audio settings are not reset by graphics presets."},
    {"audio.enabled", "Звук", "Sound"},
    {"audio.enabled_tip",
     "Общий выключатель звука. При выключении остальные строки неактивны, но их значения "
     "сохраняются.",
     "Master sound switch. When off, the other rows are inactive but keep their values."},
    {"audio.master", "Общая громкость", "Master volume"},
    {"audio.master_tip",
     "Общая громкость 0–100 % (шаг 5 %); 100 % — номинальный уровень.",
     "Master volume 0–100 % (step 5 %); 100 % is nominal level."},
    {"audio.motors", "Моторы", "Motors"},
    {"audio.motors_tip",
     "Громкость моторного слоя (BLDC/ESC-партиалы и алиас ШИМ); не влияет на пропеллеры, ветер и "
     "события. 0 — выключить слой.",
     "Motor layer gain (BLDC/ESC partials and PWM alias); does not affect propellers, wind or "
     "events. 0 disables the layer."},
    {"audio.props", "Пропеллеры", "Propellers"},
    {"audio.props_tip",
     "Громкость пропеллерного слоя (BPF/supersaw, аэро-шум, свист и prop-wash); не влияет на "
     "моторы, ветер и события. 0 — выключить слой.",
     "Propeller layer gain (BPF/supersaw, aero noise, whistle and prop-wash); does not affect "
     "motors, wind or events. 0 disables the layer."},
    {"audio.wind", "Ветер", "Wind"},
    {"audio.wind_tip", "Громкость ветрового голоса; 0 — выключить ветер.",
     "Wind voice gain; 0 disables wind."},
    {"audio.beeps", "Писки и бипер", "Start-up beeps & buzzer"},
    {"audio.beeps_tip",
     "Громкость стартовых писков, arm/disarm, beacon и FC-бипера; 0 — выключить события "
     "(не путать с общим выключателем звука).",
     "Start-up beeps, arm/disarm, beacon and FC buzzer gain; 0 disables events (not the master "
     "sound switch)."},
    {"audio.beep_profile", "Профиль писков", "Start-up beep profile"},
    {"audio.beep_profile_tip",
     "Профиль стартовых писков: Bluejay melody (дефолт), BLHeli_S classic или Выкл "
     "(стартовые/arm-писки молчат, FC-бипер отдельно).",
     "Start-up beep profile: Bluejay melody (default), BLHeli_S classic or Off "
     "(start-up/arm beeps are silent, FC buzzer is separate)."},
    {"audio.quality", "Качество звука", "Audio quality"},
    {"audio.quality_tip",
     "Качество синтеза: Авто (Medium на desktop, Low в web/WASM), Low/Medium/High задают число "
     "гармоник, мод и состав постобработки. Oversampling настраивается отдельной строкой.",
     "Synthesis quality: Auto (Medium on desktop, Low in web/WASM); Low/Medium/High set harmonics, "
     "modes and post-processing. Oversampling is a separate row."},
    {"audio.oversampling", "Оверсэмплинг", "Oversampling"},
    {"audio.oversampling_tip",
     "Кратность передискретизации синтезных слоёв: Авто (по качеству: Low x2, Medium x4, High x8), "
     "x2, x4 или x8. Больше — меньше алиасинга, выше нагрузка CPU.",
     "Per-layer synthesis oversampling: Auto (by quality: Low x2, Medium x4, High x8), x2, x4 or "
     "x8. Higher reduces aliasing and costs more CPU."},
    {"audio.mute_unfocused", "Глушить без фокуса", "Mute when unfocused"},
    {"audio.mute_unfocused_tip",
     "Плавно глушить звук при потере фокуса окна; при возврате — плавный fade-in.",
     "Smoothly mute sound when the window loses focus; fade back in on return."},
    {"audio.profile_bluejay", "Bluejay melody", "Bluejay melody"},
    {"audio.profile_blheli_s", "BLHeli_S classic", "BLHeli_S classic"},
    {"audio.profile_off", "Выкл", "Off"},
    {"audio.quality_auto", "Авто", "Auto"},
    {"audio.quality_low", "Low", "Low"},
    {"audio.quality_medium", "Medium", "Medium"},
    {"audio.quality_high", "High", "High"},
    {"audio.os_auto", "Авто", "Auto"},
    {"audio.os_x2", "x2", "x2"},
    {"audio.os_x4", "x4", "x4"},
    {"audio.os_x8", "x8", "x8"},
    {"set.resolution", "Разрешение", "Resolution"},
    {"set.window_mode", "Режим окна", "Window mode"},
    {"set.quality", "Качество", "Quality"},
    {"gfx.preset", "Пресет графики", "Graphics preset"},
    {"gfx.reset", "Сброс к пресету", "Reset to preset"},
    {"gfx.reset_action", "СБРОСИТЬ К ПРЕСЕТУ", "RESET TO PRESET"},
    {"gfx.internal_scale", "Внутренний масштаб", "Internal scale"},
    {"gfx.render_quality", "Профиль рендера", "Render profile"},
    {"gfx.post", "Постобработка", "Post-processing"},
    {"gfx.post_title", "ПОСТОБРАБОТКА", "POST-PROCESSING"},
    {"gfx.post_master", "Общий переключатель", "Master switch"},
    {"gfx.post_master_tip",
     "Общий переключатель постобработки (18 настроек-эффектов: оптика 4 + VTX 11 + "
     "грейд 2 + rolling shutter 1; проходы в счётчик мастера не входят). "
     "Формат [x/18]: x — число включённых настроек; ← выключить все 18, → включить "
     "все 18, подтверждение — переключить. Сила числовых эффектов 0–300 % (шаг 25 %, "
     "0 = ВЫКЛ, 100 % = по умолчанию).",
     "Master post-processing switch (18 effect settings: optics 4 + VTX 11 + grade 2 + "
     "rolling shutter 1; passes are not counted in the master). "
     "Format [x/18]: x enabled; left disables all 18, right enables all 18, confirm "
     "toggles. Numeric effect strength 0–300 % (step 25 %, 0 = OFF, 100 % = default)."},
    {"gfx.post_note_title", "ПОСТОБРАБОТКА", "POST-PROCESSING"},
    {"gfx.post_note",
     "Все настройки постобработки (18 эффектов: оптика 4, VTX 11, грейд 2 и rolling "
     "shutter) доступны по отдельности; два прохода виньетки разделены — «Виньетка "
     "(оптика)» и «Виньетка (VTX)». 0 % = ВЫКЛ, 1..300 % = сила (стрелки — шаг 25 %, "
     "подтверждение — 0/100 %; 100 % = по умолчанию). Профиль камеры (дисторсия) и "
     "CRT/дизеринг — булевы ВКЛ/ВЫКЛ. Мастер и проходы показывают [x/N] — число "
     "включённых настроек; проход включён, пока в его группе есть хотя бы один "
     "эффект. FREEZE не реализован и в список не входит. Изменения применяются сразу "
     "и сохраняются в settings_graphics.json; Esc возвращает на экран «Графика/Видео».",
     "All post-processing settings (18 effects: optics 4, VTX 11, grade 2 and rolling "
     "shutter) are individually editable; the vignette is split into \"Vignette "
     "(optics)\" and \"Vignette (VTX)\". 0 % = OFF, 1..300 % = strength (arrows step "
     "25 %, confirm toggles 0/100 %; 100 % = default). Camera profile (distortion) and "
     "CRT/dither are booleans ON/OFF. The master switch and passes show [x/N] — enabled "
     "settings; a pass is on while its group has at least one effect. FREEZE is not "
     "implemented and is not listed. Changes apply live and are saved to "
     "settings_graphics.json; Esc returns to Graphics/Video."},
    {"gfx.post_optics", "Проход: оптика", "Pass: optics"},
    {"gfx.post_optics_tip",
     "Проход «Оптика»: общий переключатель группы из 4 эффектов — профиль камеры "
     "(дисторсия), виньетка (оптика), хром. аберрация, motion blur. Формат [x/4]; ← "
     "выключить все эффекты группы, → включить все, подтверждение — переключить. "
     "Проход включён, пока в группе есть хотя бы один эффект включён.",
     "Pass \"Optics\": master switch for a group of 4 effects — camera profile "
     "(distortion), lens vignette, chroma aberration, motion blur. Format [x/4]; left "
     "disables all group effects, right enables all, confirm toggles. The pass is on "
     "while the group has at least one effect enabled."},
    {"gfx.post_vtx", "Проход: VTX", "Pass: VTX"},
    {"gfx.post_vtx_tip",
     "Проход «VTX»: общий переключатель группы из 11 эффектов — виньетка (VTX), AGC, "
     "насыщенность, шум, снег, цветное размытие, звон, призрак, синхро-джиттер, грязь, "
     "интерлейс. Формат [x/11]; ← выключить все эффекты группы, → включить все, "
     "подтверждение — переключить. Проход включён, пока в группе есть хотя бы один "
     "эффект с силой > 0. Сила 0–300 % (шаг 25 %, 0 = ВЫКЛ, 100 % = по умолчанию).",
     "Pass \"VTX\": master switch for a group of 11 effects — analog vignette (VTX), "
     "AGC, saturation, noise, snow, chroma bleed, ringing, ghost, sync jitter, lens "
     "dirt, interlace. Format [x/11]; left disables all group effects, right enables "
     "all, confirm toggles. The pass is on while the group has at least one effect with "
     "strength > 0. Strength 0–300 % (step 25 %, 0 = OFF, 100 % = default)."},
    {"gfx.post_grade", "Проход: грейд", "Pass: grade"},
    {"gfx.post_grade_tip",
     "Проход «Грейд»: общий переключатель группы из 2 эффектов — CRT/скан-линии и "
     "дизеринг. Формат [x/2]; ← выключить оба, → включить оба, подтверждение — "
     "переключить. Проход включён, пока включён хотя бы один эффект группы.",
     "Pass \"Grade\": master switch for a group of 2 effects — CRT/scanlines and dither. "
     "Format [x/2]; left disables both, right enables both, confirm toggles. The pass "
     "is on while at least one group effect is enabled."},
    {"gfx.fx_agc", "Эффект: AGC", "Effect: AGC"},
    {"gfx.fx_agc_tip",
     "AGC (автоусиление аналогового сигнала) в проходе VTX: компенсирует падение "
     "уровня. Сила 0–300 % (шаг 25 %): 0 = ВЫКЛ, 100 % = значение по умолчанию, выше "
     "100 % усиливает в пределах допустимого диапазона.",
     "AGC (analog auto-gain) in the VTX pass: compensates level drop. Strength 0–300 % "
     "(step 25 %): 0 = OFF, 100 % = default, above 100 % amplifies within the valid "
     "range."},
    {"gfx.fx_crt", "Эффект: CRT/скан-линии", "Effect: CRT/scanlines"},
    {"gfx.fx_crt_tip",
     "CRT/скан-линии в проходе «Грейд»: имитация кинескопа (горизонтальные "
     "скан-линии). Булев эффект: ВКЛ/ВЫКЛ.",
     "CRT/scanlines in the Grade pass: CRT look (horizontal scanlines). Boolean effect: "
     "ON/OFF."},
    {"gfx.fx_profile_distortion", "Профиль камеры (дисторсия)", "Camera profile (distortion)"},
    {"gfx.fx_profile_distortion_tip",
     "Дисторсия объектива из выбранного профиля камеры (P1–P5) и border falloff; не "
     "влияет на FOV и остальные эффекты.",
     "Lens distortion from the selected camera profile (P1–P5) and border falloff; does "
     "not affect FOV or other effects."},
    {"gfx.fx_lens_vignette", "Виньетка (оптика)", "Vignette (optics)"},
    {"gfx.fx_lens_vignette_tip",
     "Линзовая виньетка прохода «Оптика» (post_optics): базовое затемнение краёв "
     "кадров в профиле HIGH 0.30 × сила, с клампом 0..1. Сила 0–300 % (шаг 25 %): "
     "0 = ВЫКЛ, 100 % = 0.30 (по умолчанию), 300 % = 0.90. Не влияет на аналоговый "
     "канал VTX — для него отдельная «Виньетка (VTX)».",
     "Lens vignette in the Optics pass (post_optics): base frame-edge darkening at HIGH "
     "0.30 × strength, clamped 0..1. Strength 0–300 % (step 25 %): 0 = OFF, 100 % = "
     "0.30 (default), 300 % = 0.90. Does not affect the analog VTX channel — use the "
     "separate \"Vignette (VTX)\" for that."},
    {"gfx.fx_vignette", "Виньетка (VTX)", "Vignette (VTX)"},
    {"gfx.fx_vignette_tip",
     "Аналоговая виньетка прохода «VTX» (post_vtx, mt_vl_post_strength): затемнение "
     "краёв по параметру радиолинка. Сила 0–300 % (шаг 25 %): 0 = ВЫКЛ, 100 % = "
     "значение по умолчанию, выше — усиливает в пределах диапазона. Не применяется к "
     "линзовой виньетке оптики — для неё отдельная «Виньетка (оптика)».",
     "Analog vignette in the VTX pass (post_vtx, mt_vl_post_strength): edge darkening "
     "from the radio-link parameter. Strength 0–300 % (step 25 %): 0 = OFF, 100 % = "
     "default, above amplifies within the valid range. Not applied to the optics lens "
     "vignette — use the separate \"Vignette (optics)\" for that."},
    {"gfx.fx_dither", "Эффект: дизеринг", "Effect: dither"},
    {"gfx.fx_dither_tip",
     "Дизеринг в проходе «Грейд»: рассеивание ступеней градиента. Булев эффект: "
     "ВКЛ/ВЫКЛ.",
     "Dither in the Grade pass: breaks up gradient banding. Boolean effect: ON/OFF."},
    {"gfx.fx_saturation", "Эффект: насыщенность", "Effect: saturation"},
    {"gfx.fx_saturation_tip",
     "Насыщенность цвета в проходе VTX. Сила 0–300 % (шаг 25 %): 0 = ВЫКЛ, "
     "100 % = значение по умолчанию, выше 100 % усиливает в пределах диапазона.",
     "Colour saturation in the VTX pass. Strength 0–300 % (step 25 %): 0 = OFF, "
     "100 % = default, above 100 % amplifies within the valid range."},
    {"gfx.fx_ca", "Эффект: хром. аберрация", "Effect: chroma aberration"},
    {"gfx.fx_ca_tip",
     "Хроматическая аберрация в проходе «Оптика»: цветной сдвиг по краям кадра. Сила "
     "0–300 % (шаг 25 %): 0 = ВЫКЛ, 100 % = по умолчанию.",
     "Chroma aberration in the Optics pass: colour shift at frame edges. Strength "
     "0–300 % (step 25 %): 0 = OFF, 100 % = default."},
    {"gfx.fx_noise", "Эффект: шум", "Effect: noise"},
    {"gfx.fx_noise_tip",
     "Шум аналогового тракта в проходе VTX. Сила 0–300 % (шаг 25 %): 0 = ВЫКЛ, "
     "100 % = по умолчанию.",
     "Analog link noise in the VTX pass. Strength 0–300 % (step 25 %): 0 = OFF, "
     "100 % = default."},
    {"gfx.fx_snow", "Эффект: снег", "Effect: snow"},
    {"gfx.fx_snow_tip",
     "«Снег» (импульсные белые точки) в проходе VTX. Сила 0–300 % (шаг 25 %): "
     "0 = ВЫКЛ, 100 % = по умолчанию.",
     "Snow (impulse white dots) in the VTX pass. Strength 0–300 % (step 25 %): 0 = OFF, "
     "100 % = default."},
    {"gfx.fx_chroma", "Эффект: цветное размытие", "Effect: chroma bleed"},
    {"gfx.fx_chroma_tip",
     "Цветное размытие (chroma bleed) в проходе VTX. Сила 0–300 % (шаг 25 %): "
     "0 = ВЫКЛ, 100 % = по умолчанию.",
     "Chroma bleed in the VTX pass. Strength 0–300 % (step 25 %): 0 = OFF, "
     "100 % = default."},
    {"gfx.fx_ringing", "Эффект: звон", "Effect: ringing"},
    {"gfx.fx_ringing_tip",
     "Звон (ringing) у контуров в проходе VTX. Сила 0–300 % (шаг 25 %): 0 = ВЫКЛ, "
     "100 % = по умолчанию.",
     "Ringing near edges in the VTX pass. Strength 0–300 % (step 25 %): 0 = OFF, "
     "100 % = default."},
    {"gfx.fx_ghost", "Эффект: призрак", "Effect: ghost"},
    {"gfx.fx_ghost_tip",
     "Призрак (ghost) — повторяющийся контур сигнала в проходе VTX. Сила 0–300 % "
     "(шаг 25 %): 0 = ВЫКЛ, 100 % = по умолчанию.",
     "Ghost — repeated signal outline in the VTX pass. Strength 0–300 % (step 25 %): "
     "0 = OFF, 100 % = default."},
    {"gfx.fx_sync", "Эффект: синхро-джиттер", "Effect: sync jitter"},
    {"gfx.fx_sync_tip",
     "Синхро-джиттер (срыв синхронизации строк и разрыв кадра) в проходе VTX. Сила "
     "0–300 % (шаг 25 %): 0 = ВЫКЛ, 100 % = по умолчанию.",
     "Sync jitter (line sync loss and frame tearing) in the VTX pass. Strength 0–300 % "
     "(step 25 %): 0 = OFF, 100 % = default."},
    {"gfx.fx_dirt", "Эффект: грязь на линзе", "Effect: lens dirt"},
    {"gfx.fx_dirt_tip",
     "Грязь на линзе/матрице в проходе VTX. Сила 0–300 % (шаг 25 %): 0 = ВЫКЛ, "
     "100 % = по умолчанию.",
     "Lens/sensor dirt in the VTX pass. Strength 0–300 % (step 25 %): 0 = OFF, "
     "100 % = default."},
    {"gfx.fx_interlace", "Эффект: интерлейс", "Effect: interlace"},
    {"gfx.fx_interlace_tip",
     "Интерлейс (чересстрочная развёртка) в проходе VTX. Сила 0–300 % (шаг 25 %): "
     "0 = ВЫКЛ, 100 % = по умолчанию.",
     "Interlace in the VTX pass. Strength 0–300 % (step 25 %): 0 = OFF, 100 % = default."},
    {"gfx.fx_motion_blur", "Эффект: motion blur", "Effect: motion blur"},
    {"gfx.fx_motion_blur_tip",
     "Motion blur в проходе «Оптика»: смазывание при вращении камеры (в покое не "
     "проявляется). Сила 0–300 % (шаг 25 %): 0 = ВЫКЛ, 100 % = по умолчанию.",
     "Motion blur in the Optics pass: smear while the camera rotates (not visible at "
     "rest). Strength 0–300 % (step 25 %): 0 = OFF, 100 % = default."},
    {"gfx.fx_rolling_shut", "Эффект: rolling shutter", "Effect: rolling shutter"},
    {"gfx.fx_rolling_shut_tip",
     "Rolling shutter вне групп проходов: применяется в вершинных шейдерах сцены до "
     "пост-проходов (деформация при быстром вращении). Сила 0–300 % (шаг 25 %): "
     "0 = ВЫКЛ, 100 % = по умолчанию.",
     "Rolling shutter outside the pass groups: applied in scene vertex shaders before "
     "post passes (distortion at fast rotation). Strength 0–300 % (step 25 %): 0 = OFF, "
     "100 % = default."},
    {"gfx.vis_mode", "Visibility prep", "Visibility prep"},
    {"gfx.vis_contrast", "Visibility: контраст", "Visibility: contrast"},
    {"gfx.vis_presharp", "Visibility: резкость", "Visibility: presharp"},
    {"gfx.preset_performance", "ПРОИЗВОДИТЕЛЬНОСТЬ", "PERFORMANCE"},
    {"gfx.preset_competitive", "СОРЕВНОВАТЕЛЬНЫЙ", "COMPETITIVE"},
    {"gfx.preset_balanced", "СБАЛАНСИРОВАННЫЙ", "BALANCED"},
    {"gfx.preset_quality", "КАЧЕСТВО", "QUALITY"},
    {"gfx.preset_high", "ВЫСОКОЕ", "HIGH"},
    {"gfx.preset_ultra", "УЛЬТРА", "ULTRA"},
    {"gfx.preset_true", "TRUE", "TRUE"},
    {"gfx.preset_custom", "ПОЛЬЗОВАТЕЛЬСКИЙ", "CUSTOM"},
    {"gfx.vis_val_off", "ВЫКЛ", "OFF"},
    {"gfx.vis_val_contrast", "КОНТРАСТ", "CONTRAST"},
    {"gfx.vis_val_presharp", "РЕЗКОСТЬ", "PRESHARP"},
    {"gfx.vis_val_contrast_presharp", "КОНТРАСТ+РЕЗКОСТЬ", "CONTRAST+PRESHARP"},
    {"gfx.tip_preset_performance",
     "Дефолт слабых GPU и 9600 GT: 25 % RT + visibility contrast and presharp. 60+ FPS по "
     "RESEARCH-09 на 9600 GT; на другой машине зависит от GPU.",
     "Weak GPU / 9600 GT default: 25 % RT + visibility contrast and presharp. 60+ FPS per "
     "RESEARCH-09 on 9600 GT; on other machines it depends on the GPU."},
    {"gfx.tip_preset_competitive",
     "30 % RT + лёгкие FPV-эффекты (виньетка/AGC) + visibility prep. Ориентир 9600 GT: 66–83 FPS "
     "(RESEARCH-09).",
     "30 % RT + light FPV effects (vignette/AGC) + visibility prep. 9600 GT reference: 66–83 FPS "
     "(RESEARCH-09)."},
    {"gfx.tip_preset_balanced",
     "35 % RT + FPV-эффекты и дизеринг + visibility prep. На 9600 GT 60+ не гарантируется в bando.",
     "35 % RT + FPV effects and dither + visibility prep. 60+ is not guaranteed in bando on 9600 "
     "GT."},
    {"gfx.tip_preset_quality",
     "40 % RT + FPV-эффекты/дизеринг + visibility prep. Для средних GPU; на 9600 GT с оговоркой.",
     "40 % RT + FPV effects/dither + visibility prep. For mid GPUs; on 9600 GT with a caveat."},
    {"gfx.tip_preset_high",
     "50 % RT + полный FPV-пост без scanlines + visibility prep. На 9600 GT ~48 FPS (не 60+); "
     "для средних/сильных GPU.",
     "50 % RT + full FPV post without scanlines + visibility prep. ~48 FPS on 9600 GT (not 60+); "
     "for mid/high GPUs."},
    {"gfx.tip_preset_ultra",
     "100 % native + полный пост (CA/AGC/CRT/scanlines/dither). Только вручную; на 9600 GT "
     "~13–16 FPS (не 60+).",
     "100 % native + full post (CA/AGC/CRT/scanlines/dither). Manual only; ~13–16 FPS on 9600 GT "
     "(not 60+)."},
    {"gfx.tip_preset_true",
     "100 % native + SSAA 1.25× (внутренний RT 125 %) + полный пост. Эталон; только вручную, "
     "на 9600 GT < 60 FPS.",
     "100 % native + 1.25× SSAA (125 % internal RT) + full post. Reference; manual only, "
     "< 60 FPS on 9600 GT."},
    {"gfx.tip_preset_custom",
     "Пользовательский: значения отличаются от пресета. Сброс к пресету — строка «Сбросить к "
     "пресету».",
     "Custom: values differ from the preset. Use Reset to preset to return."},
    {"gfx.scale_tip",
     "Внутренний масштаб RT 25–200 % (25 % = 480×270 при 1080p; 125 % = SSAA 1.25×). "
     "Применяется сразу.",
     "Internal RT scale 25–200 % (25 % = 480×270 at 1080p; 125 % = 1.25× SSAA). Applies live."},
    {"gfx.post_tip",
     "Открывает отдельный экран настроек постобработки: общий переключатель [x/18] "
     "(18 настроек-эффектов, проходы не считаются) и 3 прохода [x/N] (оптика 4, VTX "
     "11, грейд 2; rolling shutter вне групп). Сила эффектов 0–300 %, шаг 25 %, "
     "100 % = по умолчанию; [0/18] = NO_POST (максимальный FPS, без эффектов).",
     "Opens the separate post-processing settings screen: master switch [x/18] (18 "
     "effect settings, passes are not counted) and 3 passes [x/N] (optics 4, VTX 11, "
     "grade 2; rolling shutter outside the groups). Effect strength 0–300 %, step 25 %, "
     "100 % = default; [0/18] = NO_POST (max FPS, no effects)."},
    {"gfx.vis_tip",
     "Visibility prep работает до постобработки, независимо от post_optics (25–99 % RT): "
     "contrast и/или presharp; на 100 %/SSAA — no-op. Силы 0–2.",
     "Visibility prep runs before post-processing, independently of post_optics (25–99 % RT): "
     "contrast and/or presharp; no-op at 100 %/SSAA. Strengths 0–2."},
    {"gfx.window_tip",
     "Режим окна не привязан к пресету и применяется сразу после выбора (без перезапуска). "
     "Window добавляет ~9–13 мс present на слабых GPU.",
     "Window mode is independent of presets and applies immediately after selection (no restart). "
     "Window adds ~9–13 ms present cost on weak GPUs."},
    {"gfx.resolution_tip",
     "Разрешение окна/клиентской области не привязано к пресету и применяется сразу вместе с "
     "render target, UI, OSD и HUD (без перезапуска).",
     "Window/client resolution is independent of presets and applies immediately together with the "
     "render target, UI, OSD and HUD (no restart)."},
    {"gfx.cam_tip",
     "Профиль камеры P1–P5 подключается к линзе рендера (FOV/дисторсия) и хранится в "
     "settings_graphics.json.",
     "Camera profile P1–P5 drives the render lens (FOV/distortion) and is stored in "
     "settings_graphics.json."},
    {"gfx.notes_title", "ПОДСКАЗКИ И ПРЕДУПРЕЖДЕНИЯ", "HINTS AND WARNINGS"},
    {"gfx.note_title", "ПРЕСЕТЫ ГРАФИКИ", "GRAPHICS PRESETS"},
    {"gfx.note_body",
     "7 пресетов: Performance/Competitive/Balanced/Quality/High/Ultra/True; любое изменение "
     "настройки → «Пользовательский» (Custom), сброс возвращает к пресету. Окно/разрешение "
     "наверху экрана, VSync — независимы от пресетов; все настройки применяются сразу без "
     "перезапуска. Хранится в settings_graphics.json.",
     "7 presets: Performance/Competitive/Balanced/Quality/High/Ultra/True; editing any setting "
     "switches to Custom, reset returns to the preset. Window/resolution at the top of the screen "
     "and VSync are independent of presets; all settings apply live without restart. Stored in "
     "settings_graphics.json."},
    {"gfx.note_first_run",
     "Первый запуск: выбран пресет «Производительность» (25 % + visibility prep).",
     "First run: Performance preset selected (25 % + visibility prep)."},
    {"gfx.note_custom",
     "Пользовательский режим: значения вне пресета; автоматический golden его не покрывает.",
     "Custom mode: values are outside the preset; automatic golden does not cover it."},
    {"gfx.warn_9600_high",
     "GeForce 9600 GT: High ≈ 48 FPS — не 60+ (RESEARCH-09); выбор только вручную.",
     "GeForce 9600 GT: High ≈ 48 FPS — not 60+ (RESEARCH-09); manual choice only."},
    {"gfx.warn_9600_ultra",
     "GeForce 9600 GT: Ultra/True ≈ 13–16 FPS — не для 60+ (RESEARCH-09); выбор только вручную.",
     "GeForce 9600 GT: Ultra/True ≈ 13–16 FPS — not for 60+ (RESEARCH-09); manual choice only."},
    {"gfx.warn_gpu_depends",
     "High/Ultra/True: ожидаемый FPS зависит от GPU; на 9600 GT 60+ не будет.",
     "High/Ultra/True: expected FPS depends on the GPU; 60+ is not expected on 9600 GT."},
    {"gfx.warn_ssaa",
     "SSAA > 100 % (True): тяжелее native; на слабых GPU ожидаемый FPS зависит от GPU.",
     "SSAA > 100 % (True): heavier than native; on weak GPUs expected FPS depends on the GPU."},
    {"gfx.warn_vis_off",
     "Масштаб < 100 % и visibility prep ВЫКЛ: 60+ на слабых GPU/bando не гарантируется, это "
     "Custom.",
     "Scale < 100 % with visibility prep OFF: 60+ on weak GPUs/bando is not guaranteed; this is "
     "Custom."},
    {"gfx.warn_no_post",
     "Постобработка выключена (NO_POST): максимальный FPS, аналоговые эффекты/CRT отключены.",
     "Post-processing is off (NO_POST): maximum FPS, analog effects/CRT disabled."},
    {"gfx.hint_borderless",
     "Для Performance/Competitive рекомендуется borderless/fullscreen (окно добавляет ~9–13 мс).",
     "Borderless/fullscreen is recommended for Performance/Competitive (window adds ~9–13 ms)."},
    {"gfx.note_gpu_weak",
     "Обнаружен слабый GPU/9600 GT: рекомендуется Performance; пресеты не блокируются.",
     "Weak GPU / 9600 GT detected: Performance is recommended; presets are not blocked."},
    {"set.vsync", "VSync", "VSync"},
    {"set.flight_hud", "HUD в полёте", "Flight HUD"},
    {"set.flight_hud_tip",
     "Показывать HUD в полёте (верхняя и нижняя плашки, стики, подсказки). При ВЫКЛ скрывается "
     "весь HUD, кроме статистики по F3. Хранится в settings_graphics.json.",
     "Show the in-flight HUD (top and bottom bars, sticks, hints). When OFF the whole HUD is "
     "hidden except F3 stats. Stored in settings_graphics.json."},
    {"set.crosshair", "Прицел", "Crosshair"},
    {"set.crosshair_tip",
     "Крестик-прицел по центру экрана в полёте: ВЫКЛ, цветом UI (тонкий чёткий крестик) или "
     "инверсией среднего цвета квадрата под прицелом (весь крестик строго одного цвета). Не "
     "зависит от HUD. Хранится в settings_graphics.json.",
     "Center-screen crosshair in flight: OFF, UI color (thin crisp crosshair), or inverted average "
     "color of the square under the crosshair (the whole crosshair is strictly one color). "
     "Independent of the HUD. Stored in settings_graphics.json."},
    {"set.crosshair_ui", "ЦВЕТ UI", "UI COLOR"},
    {"set.crosshair_invert", "ИНВЕРСИЯ", "INVERTED"},
    {"set.osd", "OSD", "OSD"},
    {"set.osd_mode", "Режим OSD", "OSD mode"},
    {"set.camera_profile", "Профиль камеры", "Camera profile"},
    {"set.camera_fov", "FOV камеры", "Camera FOV"},
    {"set.camera_tilt", "Угол камеры", "Camera tilt"},
    {"set.camera_fov_tip",
     "Горизонтальный FOV рендер-камеры, 60–150° (по умолчанию 110°); в полёте ←/→.",
     "Horizontal render camera FOV, 60–150° (default 110°); in flight ←/→."},
    {"set.camera_tilt_tip",
     "Угол подъёма камеры (tilt), 0–60° (по умолчанию 30°); в полёте ↑/↓.",
     "Camera up-tilt, 0–60° (default 30°); in flight ↑/↓."},
    {"set.scanlines", "Скан-линии", "Scanlines"},
    {"set.crt", "CRT-эффекты", "CRT effects"},
    {"set.device", "Устройство", "Device"},
    {"set.stick_mode", "Режим стиков", "Stick mode"},
    {"set.calibration", "Мастер калибровки", "Calibration wizard"},
    {"set.bindings", "Привязки функций", "Function bindings"},
    {"set.deadzone", "Мёртвая зона", "Deadzone"},
    {"set.trim", "Trim / endpoints", "Trim / endpoints"},
    {"set.dz_roll", "Мёртвая зона: крен", "Deadzone: roll"},
    {"set.dz_pitch", "Мёртвая зона: тангаж", "Deadzone: pitch"},
    {"set.dz_yaw", "Мёртвая зона: рысканье", "Deadzone: yaw"},
    {"set.dz_thr", "Мёртвая зона: газ", "Deadzone: throttle"},
    {"set.trim_roll", "Трим: крен", "Trim: roll"},
    {"set.trim_pitch", "Трим: тангаж", "Trim: pitch"},
    {"set.trim_yaw", "Трим: рысканье", "Trim: yaw"},
    {"set.trim_thr", "Трим: газ", "Trim: throttle"},
    {"set.inv_roll", "Инверсия: крен", "Invert: roll"},
    {"set.inv_pitch", "Инверсия: тангаж", "Invert: pitch"},
    {"set.inv_yaw", "Инверсия: рысканье", "Invert: yaw"},
    {"set.inv_thr", "Инверсия: газ", "Invert: throttle"},
    {"set.reset_cal", "Сбросить калибровку", "Reset calibration"},
    {"set.repeat_delay", "Задержка автоповтора", "Repeat delay"},
    {"set.repeat_rate", "Шаг автоповтора", "Repeat rate"},
    {"set.invert_y", "Инверсия стика Y", "Invert stick Y"},
    {"set.preset", "Пресет дрона", "Drone preset"},
    {"set.vtx_power", "Мощность VTX", "VTX power"},
    {"set.vtx_snr", "VTX SNR (дБ)", "VTX SNR (dB)"},
    {"set.vtx_snr_tip",
     "Постоянный SNR видеотракта для теста, −10…60 дБ (по умолчанию 40, шаг 1 дБ); "
     "стрелки ←/→. В полёте также [ / ] или − / =.",
     "Fixed video-link SNR for testing, −10…60 dB (default 40, step 1 dB); "
     "arrows ←/→. In flight also [ / ] or − / =."},
    {"set.unit_db", "дБ", "dB"},
    {"set.antenna", "Антенна", "Antenna"},
    {"set.frequency", "Частота", "Frequency"},
    {"set.mass_tw", "Масса · T/W", "Mass · T/W"},
    {"set.pid_rates", "PID и рейты", "PID & rates"},
    {"set.garage_parts", "Гараж и комплектующие", "Garage & parts"},
    {"set.bf_bridge", "Betaflight Configurator", "Betaflight Configurator"},
    {"set.bf_connect", "ПОДКЛЮЧИТЬ", "CONNECT"},
    /* T-219: экран «Профиль управления» (ADR-047) */
    {"set.ctrl.title", "ПРОФИЛЬ УПРАВЛЕНИЯ", "CONTROL PROFILE"},
    {"set.ctrl.apply", "Применить изменения", "Apply changes"},
    {"set.ctrl.discard", "Отменить правки", "Discard edits"},
    {"set.ctrl.reset", "Сбросить к дефолту класса", "Reset to class default"},
    {"set.ctrl.refresh", "Обновить из BF", "Refresh from BF"},
    {"set.ctrl.profile", "Профиль", "Profile"},
    {"set.ctrl.dirty", "ЕСТЬ ПРАВКИ", "UNSAVED"},
    {"set.ctrl.clean", "НЕТ ПРАВОК", "CLEAN"},
    {"set.ctrl.note_title", "BF — ИСТОЧНИК ИСТИНЫ", "BF IS SOURCE OF TRUTH"},
    {"set.ctrl.note",
     "UI читает и пишет параметры контура в Betaflight: PID, PID advanced (TPA/AG/FF), "
     "рейты, фильтры, моторные концы. Правки применяются только по «Применить» "
     "(live-apply без reboot в disarm, readback и откат при ошибке, сохранение в EEPROM и "
     "JSON-снимок). Общие настройки (AUX/привязки/RC/OSD/Blackbox/serial/features) не входят. "
     "Внешние правки Configurator/CLI имеют приоритет: снимок обновляется из BF.",
     "UI reads and writes control-loop parameters in Betaflight: PID, PID advanced "
     "(TPA/AG/FF), rates, filters, motor endpoints. Edits are applied only via Apply "
     "(live-apply without reboot while disarmed, readback and rollback on error, EEPROM save "
     "and JSON snapshot). Shared settings (AUX/bindings/RC/OSD/Blackbox/serial/features) are "
     "not included. External Configurator/CLI edits win: the snapshot is updated from BF."},
    {"set.ctrl.warn_external",
     "BF изменён извне (Configurator/CLI): показаны актуальные PG, снимок обновлён из BF.",
     "BF changed externally (Configurator/CLI): actual PG shown, snapshot updated from BF."},
    {"set.ctrl.armed_block", "ARM/полёт: изменение PID/рейтов/фильтров запрещено.",
     "ARM/flight: changing PID/rates/filters is disabled."},
    {"set.ctrl.confirm_title", "НЕСОХРАНЁННЫЕ ПРАВКИ ПРОФИЛЯ", "UNSAVED PROFILE EDITS"},
    {"set.ctrl.confirm_preset",
     "Есть несохранённые правки параметров контура. Сменить дрон без сохранения?",
     "There are unsaved control-loop edits. Switch drone without saving?"},
    {"set.ctrl.confirm_exit",
     "Есть несохранённые правки параметров контура. Выйти из настроек без сохранения?",
     "There are unsaved control-loop edits. Leave settings without saving?"},
    {"set.ctrl.confirm_quit",
     "Есть несохранённые правки параметров контура. Выйти из приложения без сохранения?",
     "There are unsaved control-loop edits. Quit without saving?"},
    {"set.ctrl.roll_p", "КРЕН P", "ROLL P"},
    {"set.ctrl.roll_i", "КРЕН I", "ROLL I"},
    {"set.ctrl.roll_d", "КРЕН D", "ROLL D"},
    {"set.ctrl.roll_f", "КРЕН F", "ROLL F"},
    {"set.ctrl.roll_d_min", "КРЕН D_MIN", "ROLL D_MIN"},
    {"set.ctrl.pitch_p", "ТАНГАЖ P", "PITCH P"},
    {"set.ctrl.pitch_i", "ТАНГАЖ I", "PITCH I"},
    {"set.ctrl.pitch_d", "ТАНГАЖ D", "PITCH D"},
    {"set.ctrl.pitch_f", "ТАНГАЖ F", "PITCH F"},
    {"set.ctrl.pitch_d_min", "ТАНГАЖ D_MIN", "PITCH D_MIN"},
    {"set.ctrl.yaw_p", "РЫСКАНЬЕ P", "YAW P"},
    {"set.ctrl.yaw_i", "РЫСКАНЬЕ I", "YAW I"},
    {"set.ctrl.yaw_d", "РЫСКАНЬЕ D", "YAW D"},
    {"set.ctrl.yaw_f", "РЫСКАНЬЕ F", "YAW F"},
    {"set.ctrl.yaw_d_min", "РЫСКАНЬЕ D_MIN", "YAW D_MIN"},
    {"set.ctrl.roll_rc_rate", "КРЕН RC RATE", "ROLL RC RATE"},
    {"set.ctrl.pitch_rc_rate", "ТАНГАЖ RC RATE", "PITCH RC RATE"},
    {"set.ctrl.yaw_rc_rate", "РЫСКАНЬЕ RC RATE", "YAW RC RATE"},
    {"set.ctrl.roll_rate", "КРЕН RATE", "ROLL RATE"},
    {"set.ctrl.pitch_rate", "ТАНГАЖ RATE", "PITCH RATE"},
    {"set.ctrl.yaw_rate", "РЫСКАНЬЕ RATE", "YAW RATE"},
    {"set.ctrl.roll_expo", "КРЕН EXPO", "ROLL EXPO"},
    {"set.ctrl.pitch_expo", "ТАНГАЖ EXPO", "PITCH EXPO"},
    {"set.ctrl.yaw_expo", "РЫСКАНЬЕ EXPO", "YAW EXPO"},
    {"set.ctrl.tpa_rate", "TPA rate %", "TPA rate %"},
    {"set.ctrl.tpa_bp", "TPA breakpoint µs", "TPA breakpoint µs"},
    {"set.ctrl.ag_gain", "Anti-gravity gain", "Anti-gravity gain"},
    {"set.ctrl.ff_boost", "FF boost", "FF boost"},
    {"set.ctrl.gyro_lpf_min", "Gyro LPF min Hz", "Gyro LPF min Hz"},
    {"set.ctrl.gyro_lpf_max", "Gyro LPF max Hz", "Gyro LPF max Hz"},
    {"set.ctrl.dterm_lpf_min", "D-term LPF min Hz", "D-term LPF min Hz"},
    {"set.ctrl.dterm_lpf_max", "D-term LPF max Hz", "D-term LPF max Hz"},
    {"set.ctrl.minthrottle", "Min throttle µs", "Min throttle µs"},
    {"set.ctrl.maxthrottle", "Max throttle µs", "Max throttle µs"},
    {"set.ctrl.mincommand", "Min command µs", "Min command µs"},
    {"set.bf_disconnect", "ОТКЛЮЧИТЬ", "DISCONNECT"},
    {"set.bf_unavailable", "ТОЛЬКО BETAFLIGHT", "BETAFLIGHT ONLY"},
    {"set.bf_note_title", "BETAFLIGHT CONFIGURATOR", "BETAFLIGHT CONFIGURATOR"},
    {"set.bf_note",
     "Горячее подключение Configurator 10.x по TCP 127.0.0.1:5761 "
     "(tcp://127.0.0.1:5761) к текущему SITL. Только Betaflight-сборка.",
     "Hot-connect Configurator 10.x over TCP 127.0.0.1:5761 "
     "(tcp://127.0.0.1:5761) to the running SITL. Betaflight build only."},
    {"set.bf_status_off", "ОТКЛЮЧЕНО", "DISCONNECTED"},
    {"set.bf_status_on", "ОЖИДАНИЕ CONFIGURATOR", "WAITING FOR CONFIGURATOR"},
    {"set.bf_status_err", "ОШИБКА", "ERROR"},
    {"set.bf_status_unavail", "НЕДОСТУПНО", "UNAVAILABLE"},
    {"set.bf_err_busy", "ПОРТ ЗАНЯТ", "PORT BUSY"},
    {"set.bf_err_start", "СБОЙ ЗАПУСКА МОСТА", "BRIDGE START FAILED"},
    {"set.bf_err_unavail", "НУЖНА BETAFLIGHT-СБОРКА", "BETAFLIGHT BUILD REQUIRED"},
    {"set.bf_notice_started", "МОСТ ЗАПУЩЕН", "BRIDGE STARTED"},
    {"set.bf_notice_stopped", "МОСТ ОСТАНОВЛЕН", "BRIDGE STOPPED"},
    {"set.bf_notice_busy", "ОШИБКА: ПОРТ ЗАНЯТ", "ERROR: PORT BUSY"},
    {"set.bf_notice_start", "ОШИБКА ЗАПУСКА МОСТА", "ERROR: BRIDGE START FAILED"},
    {"set.bf_notice_unavail", "НЕДОСТУПНО: НУЖНА BETAFLIGHT-СБОРКА",
     "UNAVAILABLE: BETAFLIGHT BUILD REQUIRED"},
    {"set.flicker", "Снижение мерцания CRT", "Reduce CRT flicker"},
    {"set.stick_indicators", "Индикаторы стиков", "Stick indicators"},
    {"set.flashes", "Вспышки и анимации", "Flashes & animations"},
    {"set.version", "Версия", "Version"},
    {"set.engine", "Движок", "Engine"},
    {"set.fc", "FC", "FC"},
    {"set.licenses", "Лицензии", "Licenses"},
    {"set.reset", "Сбросить настройки", "Reset settings"},
    {"set.quit", "Выход из приложения", "Quit app"},
    {"set.on", "ВКЛ", "ON"},
    {"set.off", "ВЫКЛ", "OFF"},
    {"set.run", "ВЫПОЛНИТЬ", "RUN"},
    {"set.open", "ОТКРЫТЬ", "OPEN"},
    {"set.open_postmvp", "ОТКРЫТЬ · POST-MVP", "OPEN · POST-MVP"},
    {"set.postmvp", "POST-MVP", "POST-MVP"},
    {"set.quit_action", "ВЫХОД", "QUIT"},
    {"set.module_planner", "ОБЪЯВЛЕНИЕ", "ANNOUNCEMENT"},
    {"set.module_check", "ПРОВЕРКА", "CHECK"},
    {"set.viewport", "ОКОННЫЙ", "WINDOWED"},
    {"set.osd_realistic", "РЕАЛИСТИЧНЫЙ", "REALISTIC"},
    {"set.units_metric", "м/с, м", "m/s, m"},
    {"set.units_aviation", "км/ч, футы", "km/h, ft"},
    {"set.crt_low", "СЛАБЫЕ", "LOW"},
    {"set.crt_reduced", "УМЕНЬШЕНЫ", "REDUCED"},
    {"set.defaults_note_title", "ЗНАЧЕНИЯ ПО УМОЛЧАНИЮ", "DEFAULTS"},
    {"set.defaults_note",
     "RU · м/с, м · подсказки ВКЛ · FPS ВЫКЛ. Общие UI/язык/единицы/доступность — "
     "settings_ui.json; "
     "графика/окно/OSD/камера — settings_graphics.json; HUD в полёте — вкладка «Интерфейс», "
     "хранится в settings_graphics.json; мощность VTX — settings_ui.json.",
     "RU · m/s, m · hints ON · FPS OFF. General UI/language/units/a11y live in settings_ui.json; "
     "graphics/window/OSD/camera live in settings_graphics.json; flight HUD lives on the "
     "Interface tab and is stored in settings_graphics.json; VTX power in settings_ui.json."},
    {"set.cam_note_title", "ПРОФИЛИ КАМЕР P1–P5", "CAMERA PROFILES P1–P5"},
    {"set.cam_note",
     "P1 CADDX RATEL 2 · P2 FOXEER PREDATOR 5 M8 · P3 RUNCAM PHOENIX 2 SP · P4 FOXEER TOOTHLESS 2 "
     "WIDE · P5 CADDX ANT. P3/P4 имеют 16:9 CROP-варианты (T-069). Реалистичный OSD вжигается до "
     "VTX-помех; читаемый — чистый после грейда (ADR-035/036).",
     "P1 CADDX RATEL 2 · P2 FOXEER PREDATOR 5 M8 · P3 RUNCAM PHOENIX 2 SP · P4 FOXEER TOOTHLESS 2 "
     "WIDE · P5 CADDX ANT. P3/P4 have 16:9 CROP variants (T-069). Realistic OSD burns in before "
     "VTX noise; readable OSD is clean after grade (ADR-035/036)."},
    {"set.input_binds_title", "ПРИВЯЗКИ КЛАВИШ (ФИКСИРОВАНЫ)", "KEY BINDINGS (FIXED)"},
    {"set.input_note_title", "СТИКИ И СВИТЧИ", "STICKS AND SWITCHES"},
    {"set.input_note",
     "Стики меню: E/A — фокус, R — значение; SA/SB — подтвердить/назад. AUX1 (ARM) не используется "
     "UI. Клавиатура, HID и геймпад равноправны.",
     "Menu sticks: E/A focus, R value; SA/SB confirm/back. AUX1 (ARM) is never used by UI. "
     "Keyboard, HID and gamepad are equal."},
    {"set.deadzone_tip",
     "Мёртвая зона канала HID отдельно по каждой оси (0–30 %, шаг 1 %). Хранится в "
     "settings_calibration.json вместе с тримом и инверсией.",
     "Per-axis HID channel deadzone (0–30 %, step 1 %). Stored in settings_calibration.json "
     "together with trim and inversion."},
    {"set.flicker_tip",
     "Отключает мерцание скан-линий и интерлейс; связано с профилем качества и "
     "RR_FLAG_OSD_READABLE.",
     "Disables scanline flicker and interlace; tied to quality profile and RR_FLAG_OSD_READABLE."},
    {"set.reset_tip",
     "Сбрасывает settings_ui.json и settings_graphics.json (UI, графику к Performance, VTX) к "
     "значениям по умолчанию; калибровка хранится отдельно.",
     "Resets settings_ui.json and settings_graphics.json (UI, graphics to Performance, VTX) to "
     "defaults; calibration is stored separately."},
    {"set.drone_note_title", "ИСТОЧНИК ДАННЫХ", "DATA SOURCE"},
    {"set.drone_note",
     "presets/drone_*.json → video_link (T-082): мощность VTX редактируется (23/27/30 дБм), "
     "антенна/частота/масса — чтение из пресета; PID/рейты в bf-сборке читаются из Betaflight. "
     "Профиль камеры P1–P5 применяется к линзе рендера (T-114); гараж — post-MVP.",
     "presets/drone_*.json → video_link (T-082): VTX power is editable (23/27/30 dBm), "
     "antenna/frequency/mass are read from the preset; PID/rates in the bf build come from "
     "Betaflight. Camera profile P1–P5 drives the render lens (T-114); garage is post-MVP."},
    {"set.a11y_note_title", "ДОСТУПНОСТЬ", "ACCESSIBILITY"},
    {"set.a11y_note",
     "WCAG 2.x: основной текст ≥ 7:1 (AAA), dim ≥ 4.5:1 (AA), фокус ≥ 3:1. Здесь только снижение "
     "мерцания и вспышек; OSD/CRT/скан-линии и индикаторы стиков — во вкладках «Графика» и "
     "«Интерфейс» (единый источник истины, T-114).",
     "WCAG 2.x: body text ≥ 7:1 (AAA), dim ≥ 4.5:1 (AA), focus ≥ 3:1. Only flicker and flashes "
     "live here; OSD/CRT/scanlines and stick indicators are on Graphics and Interface (single "
     "source of truth, T-114)."},
    {"set.sys_lic_title", "ЛИЦЕНЗИИ И СБОРКА", "LICENSES AND BUILD"},
    {"set.sys_note_title", "ИСТОЧНИКИ", "SOURCES"},
    {"set.sys_note",
     "Полный текст лицензий — в LICENSES/ и SOURCE_OFFER.md; TTF в дистрибутив не входят.",
     "Full license texts live in LICENSES/ and SOURCE_OFFER.md; TTF files are not shipped."},
    {"set.foot_ui",
     "Изменения применяются сразу и сохраняются на выходе (Esc). HUD в полёте — здесь; OSD — на "
     "вкладке «Графика»; звук — на вкладке «Система».",
     "Changes apply immediately and are saved on exit (Esc). Flight HUD lives here; OSD is on "
     "Graphics; audio is on System."},
    {"set.foot_gfx",
     "Пресет/окно/разрешение/масштаб/пост/visibility/VSync/OSD/камера применяются сразу. "
     "Хранится в settings_graphics.json; любое изменение → Custom.",
     "Preset/window/resolution/scale/post/visibility/VSync/OSD/camera apply immediately. "
     "Stored in settings_graphics.json; any edit → Custom."},
    {"set.foot_input",
     "Мёртвая зона 0.05–0.40 (умолч. 0.15); автоповтор 100–1500 мс / 40–300 мс. Режим стиков MODE "
     "2 (по умолч.), 1/3/4 реально меняют оси полёта.",
     "Deadzone 0.05–0.40 (default 0.15); repeat 100–1500 ms / 40–300 ms. Stick mode MODE 2 "
     "(default); 1/3/4 actually remap flight axes."},
    {"set.foot_drone",
     "Пресет меняется также на экране УРОВНИ и применяется к следующему полёту. Мощность VTX "
     "влияет на видеотракт; PID/рейты (bf) — чтение из Betaflight; гараж — post-MVP.",
     "The preset can also be changed on LEVELS and applies to the next flight. VTX power feeds "
     "the video link; PID/rates (bf) are read from Betaflight; garage is post-MVP."},
    {"set.foot_a11y",
     "Доступность не меняет физику и управление. OSD/CRT/скан-линии — во вкладке «Графика»; "
     "индикаторы стиков — во вкладке «Интерфейс».",
     "Accessibility does not change physics or controls. OSD/CRT/scanlines live on Graphics; "
     "stick indicators live on Interface."},
    {"set.foot_sys",
     "Настройки сохраняются на выходе (Esc). Сброс возвращает значения по умолчанию. Сторонние "
     "компоненты и лицензии перечислены для соблюдения GPL-3.0-or-later и OFL 1.1.",
     "Settings are saved on exit (Esc). Reset restores defaults. Third-party components and "
     "licenses are listed to comply with GPL-3.0-or-later and OFL 1.1."},
    {"cal.title", "МАСТЕР КАЛИБРОВКИ", "CALIBRATION WIZARD"},
    {"cal.subtitle", "ШАГ %u/6 · %s", "STEP %u/6 · %s"},
    {"cal.steps", "ЭТАПЫ", "STEPS"},
    {"cal.device", "Устройство", "Device"},
    {"cal.center", "Центр стиков", "Center sticks"},
    {"cal.extremes", "Края и углы", "Extremes & corners"},
    {"cal.directions", "Направления осей", "Axis directions"},
    {"cal.deadzone", "Мёртвая зона / trim", "Deadzone / trim"},
    {"cal.verify", "Проверка и сохранение", "Verify & save"},
    {"cal.device_inst", "Проверьте подключение пульта и назначение осей. Нажмите «Далее».",
     "Check radio connection and stick assignment. Press Next."},
    {"cal.center_inst", "Отпустите стики и не двигайте их. Центр будет зафиксирован.",
     "Release the sticks and keep them still. Center will be captured."},
    {"cal.extremes_inst",
     "Переведите крен, тангаж, газ и рысканье в крайние положения (все 4 угла и полный газ), "
     "затем верните в центр.",
     "Move roll, pitch, throttle and yaw to their extremes (all 4 corners and full throttle), "
     "then return to center."},
    {"cal.directions_inst",
     "По очереди потяните: крен вправо, тангаж вверх, газ вверх, рысканье "
     "вправо.",
     "In order, pull: roll right, pitch up, throttle up, yaw right."},
    {"cal.dir_roll_right", "Потяните крен вправо", "Pull roll to the right"},
    {"cal.dir_pitch_up", "Потяните тангаж вверх", "Pull pitch up"},
    {"cal.dir_throttle_up", "Поднимите газ вверх", "Move throttle up"},
    {"cal.dir_yaw_right", "Потяните рысканье вправо", "Pull yaw to the right"},
    {"cal.dir_done", "Все оси захвачены. Нажмите «Далее».", "All axes captured. Press Next."},
    {"cal.throttle_inst", "Переведите газ в минимум и максимум, затем в центр.",
     "Move throttle to minimum and maximum, then to center."},
    {"cal.deadzone_inst",
     "↑↓ — выбор поля, ←→ — изменение: мёртвая зона (%), трим (%) и инверсия отдельно по каждой "
     "оси.",
     "↑↓ selects a field, ←→ changes it: deadzone (%), trim (%) and inversion per axis."},
    {"cal.verify_inst", "Проверьте значения и сохраните профиль. Отмена не сохраняет изменения.",
     "Review values and save the profile. Cancel discards changes."},
    {"cal.step_progress", "ШАГ %u ИЗ 6 · %u %%", "STEP %u OF 6 · %u %%"},
    {"cal.hold_note",
     "Таймаута шага нет. Удерживайте стик у края до фиксации. Esc — отмена без сохранения.",
     "No step timeout. Hold the stick at the edge until captured. Esc cancels without saving."},
    {"cal.save_file", "Файл калибровки", "Calibration file"},
    {"cal.save_file_value", "settings_calibration.json", "settings_calibration.json"},
    {"cal.verify_title", "ПРОВЕРКА", "VERIFY"},
    {"cal.captured", "Захват", "Captured"},
    {"cal.center_drift", "Уход центра", "Center drift"},
    {"cal.center_drift_tip",
     "Дрейф центра после калибровки. Норма ≤ 3 %; при большем отклонении повторите шаг 2.",
     "Center drift after calibration. Norm ≤ 3 %; if larger, retry step 2."},
    {"cal.step_timeout", "Таймаут шага", "Step timeout"},
    {"cal.next", "ДАЛЕЕ →", "NEXT →"},
    {"cal.back", "← НАЗАД", "← BACK"},
    {"cal.retry", "ПОВТОР ШАГА", "RETRY STEP"},
    {"cal.cancel", "ОТМЕНА", "CANCEL"},
    {"cal.cancel_note",
     "Отмена не сохраняет калибровку. Сохранение — шаг 6: settings_calibration.json и профиль HID.",
     "Cancel discards calibration. Save — step 6: settings_calibration.json and HID profile."},
    {"cal.no_device", "Устройство не подключено", "No device connected"},
    {"cal.timeout_err", "Таймаут шага", "Step timeout"},
    {"cal.hint_edge",
     "Край фиксируется удержанием нужной оси в любом направлении; если ось не доходит до края, "
     "проверьте MIXES на пульте и повторите шаг.",
     "The edge is captured by holding any axis in any direction; if an axis does not reach the "
     "edge, check MIXES on the radio and retry."},
    {"cal.saved", "Профиль сохранён", "Profile saved"},
    {"set.cal_status_title", "СТАТУС КАЛИБРОВКИ", "CALIBRATION STATUS"},
    {"cal.status_exempt", "КЛАВИАТУРА/ТЕСТ — КАЛИБРОВКА НЕ ТРЕБУЕТСЯ",
     "KEYBOARD/TEST — CALIBRATION NOT REQUIRED"},
    {"cal.status_ok", "КАЛИБРОВКА: ОК", "CALIBRATION: OK"},
    {"cal.status_required", "ТРЕБУЕТСЯ КАЛИБРОВКА — УПРАВЛЕНИЕ ЗАБЛОКИРОВАНО",
     "CALIBRATION REQUIRED — CONTROLS BLOCKED"},
    {"cal.status_shared", "ОБЩАЯ ЗАПИСЬ КАЛИБРОВКИ (НЕТ УНИКАЛЬНОГО SERIAL)",
     "SHARED CALIBRATION RECORD (NO UNIQUE SERIAL)"},
    {"cal.status_shared_tip",
     "Устройство без уникального serial использует общую запись по VID:PID/usage/"
     "дескриптору; одинаковые пульты делят калибровку.",
     "A device without a unique serial uses a shared record by VID:PID/usage/descriptor; "
     "identical radios share the calibration."},
    {"cal.status_required_hint", "Откройте «Ввод → Мастер калибровки».",
     "Open Input → Calibration wizard."},
    {"cal.status_key", "Ключ", "Key"},
{"hid.link_blocked",
 "ТРЕБУЕТСЯ КАЛИБРОВКА ПУЛЬТА — УПРАВЛЕНИЕ ЗАБЛОКИРОВАНО (ВВОД → МАСТЕР КАЛИБРОВКИ)",
 "RADIO CALIBRATION REQUIRED — CONTROL BLOCKED (INPUT → CALIBRATION WIZARD)"},
{"hid.link_fallback", "ПУЛЬТ ОТКЛЮЧЁН — КЛАВИАТУРА (БЕЗОПАСНЫЙ РЕЖИМ; RC НЕЙТРАЛЬ)",
 "RADIO DISCONNECTED — KEYBOARD FALLBACK (SAFE MODE; RC NEUTRAL)"},
{"hid.link_disconnected", "ПУЛЬТ ОТКЛЮЧЁН — ОЖИДАНИЕ ПОДКЛЮЧЕНИЯ (RC НЕЙТРАЛЬ)",
 "RADIO DISCONNECTED — WAITING FOR RECONNECT (RC NEUTRAL)"},
    {"cal.warn_center", "ЦЕНТР/ТРИМ НЕ НУЛЕВЫЕ — ВОЗМОЖЕН ДРЕЙФ",
     "CENTER/TRIM NONZERO — DRIFT POSSIBLE"},
    {"cal.warn_center_tip",
     "После калибровки центр/трим дают отклонение RC сверх ±2 мкс (fc_parity_center_nonzero); "
     "повторите шаг «Центр стиков» или обнулите трим.",
     "After calibration the center/trim still puts RC outside ±2 µs (fc_parity_center_nonzero); "
     "repeat Center sticks or zero the trim."},
    {"cal.warn_center_short", "ЦЕНТР/ТРИМ ≠ 0", "CENTER/TRIM ≠ 0"},
    {"cal.hdr_required", "! КАЛИБРОВКА", "! CALIBRATION"},
    {"cal.hdr_shared", "ОБЩАЯ КАЛИБРОВКА", "SHARED CALIBRATION"},
    {"cal.auto_cancel",
     "КАЛИБРОВКА ОТМЕНЕНА — ПОЛЁТ НЕ ЗАПУЩЕН; ОТКРОЙТЕ МАСТЕР КАЛИБРОВКИ",
     "CALIBRATION CANCELLED — FLIGHT NOT STARTED; OPEN CALIBRATION WIZARD"},
    {"cal.auto_fail",
     "ОШИБКА КАЛИБРОВКИ — ПОЛЁТ НЕ ЗАПУЩЕН; ПОВТОРИТЕ МАСТЕР КАЛИБРОВКИ",
     "CALIBRATION FAILED — FLIGHT NOT STARTED; RETRY CALIBRATION WIZARD"},
    {"bind.title", "НАСТРОЙКИ ПУЛЬТА", "REMOTE SETTINGS"},
    {"bind.subtitle", "ПРИВЯЗКИ ФУНКЦИЙ · АВТООПРЕДЕЛЕНИЕ ТУМБЛЕРА",
     "FUNCTION BINDINGS · SWITCH AUTO-DETECT"},
    {"bind.range", "AUX 1–12 · 8 SW", "AUX 1–12 · 8 SW"},
    {"bind.functions", "ФУНКЦИИ И ПРИВЯЗКИ", "FUNCTIONS AND BINDINGS"},
    {"bind.function", "ФУНКЦИЯ", "FUNCTION"},
    {"bind.channel", "КАНАЛ", "CH"},
    {"bind.range_hdr", "ДИАПАЗОН", "RANGE"},
    {"bind.stage", "ЭТАП", "STAGE"},
    {"bind.arm", "ARM", "ARM"},
    {"bind.prearm", "PREARM", "PREARM"},
    {"bind.mode", "РЕЖИМ (ANGLE/HORIZON)", "MODE (ANGLE/HORIZON)"},
    {"bind.flip", "FLIP / TURTLE", "FLIP / TURTLE"},
    {"bind.beeper", "BEEPER", "BEEPER"},
    {"bind.vtx_pit", "VTX PIT", "VTX PIT"},
    {"bind.blackbox", "BLACKBOX", "BLACKBOX"},
    {"bind.free_aux", "СВОБОДНЫЙ AUX 8", "FREE AUX 8"},
    {"bind.mvp_fc", "MVP · FC", "MVP · FC"},
    {"bind.mvp", "MVP", "MVP"},
    {"bind.postmvp", "POST-MVP", "POST-MVP"},
    {"bind.note",
     "AUX1 (ARM) не используется меню; UI читает свитчи только вне FLIGHT и при cms_active = 0. "
     "Занятый канал требует подтверждения замены.",
     "AUX1 (ARM) is never used by UI menus; UI reads switches only outside FLIGHT and when "
     "cms_active = 0. A busy channel asks to confirm replacement."},
    {"bind.detect", "АВТООПРЕДЕЛЕНИЕ ТУМБЛЕРА", "SWITCH AUTO-DETECT"},
    {"bind.waiting", "ОЖИДАНИЕ ВВОДА… 4 с / 10 с", "WAITING FOR INPUT… 4 s / 10 s"},
    {"bind.flip_switch", "НАЖМИТЕ ПЕРЕКЛЮЧАТЕЛЬ", "FLIP THE SWITCH"},
    {"bind.hold_hint", "Переключите с меньшего на большее (+15%); удержание 0.3 с.",
     "Flip from lower to higher (+15%); hold 0.3 s."},
    {"bind.result", "Результат", "Result"},
    {"bind.waiting_ch", "ожидание", "waiting"},
    {"bind.conflict", "КАНАЛ ЗАНЯТ — ПОДТВЕРДИТЕ ЗАМЕНУ", "CHANNEL BUSY — CONFIRM REPLACEMENT"},
    {"bind.timeout", "ТАЙМАУТ 10 с — ПРИВЯЗКА НЕ ИЗМЕНЕНА", "10 s TIMEOUT — BINDING UNCHANGED"},
    {"bind.retry", "ПОВТОРИТЬ", "RETRY"},
    {"bind.cancel", "ОТМЕНА", "CANCEL"},
    {"bind.range_min", "МИН", "MIN"},
    {"bind.range_max", "МАКС", "MAX"},
    {"bind.hint_range", "диапазон", "range"},
    {"bind.hint_field", "мин/макс", "min/max"},
    {"bind.timeout_note",
     "Таймаут 10 с → возврат без изменения привязки; занятый канал → подтверждение или отмена.",
     "10 s timeout → return without changing the binding; busy channel → confirm or cancel."},
    {"osd.title", "OSD / CMS", "OSD / CMS"},
    {"osd.readonly", "Только чтение", "Read-only"},
    {"osd.sticks_fc", "CMS: стики у FC", "CMS: sticks → FC"},
    {"osd.note", "Буфер 30×16, только чтение; навигация — стиками FC.",
     "30×16 buffer, read-only; navigation is via FC sticks."},
    {"boot.title", "ЗАГРУЗКА УРОВНЯ", "LOADING LEVEL"},
    {"boot.progress_fmt", "ЗАГРУЗКА: %s… %s %%", "LOADING: %s… %s %%"},
    {"boot.stage.read", "ЧТЕНИЕ ФАЙЛА", "READING FILE"},
    {"boot.stage.parse", "РАЗБОР ГЕОМЕТРИИ", "PARSING GEOMETRY"},
    {"boot.stage.upload", "ЗАГРУЗКА ТЕКСТУР", "UPLOADING TEXTURES"},
    {"boot.stage.preset", "ПРЕСЕТ И СПАВН", "PRESET & SPAWN"},
    {"boot.stage.physics", "ФИЗИКА И КОЛЛАЙДЕРЫ", "PHYSICS & COLLIDERS"},
    {"boot.stage.rebind", "СБОРКА СЦЕНЫ", "BINDING SCENE"},
    {"boot.stage.ready", "ГОТОВО", "READY"},
    {"boot.cancel", "Подождите…", "Please wait…"},
    {"boot.note",
     "Прогресс отражает фактические этапы: чтение, разбор, ассеты, физика, сборка сцены.",
     "Progress reflects actual stages: read, parse, assets, physics, scene binding."},
    {"pid.title", "PID И РЕЙТЫ", "PID & RATES"},
    {"pid.profile", "ПРОФИЛЬ 1 / 3", "PROFILE 1 / 3"},
    {"pid.mock", "POST-MVP · МАКЕТ", "POST-MVP · MOCKUP"},
    {"pid.banner", "ДИЗАЙН-МАКЕТ, РЕАЛИЗАЦИЯ ПОСЛЕ MVP; В MVP НЕДОСТУПНО.",
     "DESIGN MOCKUP, IMPLEMENTED AFTER MVP; NOT AVAILABLE IN MVP."},
    {"pid.axis", "ОСЬ", "AXIS"},
    {"pid.filters", "ФИЛЬТРЫ", "FILTERS"},
    {"rates.title", "РЕЙТЫ", "RATES"},
    {"rat.rc_rate", "RC RATE", "RC RATE"},
    {"rat.super_rate", "SUPER RATE", "SUPER RATE"},
    {"rat.expo", "EXPO", "EXPO"},
    {"rat.throttle_curve", "THROTTLE CURVE", "THROTTLE CURVE"},
    {"rat.mid", "MID", "MID"},
    {"rat.axis", "ОСЬ", "AXIS"},
    {"rat.note", "Rates и throttle — иллюстрация; Betaflight 4.5.1 defaults.",
     "Rates and throttle — illustrative; Betaflight 4.5.1 defaults."},
    {"hint.enter", "Enter выбрать", "Enter select"},
    {"hint.back", "Esc назад", "Esc back"},
    {"hint.lang", "L RU/EN", "L RU/EN"},
    {"hint.stats", "F3 статистика", "F3 stats"},
    {"hint.tab", "Q/E вкладка", "Q/E tab"},
    {"err.level_missing", "Уровень не найден", "Level not found"},
    {"err.preset_missing", "Пресет не найден", "Preset not found"},
    {"err.save_failed", "Не удалось сохранить", "Save failed"},
    {"err.cms_timeout", "CMS не отвечает", "CMS not responding"},
    {"err.can_fly", "Сборка не готова к полёту", "Build is not airworthy"},
    {"hint.select", "выбор", "select"},
    {"hint.open", "открыть", "open"},
    {"hint.confirm", "подтвердить", "confirm"},
    {"hint.cancel", "отмена", "cancel"},
    {"hint.value", "значение", "value"},
    {"hint.tab", "вкладка", "tab"},
    {"hint.back_save", "назад (сохранить)", "back (save)"},
    {"hint.pause", "пауза", "pause"},
    {"hint.restart", "рестарт", "restart"},
    {"hint.osd", "OSD", "OSD"},
    {"hint.stats", "статистика", "stats"},
    {"hint.level", "уровень", "level"},
    {"hint.preset", "пресет", "preset"},
    {"hint.fly", "летать", "fly"},
    {"hint.back", "назад", "back"},
    {"hint.row", "строка", "row"},
    {"hint.item", "параметр", "item"},
    {"hint.next", "далее", "next"},
    {"hint.step", "шаг", "step"},
    {"hint.assign", "назначить", "assign"},
    {"hint.clear", "сброс", "clear"},
    {"hint.focus", "фокус", "focus"},
    {"hint.page", "страница", "page"},
    {"hint.wheel", "колесо", "wheel"},
    {"hint.close", "закрыть", "close"},
    {"hint.repeat", "повторить", "retry"},
    {"hint.preset", "пресет", "preset"},
    {"set.fullscreen", "ПОЛНЫЙ ЭКРАН", "FULLSCREEN"},
    {"set.borderless", "БЕЗ РАМКИ", "BORDERLESS"},
    {"set.qual_low", "НИЗКОЕ", "LOW"},
    {"set.qual_medium", "СРЕДНЕЕ", "MEDIUM"},
    {"set.qual_high", "ВЫСОКОЕ", "HIGH"},
    {"set.cam_p1", "P1 CADDX RATEL 2", "P1 CADDX RATEL 2"},
    {"set.cam_p2", "P2 FOXEER PREDATOR 5 M8", "P2 FOXEER PREDATOR 5 M8"},
    {"set.cam_p3", "P3 RUNCAM PHOENIX 2 SP", "P3 RUNCAM PHOENIX 2 SP"},
    {"set.cam_p4", "P4 FOXEER TOOTHLESS 2 WIDE", "P4 FOXEER TOOTHLESS 2 WIDE"},
    {"set.cam_p5", "P5 CADDX ANT", "P5 CADDX ANT"},
    {"flight.hud_left_short", "L ГАЗ/РЫСК", "L THR/YAW"},
    {"flight.hud_right_short", "R КРЕН/ТАНГАЖ", "R ROLL/PITCH"},
    {"bind.busy_reason", "занят функцией", "used by"},
    {"bind.conflict_none", "канал не определён", "channel not detected"},
    {"bind.confirm_replace", "ПОДТВЕРДИТЬ ЗАМЕНУ", "CONFIRM REPLACEMENT"},
    {"bind.assign", "НАЗНАЧИТЬ", "ASSIGN"},
    {"tips.title", "ПОДСКАЗКИ", "TIPS"},
    {"tips.note",
     "Модалка растёт по высоте; скролл в ней не нужен. Много текста → отдельный TEXT BOX со "
     "скроллом.",
     "A modal grows in height; no inner scroll needed. Lots of text → a separate TEXT BOX with "
     "scroll."},
    {"tip.icon", "Подсказка", "Hint"},
    {"status.no_record", "НЕТ РЕКОРДА", "NO RECORD"},
    /* T-005: ESC Bluejay (вкладка «Дрон/VTX», строка 9, редактор 4 ESC и мост 4-way). */
    {"set.esc_bridge", "ESC (Bluejay)", "ESC (Bluejay)"},
    {"set.esc_configure", "НАСТРОИТЬ", "CONFIGURE"},
    {"set.esc_note_title", "ESC BLUEJAY · 4-WAY", "ESC BLUEJAY · 4-WAY"},
    {"set.esc_note",
     "Встроенный редактор 4 ESC Bluejay v0.21 (общие defaults settings_esc.json). TCP-мост "
     "127.0.0.1:5762: MSP_SET_PASSTHROUGH → 4-way для совместимых клиентов и тестов. Браузерный "
     "esc-configurator.com требует COM/PTY и по TCP не подключается.",
     "Built-in editor for 4 Bluejay v0.21 ESCs (shared defaults in settings_esc.json). TCP bridge "
     "127.0.0.1:5762: MSP_SET_PASSTHROUGH → 4-way for compatible clients and tests. Browser "
     "esc-configurator.com needs COM/PTY and does not connect over TCP."},
    {"set.esc_status_off", "ОТКЛЮЧЕНО", "DISCONNECTED"},
    {"set.esc_status_on", "ОЖИДАНИЕ КЛИЕНТА 4-WAY", "WAITING FOR 4-WAY CLIENT"},
    {"set.esc_status_err", "ОШИБКА", "ERROR"},
    {"set.esc_status_unavail", "НЕДОСТУПНО (WASM)", "UNAVAILABLE (WASM)"},
    {"set.esc_err_busy", "ПОРТ ЗАНЯТ", "PORT BUSY"},
    {"set.esc_err_start", "СБОЙ ЗАПУСКА МОСТА", "BRIDGE START FAILED"},
    {"set.esc_err_unavail", "TCP-МОСТ НЕДОСТУПЕН В WASM", "TCP BRIDGE UNAVAILABLE IN WASM"},
    {"set.esc_notice_started", "МОСТ ESC ЗАПУЩЕН", "ESC BRIDGE STARTED"},
    {"set.esc_notice_stopped", "МОСТ ESC ОСТАНОВЛЕН", "ESC BRIDGE STOPPED"},
    {"set.esc_notice_busy", "ОШИБКА: ПОРТ 5762 ЗАНЯТ", "ERROR: PORT 5762 BUSY"},
    {"set.esc_notice_start", "ОШИБКА ЗАПУСКА МОСТА ESC", "ERROR: ESC BRIDGE START FAILED"},
    {"set.esc_notice_unavail", "НЕДОСТУПНО: TCP-МОСТ НЕДОСТУПЕН В WASM",
     "UNAVAILABLE: TCP BRIDGE UNAVAILABLE IN WASM"},
    {"set.esc_notice_saved", "НАСТРОЙКИ ESC СОХРАНЕНЫ", "ESC SETTINGS SAVED"},
    {"set.esc_notice_save_err", "ОШИБКА СОХРАНЕНИЯ ESC", "ESC SETTINGS SAVE FAILED"},
    {"set.esc_notice_reset", "СБРОШЕНО К ДЕФОЛТАМ BLUEJAY v0.21", "RESET TO BLUEJAY v0.21 DEFAULTS"},
    {"esc.title", "ESC BLUEJAY v0.21", "BLUEJAY ESC v0.21"},
    {"esc.motor", "ESC / МОТОР", "ESC / MOTOR"},
    {"esc.bridge", "TCP-МОСТ 4-WAY", "4-WAY TCP BRIDGE"},
    {"esc.save", "СОХРАНИТЬ", "SAVE"},
    {"esc.reset", "Сбросить к дефолтам Bluejay v0.21", "Reset to Bluejay v0.21 defaults"},
    {"esc.reset_confirm_val", "ПОДТВЕРДИТЬ СБРОС", "CONFIRM RESET"},
    {"esc.scope_all", "ВСЕ (1–4)", "ALL (1–4)"},
    {"esc.motor_fr", "FR", "FR"},
    {"esc.motor_rl", "RL", "RL"},
    {"esc.motor_fl", "FL", "FL"},
    {"esc.motor_rr", "RR", "RR"},
    {"esc.bridge_start", "ЗАПУСТИТЬ МОСТ", "START BRIDGE"},
    {"esc.bridge_stop", "ОСТАНОВИТЬ МОСТ", "STOP BRIDGE"},
    {"esc.unavailable", "НЕДОСТУПНО", "UNAVAILABLE"},
    {"esc.st_dirty", "ЕСТЬ ИЗМЕНЕНИЯ", "UNSAVED CHANGES"},
    {"esc.st_corrupt", "ФАЙЛ ПОВРЕЖДЁН", "FILE CORRUPT"},
    {"esc.st_saved", "СОХРАНЕНО", "SAVED"},
    {"esc.st_clean", "НЕТ ИЗМЕНЕНИЙ", "NO CHANGES"},
    {"esc.st_disabled", "СОХРАНЕНИЕ ОТКЛЮЧЕНО", "SAVING DISABLED"},
    {"esc.motor_tip",
     "Выбор ESC: «Все» или 1–4 (FR/RL/FL/RR); показываются эффективные значения (defaults → "
     "дрон → мотор), правки пишутся в общие defaults Bluejay v0.21.",
     "ESC selection: All or 1–4 (FR/RL/FL/RR); effective values are shown (defaults → drone → "
     "motor), edits write the shared Bluejay v0.21 defaults."},
    {"esc.bridge_tip",
     "TCP-мост 4-way на 127.0.0.1:5762: MSP_SET_PASSTHROUGH (245) → 4 виртуальных ESC; "
     "браузерный esc-configurator.com требует COM/PTY и по TCP не подключается.",
     "4-way TCP bridge on 127.0.0.1:5762: MSP_SET_PASSTHROUGH (245) → 4 virtual ESCs; browser "
     "esc-configurator.com needs COM/PTY and does not connect over TCP."},
    {"esc.save_tip",
     "Записать settings_esc.json (атомарно) и применить настройки к 4 ESC мира и движку 4-way.",
     "Write settings_esc.json atomically and apply settings to the 4 world ESCs and the 4-way "
     "engine."},
    {"esc.reset_tip",
     "Сброс к дефолтам Bluejay v0.21 (defaults + очистка by_drone/by_motor); требуется повторное "
     "подтверждение, затем сохранение.",
     "Reset to Bluejay v0.21 defaults (defaults + clears by_drone/by_motor); needs a second "
     "confirm, then save."},
    {"esc.note_title", "ESC BLUEJAY v0.21", "BLUEJAY ESC v0.21"},
    {"esc.note",
     "Правки применяются к миру (на земле/в меню) и к движку 4-way. Браузерный "
     "esc-configurator.com требует COM/PTY и по TCP не подключается; TCP 5762 — для совместимых "
     "клиентов и тестов.",
     "Edits apply to the world (on the ground/in menus) and to the 4-way engine. Browser "
     "esc-configurator.com needs COM/PTY and does not connect over TCP; TCP 5762 is for "
     "compatible clients and tests."},
    {"esc.limit", "COM/PTY: не поддерживается · TCP 5762: 4-way",
     "COM/PTY: unsupported · TCP 5762: 4-way"},
    {"esc.f_pwm", "Частота PWM", "PWM frequency"},
    {"esc.f_startup_min", "Startup power min", "Startup power min"},
    {"esc.f_startup_max", "Startup power max", "Startup power max"},
    {"esc.f_timing", "Commutation timing", "Commutation timing"},
    {"esc.f_demag", "Demag compensation", "Demag compensation"},
    {"esc.f_direction", "Направление", "Direction"},
    {"esc.f_rpm_slope", "RPM power slope", "RPM power slope"},
    {"esc.f_braking", "Braking strength", "Braking strength"},
    {"esc.f_brake_stop", "Brake on stop", "Brake on stop"},
    {"esc.f_temp", "Temperature protection", "Temperature protection"},
    {"esc.f_beep", "Beep strength", "Beep strength"},
    {"esc.f_beacon", "Beacon strength", "Beacon strength"},
    {"esc.f_beacon_delay", "Beacon delay", "Beacon delay"},
    {"esc.f_power_rating", "Power rating", "Power rating"},
    {"esc.f_safety_edt", "Safety arm / EDT", "Safety arm / EDT"},
    {"esc.f_led", "LED control", "LED control"},
    {"esc.f_startup_beep", "Startup beep", "Startup beep"},
    {"esc.f_melody", "Startup melody", "Startup melody"},
    {"esc.f_melody_wait", "Melody wait", "Melody wait"},
    {"esc.f_mcu", "MCU", "MCU"},
    {"esc.demag_off", "OFF", "OFF"},
    {"esc.demag_low", "LOW", "LOW"},
    {"esc.demag_high", "HIGH", "HIGH"},
    {"esc.dir_normal", "НОРМ", "NORMAL"},
    {"esc.dir_reversed", "РЕВЕРС", "REVERSED"},
    {"esc.dir_bidir", "3D", "3D"},
    {"esc.dir_bidir_rev", "3D РЕВЕРС", "3D REV"},
};

static const size_t g_tr_count = sizeof(g_tr) / sizeof(g_tr[0]);

const char *ui_tr_static(ui_lang lang, const char *key) {
    size_t i;
    if (!key)
        return "";
    for (i = 0; i < g_tr_count; i++) {
        if (strcmp(g_tr[i].key, key) == 0) {
            return (lang == UI_LANG_EN) ? g_tr[i].en : g_tr[i].ru;
        }
    }
    return key;
}

const char *ui_tr(const ui_ctx *ctx, const char *key) {
    ui_lang lang = ctx ? ctx->lang : UI_LANG_RU;
    return ui_tr_static(lang, key);
}

/* ------------------------------------------------------------------ fmt */

static int ui_append_ch(char *buf, size_t cap, int pos, char c) {
    if (buf && cap > 0u && (size_t)pos + 1u < cap)
        buf[pos] = c;
    return pos + 1;
}

static int ui_append_str(char *buf, size_t cap, int pos, const char *s) {
    while (*s)
        pos = ui_append_ch(buf, cap, pos, *s++);
    return pos;
}

static int ui_append_u64(char *buf, size_t cap, int pos, uint64_t v, int min_width) {
    char tmp[24];
    int n = 0;
    if (v == 0u)
        tmp[n++] = '0';
    while (v > 0u) {
        tmp[n++] = (char)('0' + (int)(v % 10u));
        v /= 10u;
    }
    while (n < min_width)
        tmp[n++] = '0';
    while (n > 0)
        pos = ui_append_ch(buf, cap, pos, tmp[--n]);
    return pos;
}

static int ui_finish(char *buf, size_t cap, int len) {
    if (!buf || cap == 0u)
        return 0;
    if ((size_t)len >= cap) {
        buf[cap - 1u] = '\0';
        return (int)(cap - 1u);
    }
    buf[len] = '\0';
    return len;
}

int ui_fmt_int(char *buf, size_t cap, int32_t v) {
    int pos = 0;
    uint32_t uv;
    if (v < 0) {
        pos = ui_append_ch(buf, cap, pos, '-');
        uv = (uint32_t)(-(int64_t)v);
    } else {
        uv = (uint32_t)v;
    }
    pos = ui_append_u64(buf, cap, pos, uv, 1);
    return ui_finish(buf, cap, pos);
}

int ui_fmt_fixed(char *buf, size_t cap, float v, uint8_t decimals) {
    int pos = 0;
    int dec = (decimals >= 2u) ? 2 : 1;
    int32_t ip;
    uint32_t fp;
    uint32_t scale = (dec == 2) ? 100u : 10u;
    if (!(v == v))
        v = 0.0f;
    if (v < 0.0f) {
        pos = ui_append_ch(buf, cap, pos, '-');
        v = -v;
    }
    if (v > 999999.0f)
        v = 999999.0f;
    ip = (int32_t)v;
    fp = (uint32_t)((v - (float)ip) * (float)scale + 0.5f);
    if (fp >= scale) {
        ip++;
        fp -= scale;
    }
    pos = ui_append_u64(buf, cap, pos, (uint64_t)(uint32_t)ip, 1);
    pos = ui_append_ch(buf, cap, pos, '.');
    pos = ui_append_u64(buf, cap, pos, fp, dec);
    return ui_finish(buf, cap, pos);
}

int ui_fmt_time(char *buf, size_t cap, mt_tick_t ticks, uint8_t show_ms) {
    uint64_t total_ms = ticks / 8u; /* 8000 ticks = 1000 ms */
    uint64_t minutes = total_ms / 60000u;
    uint64_t seconds = (total_ms / 1000u) % 60u;
    uint64_t ms = total_ms % 1000u;
    int pos = 0;
    pos = ui_append_u64(buf, cap, pos, minutes, 1);
    pos = ui_append_ch(buf, cap, pos, ':');
    pos = ui_append_u64(buf, cap, pos, seconds, 2);
    if (show_ms) {
        pos = ui_append_ch(buf, cap, pos, '.');
        pos = ui_append_u64(buf, cap, pos, ms, 3);
    }
    return ui_finish(buf, cap, pos);
}

int ui_fmt_speed(char *buf, size_t cap, float m_s, uint8_t units_aviation) {
    int pos;
    if (!(m_s == m_s))
        m_s = 0.0f;
    if (units_aviation) {
        pos = ui_fmt_fixed(buf, cap, m_s * 3.6f, 1);
        if (buf && cap > 0u)
            pos = ui_append_str(buf, cap, pos, " km/h");
        return ui_finish(buf, cap, pos);
    }
    pos = ui_fmt_fixed(buf, cap, m_s, 1);
    if (buf && cap > 0u)
        pos = ui_append_str(buf, cap, pos, " m/s");
    return ui_finish(buf, cap, pos);
}

int ui_fmt_mass(char *buf, size_t cap, float grams) {
    int pos;
    if (!(grams == grams))
        grams = 0.0f;
    pos = ui_fmt_fixed(buf, cap, grams, 1);
    if (buf && cap > 0u)
        pos = ui_append_str(buf, cap, pos, " g");
    return ui_finish(buf, cap, pos);
}

int ui_fmt_cells(char *buf, size_t cap, uint8_t cells_series) {
    int pos = 0;
    pos = ui_append_u64(buf, cap, pos, cells_series, 1);
    pos = ui_append_ch(buf, cap, pos, 'S');
    return ui_finish(buf, cap, pos);
}

/* ------------------------------------------------------------------ font */

const ui_font_strike_data *ui_font_strike(int strike_index) {
    if (strike_index < 0 || strike_index >= UI_FONT_STRIKE_COUNT)
        strike_index = 2;
    return &ui_font_strikes[strike_index];
}

int ui_strike_index(float scale, int small) {
    if (scale <= 0.75f)
        return 0; /* xs */
    if (scale <= 1.25f)
        return small ? 1 : 2;
    if (scale <= 1.75f)
        return small ? 3 : 4;
    if (scale <= 2.5f)
        return small ? 6 : 5;
    return small ? 8 : 7;
}

int ui_glyph_lookup(int strike_index, uint32_t cp) {
    int lo = 0;
    (void)strike_index;
    int hi = (int)ui_font_charset_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        uint32_t c = ui_font_charset[mid];
        if (c == cp)
            return mid;
        if (c < cp)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

uint32_t ui_utf8_decode(const char *s, size_t len, size_t *pos) {
    size_t p = *pos;
    uint8_t b0;
    uint32_t cp;
    if (p >= len)
        return 0u;
    b0 = (uint8_t)s[p++];
    if (b0 < 0x80u) {
        cp = b0;
    } else if ((b0 & 0xE0u) == 0xC0u && p < len) {
        cp = ((uint32_t)(b0 & 0x1Fu) << 6) | ((uint32_t)(uint8_t)s[p] & 0x3Fu);
        p++;
    } else if ((b0 & 0xF0u) == 0xE0u && p + 1u < len) {
        cp = ((uint32_t)(b0 & 0x0Fu) << 12) | ((uint32_t)((uint8_t)s[p] & 0x3Fu) << 6) |
             ((uint32_t)(uint8_t)s[p + 1u] & 0x3Fu);
        p += 2u;
    } else if ((b0 & 0xF8u) == 0xF0u && p + 2u < len) {
        cp = ((uint32_t)(b0 & 0x07u) << 18) | ((uint32_t)((uint8_t)s[p] & 0x3Fu) << 12) |
             ((uint32_t)((uint8_t)s[p + 1u] & 0x3Fu) << 6) | ((uint32_t)(uint8_t)s[p + 2u] & 0x3Fu);
        p += 3u;
    } else {
        cp = 0xFFFDu;
    }
    *pos = p;
    return cp;
}

static uint32_t ui_glyph_advance(int strike_index, uint32_t cp) {
    const ui_font_strike_data *st = ui_font_strike(strike_index);
    int idx = ui_glyph_lookup(strike_index, cp);
    if (idx < 0)
        return (uint32_t)(st->cell_w / 2 > 0 ? st->cell_w / 2 : 4);
    return (uint32_t)st->advance[idx];
}

static uint32_t ui_glyph_spacing(int strike_index) {
    return (uint32_t)ui_font_strike(strike_index)->letter_spacing_px;
}

uint32_t ui_text_advance_phys(int strike_index, const char *utf8, size_t bytes) {
    size_t pos = 0u;
    uint32_t w = 0u;
    uint32_t n = 0u;
    uint32_t spacing = ui_glyph_spacing(strike_index);
    if (!utf8)
        return 0u;
    while (pos < bytes) {
        uint32_t cp = ui_utf8_decode(utf8, bytes, &pos);
        if (cp == 0u)
            break;
        if (n > 0u)
            w += spacing;
        w += ui_glyph_advance(strike_index, cp);
        n++;
    }
    return w;
}

void ui_utf8_copy_trunc(int strike_index, const char *src, char *dst, size_t cap, float max_phys,
                        uint8_t *out_truncated) {
    size_t len, pos = 0u;
    size_t dpos = 0u;
    uint32_t spacing = ui_glyph_spacing(strike_index);
    uint32_t ell_adv = ui_glyph_advance(strike_index, 0x2026u);
    int has_ell = ui_glyph_lookup(strike_index, 0x2026u) >= 0;
    const char *ell = has_ell ? "\xE2\x80\xA6" : "...";
    uint32_t acc = 0u;
    uint32_t glyphs = 0u;
    size_t best_end = 0u;
    uint32_t best_w = 0u;
    if (out_truncated)
        *out_truncated = 0u;
    if (!dst || cap == 0u)
        return;
    dst[0] = '\0';
    if (!src)
        return;
    len = strlen(src);
    if ((float)ui_text_advance_phys(strike_index, src, len) <= max_phys) {
        while (dpos + 1u < cap && dpos < len) {
            dst[dpos] = src[dpos];
            dpos++;
        }
        dst[dpos] = '\0';
        return;
    }
    if (out_truncated)
        *out_truncated = 1u;
    while (pos < len) {
        size_t start = pos;
        uint32_t cp = ui_utf8_decode(src, len, &pos);
        uint32_t adv = ui_glyph_advance(strike_index, cp);
        uint32_t w_after = acc + (glyphs > 0u ? spacing : 0u) + adv;
        uint32_t total_with_ell = w_after + spacing + ell_adv;
        if ((float)total_with_ell > max_phys)
            break;
        acc = w_after;
        glyphs++;
        best_end = pos;
        best_w = acc;
        (void)start;
    }
    (void)best_w;
    /* drop trailing spaces from prefix */
    while (best_end > 0u && src[best_end - 1u] == ' ')
        best_end--;
    while (dpos < best_end && dpos + 1u < cap) {
        dst[dpos] = src[dpos];
        dpos++;
    }
    while (*ell && dpos + 1u < cap)
        dst[dpos++] = *ell++;
    dst[dpos] = '\0';
}
