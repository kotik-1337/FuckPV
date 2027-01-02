cmake_minimum_required(VERSION 3.28)
project(mt_fpv VERSION 0.1.0 LANGUAGES C)

# T-151: коммит сборки для метаданных лога полёта (без git => unknown).
# T-244: полный commit (40 hex) для `mt_app --version` и метаданных бенчмарка;
# MT_APP_GIT_COMMIT (12 символов) сохраняется для логов полёта.
set(MT_APP_GIT_COMMIT "unknown")
set(MT_APP_GIT_COMMIT_FULL "unknown")
find_package(Git QUIET)
if(GIT_FOUND)
  execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse --short=12 HEAD
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    OUTPUT_VARIABLE MT_APP_GIT_COMMIT_OUT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
    RESULT_VARIABLE MT_APP_GIT_RESULT)
  if(MT_APP_GIT_RESULT EQUAL 0 AND MT_APP_GIT_COMMIT_OUT)
    set(MT_APP_GIT_COMMIT "${MT_APP_GIT_COMMIT_OUT}")
  endif()
  execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    OUTPUT_VARIABLE MT_APP_GIT_COMMIT_FULL_OUT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
    RESULT_VARIABLE MT_APP_GIT_FULL_RESULT)
  if(MT_APP_GIT_FULL_RESULT EQUAL 0 AND MT_APP_GIT_COMMIT_FULL_OUT)
    set(MT_APP_GIT_COMMIT_FULL "${MT_APP_GIT_COMMIT_FULL_OUT}")
  endif()
endif()

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(MT_BUILD_TESTS "Собирать тесты" ON)
# Флаги предупреждений: MSVC/clang-cl — /W4 /WX; GCC/Clang — -Wall -Wextra -Werror.
# clang-cl трактует -Wall как MSVC /Wall (-Weverything), поэтому ему нужен /W4.
if(CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  set(MT_WARN_AS_ERROR_FLAGS /W4 /WX)
  if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    set(MT_TEST_WARN_AS_ERROR_FLAGS /W4 /WX)
  else()
    # MSVC cl: тесты исторически собираются без /W4 /WX.
    set(MT_TEST_WARN_AS_ERROR_FLAGS "$<$<BOOL:0>:-Wall>")
  endif()
else()
  set(MT_WARN_AS_ERROR_FLAGS -Wall -Wextra -Werror)
  set(MT_TEST_WARN_AS_ERROR_FLAGS -Wall -Wextra -Werror)
endif()
option(MT_WERROR "Предупреждения как ошибки" ON)
option(MT_HEADLESS "Только headless-бинарь mt_sim" ON)
# ADR-045: Betaflight — единственный поддерживаемый FC-бэкенд.
set(MT_FC_BACKEND "betaflight" CACHE STRING "FC backend (betaflight only)")
if(NOT MT_FC_BACKEND STREQUAL "betaflight")
  message(FATAL_ERROR "MT_FC_BACKEND=${MT_FC_BACKEND}: поддерживается только betaflight (ADR-045)")
endif()
option(BF_PREPARE_FORCE "T-106: принудительная переподготовка bf-src (сброс stamp)" OFF)
# T-109: опциональный внешний кэш компиляции (sccache/ccache). По умолчанию OFF —
# без инструмента сборка идёт как раньше; compile_commands.json не меняется.
option(MT_COMPILER_CACHE "Внешний кэш компиляции sccache/ccache (если инструмент не найден — сборка без кэша)" OFF)
set(MT_COMPILER_CACHE_TOOL "auto" CACHE STRING "Инструмент кэша компиляции: auto | sccache | ccache")
set_property(CACHE MT_COMPILER_CACHE_TOOL PROPERTY STRINGS auto sccache ccache)
set(MT_COMPILER_CACHE_PROGRAM "" CACHE FILEPATH "Явный путь к sccache/ccache (пусто — поиск в PATH)")
if(MT_COMPILER_CACHE)
  if(MT_COMPILER_CACHE_TOOL STREQUAL "auto")
    set(_mt_cache_names sccache ccache)
  elseif(MT_COMPILER_CACHE_TOOL STREQUAL "sccache" OR MT_COMPILER_CACHE_TOOL STREQUAL "ccache")
    set(_mt_cache_names ${MT_COMPILER_CACHE_TOOL})
  else()
    message(FATAL_ERROR "MT_COMPILER_CACHE_TOOL=${MT_COMPILER_CACHE_TOOL} (ожидается auto | sccache | ccache)")
  endif()
  set(_mt_cache_prog "${MT_COMPILER_CACHE_PROGRAM}")
  if(NOT _mt_cache_prog)
    unset(_mt_cache_found CACHE)
    find_program(_mt_cache_found NAMES ${_mt_cache_names})
    set(_mt_cache_prog "${_mt_cache_found}")
  elseif(NOT EXISTS "${_mt_cache_prog}")
    message(WARNING "MT_COMPILER_CACHE_PROGRAM=${_mt_cache_prog} не существует — игнорируется")
    set(_mt_cache_prog "")
  endif()
  if(CMAKE_C_COMPILER_LAUNCHER)
    message(STATUS "MT: внешний кэш компиляции: используется CMAKE_C_COMPILER_LAUNCHER=${CMAKE_C_COMPILER_LAUNCHER}")
  elseif(_mt_cache_prog)
    set(CMAKE_C_COMPILER_LAUNCHER "${_mt_cache_prog}")
    message(STATUS "MT: внешний кэш компиляции: ${_mt_cache_prog} (${MT_COMPILER_CACHE_TOOL})")
  else()
    message(WARNING
      "MT_COMPILER_CACHE=ON, но инструмент (${_mt_cache_names}) не найден: сборка без кэша")
  endif()
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(DeterminismFlags)

# T-066 (ADR-030 §6): реализация строки версии публичного контракта mt_api.
mt_add_deterministic_module(mt_api SOURCES src/app/mt_api_version.c)

mt_add_deterministic_module(core_math SOURCES
  src/core/math/core_math.c src/core/math/mt_xxh64.c)

# T-254 (ADR-048): audio_synth — процедурный синтезатор (каркас/инфраструктура v1.1):
# синглтон, seqlock-телеметрия, SPSC impact/event, beep mailbox, mic ring, базовый рендер.
mt_add_deterministic_module(audio_synth DEPS core_math SOURCES
  src/audio/as_core.c
  src/audio/as_events.c
  src/audio/as_voice.c
  src/audio/as_post.c)

mt_add_deterministic_module(core_body SOURCES
  src/core/body/cb_world.c
  src/core/body/cb_aero.c
  src/core/body/cb_collide.c
  src/core/body/cb_integrator.c)

mt_add_deterministic_module(core_powertrain SOURCES
  src/core/powertrain/pt_battery.c
  src/core/powertrain/pt_codec.c
  src/core/powertrain/pt_esc.c
  src/core/powertrain/pt_motor.c
  src/core/powertrain/pt_prop.c
  src/core/powertrain/pt_world.c)

mt_add_deterministic_module(core_physics DEPS core_math core_body core_powertrain
  SOURCES src/core/physics/cp_world.c)

# T-069: camera core (lens/optics, view/vibration, video link, analog params).
mt_add_deterministic_module(camera DEPS core_math SOURCES
  src/ui/camera/camera.c
  src/ui/camera/camera_profiles.c)

# T-082: прикладной радиотракт/VTX (пресет VTX/антенны -> динамический SNR ->
# analog params для rr_frame_desc.analog).
mt_add_deterministic_module(video_link DEPS core_math camera render_retro SOURCES
  src/app/video_link.c)

# T-023: generated shader catalog (12 programs / 25 variants / 2 dialects)
# lives in the build tree; artifacts are never committed.
find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(MT_SHADER_GEN_DIR "${CMAKE_BINARY_DIR}/gen/shaders")
file(GLOB MT_SHADER_SOURCE_FILES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/shaders/src/*.glsl")
add_custom_command(
  OUTPUT "${MT_SHADER_GEN_DIR}/shader_catalog.c"
         "${MT_SHADER_GEN_DIR}/shader_catalog.h"
         "${MT_SHADER_GEN_DIR}/shader_manifest.json"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/shader_gen.py"
          --shaders "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
          --out "${MT_SHADER_GEN_DIR}"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/shader_gen.py"
          "${CMAKE_CURRENT_SOURCE_DIR}/shaders/variants.json"
          ${MT_SHADER_SOURCE_FILES}
  COMMENT "Generating render_retro shader catalog"
  VERBATIM)

# T-032 (ADR-028): minimal platform layer, hidden window + GL context
# (WGL on Windows, dlopen EGL/GLX on Linux, compile-time stub on Emscripten).
mt_add_deterministic_module(mt_platform SOURCES
  src/platform/mt_platform.c)
if(WIN32)
  target_link_libraries(mt_platform PUBLIC opengl32 gdi32 user32)
  target_compile_definitions(mt_platform PRIVATE _CRT_SECURE_NO_WARNINGS)
elseif(NOT EMSCRIPTEN)
  target_link_libraries(mt_platform PUBLIC ${CMAKE_DL_LIBS})
  target_compile_definitions(mt_platform PRIVATE _POSIX_C_SOURCE=200809L)
endif()

# T-073 (ADR-037): platform_hid — SDL3 3.4.22 HIDAPI на desktop, виртуальный/инъекционный
# бэкенд без SDL (-DMT_HID_VIRTUAL_ONLY=1) и web-заглушка на Emscripten.
option(MT_ENABLE_SDL "Собирать SDL3 3.4.22 (third_party/SDL) для desktop HID/платформы" ON)
option(MT_HID_VIRTUAL_ONLY "platform_hid без SDL: виртуальный/инъекционный бэкенд" OFF)

set(MT_HID_SOURCES
  src/platform/hid/platform_hid.c
  src/platform/hid/platform_hid_parse.c
  src/platform/hid/platform_hid_json.c)
set(MT_HID_BACKEND "virtual")
if(EMSCRIPTEN)
  list(APPEND MT_HID_SOURCES src/platform/hid/platform_hid_backend_web.c)
  set(MT_HID_BACKEND "web")
elseif(MT_HID_VIRTUAL_ONLY)
  list(APPEND MT_HID_SOURCES src/platform/hid/platform_hid_backend_virtual.c)
elseif(MT_ENABLE_SDL AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/SDL/CMakeLists.txt")
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_TESTS OFF CACHE BOOL "" FORCE)
  set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
  set(SDL_HIDAPI ON CACHE BOOL "" FORCE)
  set(SDL_HIDAPI_LIBUSB OFF CACHE BOOL "" FORCE)
  # T-110/T-258: desktop-сборка использует video/events/joystick/hidapi/thread/timer
  # и SDL3 Audio (ADR-048, вывод звука 48 кГц); остальные подсистемы SDL3 не
  # вызываются и отключаются для ускорения configure/сборки. Для Emscripten
  # (web-рантайм, T-259) SDL3 не собирается и SDL_AUDIO не включается.
  set(SDL_AUDIO ON CACHE BOOL "" FORCE)
  set(SDL_GPU OFF CACHE BOOL "" FORCE)
  set(SDL_RENDER OFF CACHE BOOL "" FORCE)
  set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
  set(SDL_HAPTIC OFF CACHE BOOL "" FORCE)
  set(SDL_DIALOG OFF CACHE BOOL "" FORCE)
  set(SDL_POWER OFF CACHE BOOL "" FORCE)
  set(SDL_SENSOR OFF CACHE BOOL "" FORCE)
  set(SDL_TRAY OFF CACHE BOOL "" FORCE)
  add_subdirectory(third_party/SDL EXCLUDE_FROM_ALL)
  list(APPEND MT_HID_SOURCES src/platform/hid/platform_hid_backend_desktop.c)
  set(MT_HID_BACKEND "desktop")
else()
  if(MT_ENABLE_SDL)
    message(WARNING
      "third_party/SDL не найден (submodule не инициализирован): platform_hid "
      "собирается с виртуальным бэкендом. Выполните: git submodule update --init third_party/SDL")
  endif()
  list(APPEND MT_HID_SOURCES src/platform/hid/platform_hid_backend_virtual.c)
endif()

mt_add_deterministic_module(platform_hid DEPS mt_platform SOURCES ${MT_HID_SOURCES})
target_compile_definitions(platform_hid PRIVATE _CRT_SECURE_NO_WARNINGS)
if(MT_HID_BACKEND STREQUAL "desktop")
  if(TARGET SDL3::SDL3-static)
    target_link_libraries(platform_hid PUBLIC SDL3::SDL3-static)
  elseif(TARGET SDL3-static)
    target_link_libraries(platform_hid PUBLIC SDL3-static)
  else()
    message(FATAL_ERROR "SDL3: не найдена статическая цель SDL3-static (ADR-037)")
  endif()
elseif(MT_HID_BACKEND STREQUAL "web")
  target_compile_definitions(platform_hid PRIVATE MT_HID_WEB=1)
else()
  target_compile_definitions(platform_hid PRIVATE MT_HID_VIRTUAL_ONLY=1)
endif()

# T-075: приватный SDL3-модуль окна/GL-контекста/событий для mt_app (ADR-037).
# Без SDL (submodule не инициализирован / MT_HID_VIRTUAL_ONLY=1) собирается
# заглушка; headless-путь mt_app работает, окно возвращает «GL недоступен».
if(NOT EMSCRIPTEN)
  add_library(mt_window_sdl STATIC src/platform/mt_window_sdl.c)
  target_include_directories(mt_window_sdl PUBLIC src/platform)
  target_link_libraries(mt_window_sdl PUBLIC mt_platform)
  target_compile_definitions(mt_window_sdl PRIVATE _CRT_SECURE_NO_WARNINGS)
  set_target_properties(mt_window_sdl PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(mt_window_sdl PRIVATE ${MT_WARN_AS_ERROR_FLAGS})
  endif()
  if(MT_HID_BACKEND STREQUAL "desktop")
    target_compile_definitions(mt_window_sdl PRIVATE
      MT_WINDOW_SDL_HAVE_SDL=1 SDL_MAIN_HANDLED=1)
    if(TARGET SDL3::SDL3-static)
      target_link_libraries(mt_window_sdl PUBLIC SDL3::SDL3-static)
    elseif(TARGET SDL3-static)
      target_link_libraries(mt_window_sdl PUBLIC SDL3-static)
    else()
      message(FATAL_ERROR "mt_window_sdl: не найдена статическая цель SDL3-static (ADR-037)")
    endif()
  else()
    target_compile_definitions(mt_window_sdl PRIVATE MT_WINDOW_SDL_HAVE_SDL=0)
  endif()
endif()

# T-258 (ADR-048): приватный адаптер вывода звука desktop — SDL3 AudioStream
# 48 кГц float32 stereo (SDL_AUDIO=ON только в desktop-сборке с SDL3), в
# headless/без SDL/Emscripten — заглушка MT_AUDIO_SDL=0 (без ссылок на SDL).
add_library(mt_audio_device STATIC src/platform/mt_audio_device.c)
target_include_directories(mt_audio_device PUBLIC src/platform)
target_link_libraries(mt_audio_device PUBLIC mt_platform)
target_compile_definitions(mt_audio_device PRIVATE _CRT_SECURE_NO_WARNINGS)
set_target_properties(mt_audio_device PROPERTIES
  C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(MT_WERROR)
  target_compile_options(mt_audio_device PRIVATE ${MT_WARN_AS_ERROR_FLAGS})
endif()
if(NOT EMSCRIPTEN AND MT_HID_BACKEND STREQUAL "desktop")
  target_compile_definitions(mt_audio_device PRIVATE MT_AUDIO_SDL=1 SDL_MAIN_HANDLED=1)
  if(TARGET SDL3::SDL3-static)
    target_link_libraries(mt_audio_device PUBLIC SDL3::SDL3-static)
  elseif(TARGET SDL3-static)
    target_link_libraries(mt_audio_device PUBLIC SDL3-static)
  else()
    message(FATAL_ERROR "mt_audio_device: не найдена статическая цель SDL3-static (T-258)")
  endif()
else()
  target_compile_definitions(mt_audio_device PRIVATE MT_AUDIO_SDL=0)
endif()

# T-074: UI layer (ui_layer.h v2, ADR-038) — night-crt-osd / Phosphor screens,
# 9 IBM Plex Sans R8 strike metrics; draws only via rr_draw_list_* (RR_PASS_UI).
mt_add_deterministic_module(ui_layer DEPS core_math render_retro core_physics fc_sitl platform_hid SOURCES
  src/ui/ui_hash.c
  src/ui/ui_text.c
  src/ui/ui_font_data.c
  src/ui/ui_core.c
  src/ui/ui_garage.c
  src/ui/ui_gfx.c
  src/ui/ui_calib.c
  src/ui/ui_input.c
  src/ui/ui_keys.c
  src/ui/ui_bf_bridge.c
  src/ui/ui_esc.c
  src/ui/ui_control.c
  src/ui/ui_audio.c
  src/ui/ui_draw_core.c
  src/ui/ui_draw_screens.c
  src/ui/ui_draw_screens2.c
  src/ui/ui_render.c)
target_include_directories(ui_layer PRIVATE src/ui)

# render_retro: T-009 slice 1 — CPU .mtlvl loader/validator + GL stubs (no GL/glad/SDL).
# T-023 adds the shader runtime + generated catalog (no GL libraries linked).
# T-024 adds the GL core slice 1 (lifecycle/caps/RT/FBO/quality, no GL libraries).
# T-032 adds the desktop GL 2.1 loader (function pointers via mt_platform).
mt_add_deterministic_module(render_retro SOURCES
  src/render/rr_hash.c
  src/render/rr_cpu_api.c
  src/render/rr_core.c
  src/render/rr_draw.c
  src/render/rr_level.c
  src/render/rr_level_validate.c
  src/render/rr_level_sections.c
  src/render/rr_shader.c
  src/render/rr_gl_loader.c
  "${MT_SHADER_GEN_DIR}/shader_catalog.c")
target_include_directories(render_retro PRIVATE "${MT_SHADER_GEN_DIR}")
target_link_libraries(render_retro PUBLIC mt_platform)

if(TRUE)
  # Betaflight 4.5.1 host-HAL (ADR-025, T-005/T-017) — единственный backend (ADR-045).
  # submodule -> bf-src + патч-сет -> fc_sitl_bf (реальные исходники) + фасад.
  # T-017: Linux x86_64 (GCC) и Windows x86_64 (clang-cl; COFF/lld-link).
  # T-178: Windows x86 (Win32/i686, PE 0x014C) с clang-cl + lld-link — тот же
  # host-HAL/патч-сет; COFF-переименование секций поддерживает 0x014C.
  # Внимание: CMAKE_SYSTEM_PROCESSOR на x86-сборке остаётся AMD64 (хост),
  # архитектуру цели берём из CMAKE_C_COMPILER_ARCHITECTURE_ID/SIZEOF_VOID_P.
  set(MT_BF_PLATFORM "")
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND
     CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    set(MT_BF_PLATFORM "linux")
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND
         CMAKE_C_COMPILER_ID STREQUAL "Clang" AND
         CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC" AND
         CMAKE_C_COMPILER_ARCHITECTURE_ID MATCHES "^(x64|X64)$" AND
         CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(MT_BF_PLATFORM "windows-clang-cl")
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND
         CMAKE_C_COMPILER_ID STREQUAL "Clang" AND
         CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC" AND
         CMAKE_C_COMPILER_ARCHITECTURE_ID MATCHES "^(X86|x86|i[3-6]86|IA32)$" AND
         CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(MT_BF_PLATFORM "windows-clang-cl-x86")
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
    set(MT_BF_PLATFORM "emscripten")
  endif()
  if(MT_BF_PLATFORM STREQUAL "")
    message(FATAL_ERROR
      "MT_FC_BACKEND=betaflight (ADR-025/ADR-045) поддерживается на Linux x86_64 (GCC), "
      "Windows x86_64/x86 с clang-cl (COFF/MSVC-ABI) и Emscripten WASM.")
  endif()
  if(MT_BF_PLATFORM MATCHES "windows-clang-cl.*" AND
     NOT CMAKE_LINKER MATCHES "lld-link")
    message(FATAL_ERROR
      "MT_FC_BACKEND=betaflight на Windows clang-cl требует lld-link "
      "(CMAKE_LINKER=${CMAKE_LINKER}): MSVC link.exe объединяет секции bf_data/"
      "bf_bss в .data/.bss, и soft-reset BF не находит регионы. Укажите "
      "-DCMAKE_LINKER=<path>/lld-link.exe.")
  endif()
  if(CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    set(MT_BF_MSVC_FRONTEND TRUE)
    set(MT_BF_UPSTREAM_WARN_FLAGS "/w")
  else()
    set(MT_BF_MSVC_FRONTEND FALSE)
    set(MT_BF_UPSTREAM_WARN_FLAGS "-w")
  endif()
  set(MT_BF_HOST_WARN_FLAGS "${MT_WARN_AS_ERROR_FLAGS}")
  if(WIN32)
    # clang-cl/MSVC CRT: fopen/strcpy в тестах/CLI не должны давать C4996 при /WX.
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
  endif()
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(MT_BF_PLATFORM MATCHES "windows-clang-cl.*" AND NOT Python3_Interpreter_FOUND)
    message(FATAL_ERROR
      "MT_FC_BACKEND=betaflight на Windows требует Python 3 (подготовка патчей и "
      "переименование COFF-секций); укажите -DPython3_EXECUTABLE=...")
  endif()
  set(MT_BF_SUBMODULE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/betaflight")
  if(NOT EXISTS "${MT_BF_SUBMODULE}/src/main/target/SITL/target.h")
    message(FATAL_ERROR
      "Не найден submodule third_party/betaflight (тег 4.5.1). Выполните: "
      "git submodule update --init --recursive")
  endif()
  set(MT_BF_SRC "${CMAKE_BINARY_DIR}/bf-src")
  set(MT_BF_PY_ARG "")
  if(Python3_Interpreter_FOUND)
    set(MT_BF_PY_ARG "-DPython3_EXECUTABLE=${Python3_EXECUTABLE}")
  endif()
  set(MT_BF_FORCE_ARG "-DBF_PREPARE_FORCE=OFF")
  if(BF_PREPARE_FORCE)
    set(MT_BF_FORCE_ARG "-DBF_PREPARE_FORCE=ON")
  endif()
  execute_process(
    COMMAND ${CMAKE_COMMAND}
      "-DBF_SUBMODULE_DIR=${MT_BF_SUBMODULE}"
      "-DBF_SRC_DIR=${MT_BF_SRC}"
      "-DBF_PATCH_DIR=${CMAKE_CURRENT_SOURCE_DIR}/src/fc_sitl/patches"
      ${MT_BF_PY_ARG}
      ${MT_BF_FORCE_ARG}
      -P "${CMAKE_CURRENT_SOURCE_DIR}/src/fc_sitl/bf_host/prepare_betaflight.cmake"
    RESULT_VARIABLE MT_BF_PREP_RC)
  if(NOT MT_BF_PREP_RC EQUAL 0)
    message(FATAL_ERROR "Подготовка bf-src и патч-сета не удалась (код ${MT_BF_PREP_RC})")
  endif()

  # Реальное ядро Betaflight 4.5.1 (single-thread, без sockets/pthread) +
  # host-HAL шимы (T-008): контрольный цикл, scheduler/PID/mixer,
  # виртуальные gyro/accel, MSP RX, battery host-инъекция.
  set(MT_BF_UPSTREAM_SOURCES
    "${MT_BF_SRC}/src/main/common/maths.c"
    "${MT_BF_SRC}/src/main/common/filter.c"
    "${MT_BF_SRC}/src/main/common/crc.c"
    "${MT_BF_SRC}/src/main/common/printf.c"
    "${MT_BF_SRC}/src/main/common/typeconversion.c"
    "${MT_BF_SRC}/src/main/common/bitarray.c"
    "${MT_BF_SRC}/src/main/common/sensor_alignment.c"
    "${MT_BF_SRC}/src/main/common/streambuf.c"
    "${MT_BF_SRC}/src/main/common/encoding.c"
    "${MT_BF_SRC}/src/main/common/time.c"
    "${MT_BF_SRC}/src/main/build/debug.c"
    "${MT_BF_SRC}/src/main/build/version.c"
    "${MT_BF_SRC}/src/main/config/config.c"
    "${MT_BF_SRC}/src/main/config/feature.c"
    "${MT_BF_SRC}/src/main/fc/core.c"
    "${MT_BF_SRC}/src/main/fc/rc.c"
    "${MT_BF_SRC}/src/main/fc/rc_controls.c"
    "${MT_BF_SRC}/src/main/fc/rc_adjustments.c"
    "${MT_BF_SRC}/src/main/fc/rc_modes.c"
    "${MT_BF_SRC}/src/main/fc/runtime_config.c"
    "${MT_BF_SRC}/src/main/fc/controlrate_profile.c"
    "${MT_BF_SRC}/src/main/fc/dispatch.c"
    "${MT_BF_SRC}/src/main/fc/stats.c"
    "${MT_BF_SRC}/src/main/fc/tasks.c"
    "${MT_BF_SRC}/src/main/flight/imu.c"
    "${MT_BF_SRC}/src/main/flight/pid.c"
    "${MT_BF_SRC}/src/main/flight/pid_init.c"
    "${MT_BF_SRC}/src/main/flight/mixer.c"
    "${MT_BF_SRC}/src/main/flight/mixer_init.c"
    "${MT_BF_SRC}/src/main/flight/failsafe.c"
    "${MT_BF_SRC}/src/main/flight/position.c"
    "${MT_BF_SRC}/src/main/fc/board_info.c"
    "${MT_BF_SRC}/src/main/drivers/accgyro/accgyro_virtual.c"
    "${MT_BF_SRC}/src/main/drivers/accgyro/accgyro_mpu.c"
    "${MT_BF_SRC}/src/main/drivers/accgyro/accgyro_spi_icm426xx.c"
    "${MT_BF_SRC}/src/main/drivers/accgyro/accgyro_spi_bmi270.c"
    "${MT_BF_SRC}/src/main/drivers/accgyro/gyro_sync.c"
    "${MT_BF_SRC}/src/main/drivers/bus.c"
    "${MT_BF_SRC}/lib/main/BoschSensortec/BMI270-Sensor-API/bmi270_maximum_fifo.c"
    "${MT_BF_SRC}/src/main/drivers/adc.c"
    "${MT_BF_SRC}/src/main/drivers/motor.c"
    "${MT_BF_SRC}/src/main/drivers/serial.c"
    "${MT_BF_SRC}/src/main/drivers/display.c"
    "${MT_BF_SRC}/src/main/drivers/display_canvas.c"
    "${MT_BF_SRC}/src/main/drivers/max7456.c"
    "${MT_BF_SRC}/src/main/io/displayport_max7456.c"
    "${MT_BF_SRC}/src/main/io/displayport_msp.c"
    "${MT_BF_SRC}/src/main/osd/osd.c"
    "${MT_BF_SRC}/src/main/osd/osd_elements.c"
    "${MT_BF_SRC}/src/main/osd/osd_warnings.c"
    "${MT_BF_SRC}/src/main/drivers/flash.c"
    "${MT_BF_SRC}/src/main/drivers/flash_m25p16.c"
    "${MT_BF_SRC}/src/main/drivers/flash_w25m.c"
    "${MT_BF_SRC}/src/main/io/flashfs.c"
    "${MT_BF_SRC}/src/main/blackbox/blackbox.c"
    "${MT_BF_SRC}/src/main/blackbox/blackbox_encoding.c"
    "${MT_BF_SRC}/src/main/blackbox/blackbox_io.c"
    "${MT_BF_SRC}/src/main/io/beeper.c"
    "${MT_BF_SRC}/src/main/drivers/sound_beeper.c"
    "${MT_BF_SRC}/src/main/pg/beeper.c"
    "${MT_BF_SRC}/src/main/pg/beeper_dev.c"
    "${MT_BF_SRC}/src/main/io/serial.c"
    "${MT_BF_SRC}/src/main/io/statusindicator.c"
    "${MT_BF_SRC}/src/main/io/piniobox.c"
    "${MT_BF_SRC}/src/main/msp/msp_box.c"
    "${MT_BF_SRC}/src/main/pg/pg.c"
    "${MT_BF_SRC}/src/main/pg/board.c"
    "${MT_BF_SRC}/src/main/pg/max7456.c"
    "${MT_BF_SRC}/src/main/pg/flash.c"
    "${MT_BF_SRC}/src/main/pg/vcd.c"
    "${MT_BF_SRC}/src/main/pg/displayport_profiles.c"
    "${MT_BF_SRC}/src/main/pg/gyrodev.c"
    "${MT_BF_SRC}/src/main/pg/rx.c"
    "${MT_BF_SRC}/src/main/pg/motor.c"
    "${MT_BF_SRC}/src/main/pg/scheduler.c"
    "${MT_BF_SRC}/src/main/pg/stats.c"
    "${MT_BF_SRC}/src/main/rx/rx.c"
    "${MT_BF_SRC}/src/main/rx/rx_bind.c"
    "${MT_BF_SRC}/src/main/rx/msp.c"
    "${MT_BF_SRC}/src/main/rx/msp_override.c"
    "${MT_BF_SRC}/src/main/scheduler/scheduler.c"
    "${MT_BF_SRC}/src/main/sensors/gyro.c"
    "${MT_BF_SRC}/src/main/sensors/gyro_init.c"
    "${MT_BF_SRC}/src/main/sensors/acceleration.c"
    "${MT_BF_SRC}/src/main/sensors/acceleration_init.c"
    "${MT_BF_SRC}/src/main/sensors/battery.c"
    "${MT_BF_SRC}/src/main/sensors/voltage.c"
    "${MT_BF_SRC}/src/main/sensors/current.c"
    "${MT_BF_SRC}/src/main/sensors/boardalignment.c"
    "${MT_BF_SRC}/src/main/sensors/initialisation.c"
    # T-013: MSP/CLI, CRSF RX, bidir DShot telemetry / RPM filter.
    "${MT_BF_SRC}/src/main/msp/msp.c"
    "${MT_BF_SRC}/src/main/msp/msp_serial.c"
    "${MT_BF_SRC}/src/main/msp/msp_build_info.c"
    "${MT_BF_SRC}/src/main/cli/cli.c"
    "${MT_BF_SRC}/src/main/cli/settings.c"
    "${MT_BF_SRC}/src/main/drivers/buf_writer.c"
    "${MT_BF_SRC}/src/main/common/strtol.c"
    "${MT_BF_SRC}/src/main/common/string_light.c"
    "${MT_BF_SRC}/src/main/common/printf_serial.c"
    "${MT_BF_SRC}/src/main/common/huffman.c"
    "${MT_BF_SRC}/src/main/common/huffman_table.c"
    "${MT_BF_SRC}/src/main/config/simplified_tuning.c"
    "${MT_BF_SRC}/src/main/pg/msp.c"
    "${MT_BF_SRC}/src/main/drivers/dshot.c"
    "${MT_BF_SRC}/src/main/flight/rpm_filter.c"
    "${MT_BF_SRC}/src/main/pg/rpm_filter.c"
    "${MT_BF_SRC}/src/main/rx/crsf.c"
    "${MT_BF_SRC}/src/main/build/build_config.c")
  # Файлы host-HAL: компилируются с -Wall -Wextra -Werror (upstream — -w).
  set(MT_BF_HOST_SOURCES
    "${MT_BF_SRC}/src/main/target/SITL/fc_host.c"
    "${MT_BF_SRC}/src/main/target/SITL/fc_vspi.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/fc_sitl/bf_host/bf_host_clock.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/fc_sitl/bf_host/bf_libm_shim.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/fc_sitl/bf_host/bf_imu_model.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/fc_sitl/imu_model.c")
  add_library(fc_sitl_bf STATIC ${MT_BF_UPSTREAM_SOURCES} ${MT_BF_HOST_SOURCES})
  target_include_directories(fc_sitl_bf PRIVATE
    "${MT_BF_SRC}/src/main" "${MT_BF_SRC}/src/main/target/SITL"
    "${MT_BF_SRC}/lib/main/BoschSensortec/BMI270-Sensor-API"
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/fc_sitl"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/fc_sitl/bf_host")
  target_compile_definitions(fc_sitl_bf PRIVATE
    SIMULATOR_BUILD SITL TARGET_FLASH_SIZE=2048
    __TARGET__="SITL" __REVISION__="4.5.1" __CONFIG_REVISION__="none")
  target_link_libraries(fc_sitl_bf PUBLIC mt_deterministic core_math)
  if(MT_BF_MSVC_FRONTEND)
    target_compile_options(fc_sitl_bf PRIVATE
      "/FI${CMAKE_CURRENT_SOURCE_DIR}/src/fc_sitl/bf_host/bf_host_compat.h")
  else()
    target_compile_options(fc_sitl_bf PRIVATE
      "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/src/fc_sitl/bf_host/bf_host_compat.h")
  endif()
  foreach(src IN LISTS MT_BF_UPSTREAM_SOURCES)
    set_source_files_properties("${src}" PROPERTIES COMPILE_OPTIONS "${MT_BF_UPSTREAM_WARN_FLAGS}")
  endforeach()
  foreach(src IN LISTS MT_BF_HOST_SOURCES)
    set_source_files_properties("${src}" PROPERTIES COMPILE_OPTIONS "${MT_BF_HOST_WARN_FLAGS}")
  endforeach()
  if(MT_BF_PLATFORM MATCHES "windows-clang-cl-x86")
    # T-178: UCRT x86 ceilf — inline через double ceil(); перенаправляем
    # вызовы в этих двух файлах на детерминированный float32 bf_host_ceilf.
    set_property(SOURCE
      "${MT_BF_SRC}/src/main/flight/rpm_filter.c"
      "${MT_BF_SRC}/src/main/osd/osd_elements.c"
      APPEND PROPERTY COMPILE_OPTIONS
      "/FI${CMAKE_CURRENT_SOURCE_DIR}/cmake/bf_x86_ceil_compat.h")
  endif()
  # T-018: MSP DisplayPort — штатный displayport_msp.c + PG-профиль MSP.
  # Макросы включаются точечно для этих файлов (common_pre.h видит USE_OSD
  # только после target.h; не меняем CLI settings/диффы остальных файлов).
  set_source_files_properties(
    "${MT_BF_SRC}/src/main/io/displayport_msp.c"
    "${MT_BF_SRC}/src/main/pg/displayport_profiles.c"
    PROPERTIES COMPILE_DEFINITIONS "USE_MSP_DISPLAYPORT=1;USE_OSD_SD=1")
  set_target_properties(fc_sitl_bf PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS ON
    INTERPROCEDURAL_OPTIMIZATION OFF)
  if(NOT WIN32)
    set_target_properties(fc_sitl_bf PROPERTIES POSITION_INDEPENDENT_CODE ON)
  endif()
  # Детерминированный soft-reset BF (между fc_create/fc_reset): .data/.bss
  # выносятся в секции bf_data/bf_bss (см. fc_host.c / bf_host_get_regions).
  # Linux: GNU objcopy --rename-section (ELF); Windows clang-cl: переименование
  # COFF-секций в .lib (llvm-objcopy не умеет --rename-section для COFF),
  # lld-link сохраняет имена входных секций в PE section table fallback.
  if(MT_BF_PLATFORM MATCHES "windows-clang-cl.*")
    add_custom_command(TARGET fc_sitl_bf POST_BUILD
      COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts/coff_rename_sections.py"
        "$<TARGET_FILE:fc_sitl_bf>"
      VERBATIM)
  elseif(NOT MT_BF_PLATFORM STREQUAL "emscripten")
    find_program(MT_OBJCOPY objcopy REQUIRED)
    add_custom_command(TARGET fc_sitl_bf POST_BUILD
      COMMAND "${MT_OBJCOPY}"
        --rename-section .data=bf_data
        --rename-section .bss=bf_bss
        --rename-section .data.rel.local=bf_data_rl
        --rename-section .data.rel=bf_data_r
        "$<TARGET_FILE:fc_sitl_bf>"
      VERBATIM)
  endif()

  if(MT_BF_PLATFORM STREQUAL "emscripten")
    # В wasm нет именованных секций bf_data/bf_bss: скрипт генерирует таблицу
    # reset-регионов BF (глобализует data/bss-символы в архиве и пишет C-таблицу
    # с адресными relocations) для WASM-safe soft-reset (bf_host_wasm_get_regions).
    set(MT_BF_WASM_RESET_C "${CMAKE_BINARY_DIR}/generated/bf_wasm_reset_table.c")
    add_custom_command(
      OUTPUT "${MT_BF_WASM_RESET_C}"
      COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts/wasm_bf_reset_gen.py"
        --archive "$<TARGET_FILE:fc_sitl_bf>"
        --out-c "${MT_BF_WASM_RESET_C}"
        --ranlib "${CMAKE_RANLIB}"
      DEPENDS "$<TARGET_FILE:fc_sitl_bf>"
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts/wasm_bf_reset_gen.py"
      VERBATIM)
    set_source_files_properties("${MT_BF_WASM_RESET_C}" PROPERTIES GENERATED TRUE)
  endif()

  mt_add_deterministic_module(fc_sitl DEPS core_math SOURCES
    src/fc_sitl/fc_betaflight.c src/fc_sitl/fonts/fc_osd_font_data.c)
  target_include_directories(fc_sitl PRIVATE src/fc_sitl src/fc_sitl/bf_host)
  if(MT_BF_PLATFORM STREQUAL "emscripten")
    target_sources(fc_sitl PRIVATE "${MT_BF_WASM_RESET_C}")
  endif()
  target_link_libraries(fc_sitl PUBLIC fc_sitl_bf)
endif()

# T-026: deterministic CPU reference rasteriser (no GL/SDL/window) consuming the
# read-only CPU level image through rr_level_internal.h views.
mt_add_deterministic_module(rr_ref DEPS core_math core_physics fc_sitl render_retro
  SOURCES src/render/ref/rr_ref.c)
target_include_directories(rr_ref PRIVATE src/render)

# T-219: встроенные поставляемые control-профили из presets/control/*.json
# (единый источник для desktop и WASM/web без файловой системы).
set(MT_DRONE_CONTROL_GEN_DIR "${CMAKE_BINARY_DIR}/generated")
set(MT_DRONE_CONTROL_GEN_C "${MT_DRONE_CONTROL_GEN_DIR}/drone_control_shipped_data.c")
set(MT_DRONE_CONTROL_GEN_H "${MT_DRONE_CONTROL_GEN_DIR}/drone_control_shipped_data.h")
file(GLOB MT_DRONE_CONTROL_SHIPPED CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/presets/control/*.json")
add_custom_command(
  OUTPUT "${MT_DRONE_CONTROL_GEN_C}" "${MT_DRONE_CONTROL_GEN_H}"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/gen_drone_control_embed.py"
          --src "${CMAKE_CURRENT_SOURCE_DIR}/presets/control"
          --out-c "${MT_DRONE_CONTROL_GEN_C}" --out-h "${MT_DRONE_CONTROL_GEN_H}"
  DEPENDS ${MT_DRONE_CONTROL_SHIPPED}
          "${CMAKE_CURRENT_SOURCE_DIR}/scripts/gen_drone_control_embed.py"
  VERBATIM)

if(NOT EMSCRIPTEN)
  # T-026: CLI wrapper (writes deterministic PNG via own stdlib encoder).
  add_executable(mt_ref_render tools/mt_ref_render.c)
  target_include_directories(mt_ref_render PRIVATE src/render)
  target_link_libraries(mt_ref_render PRIVATE rr_ref render_retro core_math mt_deterministic)
  if(NOT WIN32)
    target_link_libraries(mt_ref_render PRIVATE m)
  endif()
  set_target_properties(mt_ref_render PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(mt_ref_render PRIVATE ${MT_WARN_AS_ERROR_FLAGS})
  endif()

  # T-029: deterministic C11 CPU lightmap baker (host-only, not for Emscripten).
  add_executable(mtbake
    tools/mtbake/mtbake.c
    tools/mtbake/mtb_math.c
    tools/mtbake/mtb_json.c
    tools/mtbake/mtb_scene.c
    tools/mtbake/mtb_bake.c
    tools/mtbake/mtb_report.c)
  target_include_directories(mtbake PRIVATE tools/mtbake src/core/math)
  target_link_libraries(mtbake PRIVATE core_math mt_deterministic)
  target_compile_definitions(mtbake PRIVATE _CRT_SECURE_NO_WARNINGS)
  if(NOT WIN32)
    target_link_libraries(mtbake PRIVATE m)
  endif()
  set_target_properties(mtbake PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(mtbake PRIVATE ${MT_WARN_AS_ERROR_FLAGS})
  endif()

  # T-032: real GL 2.1/headless smoke CLI (host-only, not for Emscripten).
  add_executable(mt_gl_smoke tools/mt_gl_smoke.c)
  target_include_directories(mt_gl_smoke PRIVATE src/render)
  target_link_libraries(mt_gl_smoke PRIVATE render_retro mt_platform rr_ref
    core_math mt_deterministic)
  target_compile_definitions(mt_gl_smoke PRIVATE _CRT_SECURE_NO_WARNINGS)
  if(NOT WIN32)
    target_link_libraries(mt_gl_smoke PRIVATE m)
  endif()
  set_target_properties(mt_gl_smoke PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(mt_gl_smoke PRIVATE ${MT_WARN_AS_ERROR_FLAGS})
  endif()

  # T-072: deterministic test-frame PNG generator (analog channel + OSD on the
  # real render_retro GL post path); host-only, not for Emscripten.
  add_executable(mt_test_frames
    tools/mt_test_frames.c
    src/fc_sitl/fonts/fc_osd_font_data.c)
  target_include_directories(mt_test_frames PRIVATE src/render src/ui/camera
    src/fc_sitl/fonts)
  target_link_libraries(mt_test_frames PRIVATE render_retro mt_platform rr_ref
    camera core_math mt_deterministic)
  target_compile_definitions(mt_test_frames PRIVATE _CRT_SECURE_NO_WARNINGS)
  if(NOT WIN32)
    target_link_libraries(mt_test_frames PRIVATE m)
  endif()
  set_target_properties(mt_test_frames PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(mt_test_frames PRIVATE ${MT_WARN_AS_ERROR_FLAGS})
  endif()

  # T-075: mt_app — первая картинка в видимом окне SDL3 (ADR-037): пресет +
  # уровень .mtlvl, cp_world + fc_ctx 8 кГц, камера, video_link (T-082), OSD
  # (font_rev -> rr_osd_set_font), rr_render_frame + present; --headless smoke.
  add_executable(mt_app
    src/app/mt_app.c
    "${MT_DRONE_CONTROL_GEN_C}"
    "${MT_DRONE_CONTROL_GEN_H}"
    src/app/mt_preset.c
    src/app/mt_sim_fc.c
    src/app/app_graphics.c
    src/app/app_audio.c
    src/app/app_audio_output.c
    src/app/app_esc_settings.c
    src/app/esc_4way_engine.c
    src/app/app_esc_bridge.c
    src/app/app_settings.c
    src/app/app_hid_device.c
    src/app/app_ui_assets.c
    src/app/app_level_colliders.c
    src/app/app_loading.c
    src/app/app_fps_window.c
    src/app/app_flight_log.c
    src/app/app_levels.c
    src/app/app_presets.c
    src/app/app_paths.c
    src/app/app_drone_control.c
    src/app/app_bf_bridge.c)
  target_include_directories(mt_app PRIVATE src/app src/render src/platform src/ui
    src/platform/hid src/core/physics src/fc_sitl/bf_host "${MT_DRONE_CONTROL_GEN_DIR}")
  target_link_libraries(mt_app PRIVATE render_retro video_link camera
    core_physics fc_sitl core_math mt_api mt_window_sdl ui_layer platform_hid
    audio_synth mt_audio_device)
  # T-174: runtime-ресурсы разрешаются относительно каталога mt_app;
  # compile-time абсолютные пути сюда НЕ передаются.
  target_compile_definitions(mt_app PRIVATE
    _CRT_SECURE_NO_WARNINGS
    MT_DEFAULT_PRESET="presets/drone_5_freestyle.json"
    MT_PRESETS_DIR="presets"
    MT_LEVELS_DIR="levels"
    MT_ASSETS_UI_DIR="assets/ui"
    MT_APP_VERSION="${PROJECT_VERSION}"
    MT_APP_GIT_COMMIT="${MT_APP_GIT_COMMIT}"
    MT_APP_GIT_COMMIT_FULL="${MT_APP_GIT_COMMIT_FULL}")
  # T-174: вся сборка складывается в одну папку рядом с mt_app: levels/,
  # presets/, assets/ui/. Работает при переносе/переименовании папки сборки.
  add_custom_command(TARGET mt_app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/levels" "$<TARGET_FILE_DIR:mt_app>/levels"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/presets" "$<TARGET_FILE_DIR:mt_app>/presets"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui" "$<TARGET_FILE_DIR:mt_app>/assets/ui"
    COMMENT "Staging runtime data next to mt_app (levels, presets, assets/ui)")
  target_compile_definitions(mt_app PRIVATE MT_FC_BACKEND_BETAFLIGHT=1)
  # T-102 (PP5, Q9): горячий TCP/MSP-мост Configurator к живому fc_ctx mt_app.
  target_sources(mt_app PRIVATE src/app/fc_bridge_io.c src/app/fc_bridge_transport.c)
  target_compile_definitions(mt_app PRIVATE FC_BRIDGE_IO_NO_LEGACY=1)
  if(WIN32)
    target_link_libraries(mt_app PRIVATE ws2_32)
  else()
    set_source_files_properties(src/app/fc_bridge_transport.c PROPERTIES
      COMPILE_DEFINITIONS "_POSIX_C_SOURCE=200809L")
  endif()
  if(NOT WIN32)
    target_link_libraries(mt_app PRIVATE m)
  endif()
  set_target_properties(mt_app PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(mt_app PRIVATE ${MT_WARN_AS_ERROR_FLAGS})
  endif()
endif()

# T-229: C-точка входа браузерной WASM-версии и загрузка .mtlvl через JS-мост
# (fetch -> HEAPU8 -> mt_web_level_submit -> rr_level_load). Публичный
# include/mt_api/* не меняется; сборка/тесты доступны на desktop и Emscripten.
# T-231: браузерный рантайм (WebGL1/ES100, сцена, UI/OSD, platform_hid web,
# storage-адаптер настроек) входит в mt_web_core.
add_library(mt_web_core STATIC
  src/app/mt_web.c
  src/app/mt_web_runtime.c
  src/app/app_web_audio.c
  src/app/app_web_gfx.c
  src/app/app_web_storage.c
  src/app/app_graphics.c
  src/app/app_audio.c
  src/app/app_esc_settings.c
  src/app/esc_4way_engine.c
  src/app/app_ui_assets.c
  src/app/app_level_colliders.c
  src/app/mt_preset.c
  src/app/mt_default_desc.c
  src/app/mt_sim_fc.c
  src/app/app_drone_control.c
  "${MT_DRONE_CONTROL_GEN_C}"
  "${MT_DRONE_CONTROL_GEN_H}")
target_include_directories(mt_web_core PUBLIC src/app "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_include_directories(mt_web_core PRIVATE src/render src/platform src/platform/hid src/ui
  src/core/math src/core/physics src/fc_sitl src/fc_sitl/bf_host src/audio
  "${MT_DRONE_CONTROL_GEN_DIR}")
target_link_libraries(mt_web_core PUBLIC render_retro fc_sitl core_physics camera video_link
  ui_layer platform_hid mt_platform core_math mt_api audio_synth)
target_compile_definitions(mt_web_core PRIVATE _CRT_SECURE_NO_WARNINGS)
set_target_properties(mt_web_core PROPERTIES
  C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(MT_WERROR)
  target_compile_options(mt_web_core PRIVATE ${MT_WARN_AS_ERROR_FLAGS})
endif()

if(EMSCRIPTEN)
  # T-229: браузерная WASM-цель (отдельный выходной каталог build/web).
  # Флаги web-приложения (master §10.3 / ADR-019): ENVIRONMENT=web, FILESYSTEM=0,
  # без NODERAWFS/NODERAWSOCKETS/ASYNCIFY/pthread/LTO; память 64/256 МиБ,
  # рост памяти, стек 1 МиБ, emmalloc; WebGL1/2 — задел T-231.
  add_executable(mt_web src/app/mt_web_main.c)
  target_link_libraries(mt_web PRIVATE mt_web_core)
  set_target_properties(mt_web PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
    OUTPUT_NAME "mt_web"
    SUFFIX ".html"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/web")
  if(MT_WERROR)
    target_compile_options(mt_web PRIVATE ${MT_WARN_AS_ERROR_FLAGS})
  endif()
  target_link_options(mt_web PRIVATE
    -sWASM=1
    -sENVIRONMENT=web
    -sFILESYSTEM=0
    -sMALLOC=emmalloc
    -sSTACK_SIZE=1048576
    -sINITIAL_MEMORY=67108864
    -sMAXIMUM_MEMORY=268435456
    -sALLOW_MEMORY_GROWTH=1
    -sABORTING_MALLOC=0
    -sASSERTIONS=0
    -sMIN_WEBGL_VERSION=1
    -sMAX_WEBGL_VERSION=2
    -sFULL_ES2=1
    -sGL_ENABLE_GET_PROC_ADDRESS=1
    -sEXPORTED_FUNCTIONS=_mt_web_init,_mt_web_shutdown,_mt_web_level_submit,_mt_web_level_unload,_mt_web_level_get_info,_mt_web_level_loaded,_mt_web_level_id,_mt_web_level_tri_count,_mt_web_level_vertex_count,_mt_web_level_image_bytes,_mt_web_level_content_hash,_mt_web_level_name,_mt_web_max_level_bytes,_mt_web_abi_version,_mt_web_api_version,_mt_web_fc_abi,_mt_web_runtime_init,_mt_web_runtime_resize,_mt_web_preset_submit,_mt_web_runtime_start,_mt_web_runtime_menu_start,_mt_web_frame,_mt_web_asset_submit,_mt_web_assets_apply,_mt_web_request_hid,_mt_web_settings_load,_mt_web_settings_save,_mt_web_get_status,_mt_web_last_error,_mt_web_frame_count,_mt_web_tick_count,_mt_web_catalog_reset,_mt_web_level_add,_mt_web_preset_add,_mt_web_ui_select,_mt_web_ui_key,_mt_web_ui_pointer,_mt_web_set_focus,_mt_web_get_ui_info,_mt_web_get_action,_mt_web_action_finish,_mt_web_get_hid_info,_mt_web_get_gfx_info,_mt_web_display_sync,_mt_web_set_loop_mode,_mt_web_ui_flush_pointer,_mt_web_select_level_path,_mt_web_parity_render_cam,_mt_web_get_audio_info,_mt_web_audio_set_page_state,_mt_web_audio_sync,_mt_web_audio_render,_malloc,_free
    -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAP32,HEAPF32
    --shell-file "${CMAKE_CURRENT_SOURCE_DIR}/web/mt_web_shell.html")

  # T-229: детерминированный контракт памяти/загрузки (без путей/времени).
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/mt_web_contract.json" CONTENT
"{
  \"format_version\": 1,
  \"target\": \"mt_web\",
  \"environment\": \"web\",
  \"filesystem\": 0,
  \"initial_memory_bytes\": 67108864,
  \"maximum_memory_bytes\": 268435456,
  \"stack_size_bytes\": 1048576,
  \"allow_memory_growth\": true,
  \"malloc\": \"emmalloc\",
  \"pthreads\": false,
  \"lto\": false,
  \"asyncify\": false,
  \"webgl_min_version\": 1,
  \"webgl_max_version\": 2,
  \"max_level_bytes\": 67108864,
  \"abi_version\": 2,
  \"entry_html\": \"index.html\",
  \"bridge_js\": \"mt_web_bridge.js\",
  \"input_js\": \"mt_web_input.js\",
  \"storage_js\": \"mt_web_storage.js\",
  \"audio_js\": \"mt_web_audio.js\",
  \"audio_worklet_js\": \"mt_web_audio_worklet.js\",
  \"app_js\": \"mt_web_app.js\",
  \"level_submit_symbol\": \"mt_web_level_submit\",
  \"runtime_symbol\": \"mt_web_runtime_init\"
}
")
  set(MT_WEB_BUNDLE_DIR "${CMAKE_BINARY_DIR}/web-bundle")
  set(MT_WEB_BUNDLE_MANIFEST "${MT_WEB_BUNDLE_DIR}/manifest.json")
  file(GLOB_RECURSE MT_WEB_LEVEL_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/levels/*.mtlvl")
  file(GLOB_RECURSE MT_WEB_PRESET_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/presets/*.json")
  file(GLOB_RECURSE MT_WEB_UI_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/*")
  add_custom_command(
    OUTPUT "${MT_WEB_BUNDLE_MANIFEST}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/package_web_bundle.py"
            --source-root "${CMAKE_CURRENT_SOURCE_DIR}"
            --build-dir "${CMAKE_BINARY_DIR}"
            --out "${MT_WEB_BUNDLE_DIR}"
            --contract "${CMAKE_BINARY_DIR}/mt_web_contract.json"
    DEPENDS mt_web
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/package_web_bundle.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/mtlvl_web.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/mtlvl_hash.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/mtgen/etc1.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/web/mt_web_bridge.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/web/mt_web_input.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/web/mt_web_storage.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/web/mt_web_audio.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/web/mt_web_audio_worklet.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/web/mt_web_app.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/web/mt_web_shell.html"
            "${CMAKE_BINARY_DIR}/mt_web_contract.json"
            ${MT_WEB_LEVEL_FILES} ${MT_WEB_PRESET_FILES} ${MT_WEB_UI_FILES}
    COMMENT "Packaging browser WASM bundle (html/js/wasm + assets + manifest)"
    VERBATIM)
  add_custom_target(mt_web_bundle ALL DEPENDS "${MT_WEB_BUNDLE_MANIFEST}")
endif()

add_executable(mt_sim
  src/app/mt_sim_main.c
  src/app/mt_sim_fc.c
  src/app/mt_replay.c
  src/app/mt_default_desc.c
  src/app/mt_preset.c
  src/app/app_paths.c)
target_include_directories(mt_sim PRIVATE src/app src/core/math src/core/physics)
target_link_libraries(mt_sim PRIVATE core_math core_physics fc_sitl mt_api)
target_compile_definitions(mt_sim PRIVATE MT_PRESETS_DIR="presets" MT_FC_BACKEND_BETAFLIGHT=1)
set_target_properties(mt_sim PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(MT_WERROR)
  target_compile_options(mt_sim PRIVATE ${MT_WARN_AS_ERROR_FLAGS})
endif()

if(TRUE)
  # T-019: TCP/serial MSP-мост виртуального VCP Betaflight к Configurator 10.x.
  # Отдельная цель; headless mt_sim/хеши не меняются.
  add_executable(fc_e2e_bridge
    src/app/fc_e2e_bridge.c
    src/app/fc_bridge_io.c
    src/app/fc_bridge_transport.c
    src/app/fc_msp_bridge.c
    src/app/mt_sim_fc.c
    src/app/mt_default_desc.c)
  target_include_directories(fc_e2e_bridge PRIVATE src/app src/core/math)
  target_link_libraries(fc_e2e_bridge PRIVATE core_math core_physics fc_sitl mt_api)
  set_target_properties(fc_e2e_bridge PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(WIN32)
    target_link_libraries(fc_e2e_bridge PRIVATE ws2_32)
  else()
    target_compile_definitions(fc_e2e_bridge PRIVATE _POSIX_C_SOURCE=200809L)
  endif()
  if(MT_WERROR)
    target_compile_options(fc_e2e_bridge PRIVATE ${MT_WARN_AS_ERROR_FLAGS})
  endif()
endif()

if(MT_BUILD_TESTS)
  enable_testing()

  find_package(Python3 COMPONENTS Interpreter REQUIRED)
  set(VECTORS_H "${CMAKE_CURRENT_BINARY_DIR}/generated/vectors.h")
  add_custom_command(
    OUTPUT "${VECTORS_H}"
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/gen_c_vectors.py"
            --vectors "${CMAKE_SOURCE_DIR}/research/04_aerodynamics/test_vectors"
            --out "${VECTORS_H}"
    DEPENDS "${CMAKE_SOURCE_DIR}/tools/gen_c_vectors.py"
    COMMENT "Generating det_math vectors.h")

  add_executable(test_detmath tests/unit/test_detmath.c "${VECTORS_H}")
  target_include_directories(test_detmath PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated" src/core/math)
  target_link_libraries(test_detmath PRIVATE core_math)
  set_target_properties(test_detmath PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_detmath PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME det_math_gate COMMAND test_detmath)

  add_executable(test_core_math_extra tests/unit/test_core_math_extra.c)
  target_link_libraries(test_core_math_extra PRIVATE core_math)
  set_target_properties(test_core_math_extra PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_core_math_extra PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME core_math_extra COMMAND test_core_math_extra)

  add_executable(test_core_body tests/unit/test_core_body.c)
  target_include_directories(test_core_body PRIVATE src/core/body src/core/math)
  target_link_libraries(test_core_body PRIVATE core_body core_math)
  set_target_properties(test_core_body PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_core_body PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME core_body_unit COMMAND test_core_body)

  add_executable(test_core_powertrain tests/unit/test_core_powertrain.c)
  target_link_libraries(test_core_powertrain PRIVATE core_powertrain core_math)
  set_target_properties(test_core_powertrain PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_core_powertrain PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME core_powertrain_unit COMMAND test_core_powertrain)
  # T-002-esc_simulation_bluejay: модель Bluejay v0.21 (настройки/команды/EDT/
  # демодуляция/температура/brake/события/детерминизм).
  add_executable(test_core_powertrain_bluejay
    tests/unit/test_core_powertrain_bluejay.c)
  target_link_libraries(test_core_powertrain_bluejay PRIVATE core_powertrain core_math)
  set_target_properties(test_core_powertrain_bluejay PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_core_powertrain_bluejay PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME core_powertrain_bluejay_unit COMMAND test_core_powertrain_bluejay)
  # T-207: приватное восстановление начального состояния АКБ для replay BF-лога.
  add_executable(test_replay_battery_restore tests/unit/test_replay_battery_restore.c)
  target_link_libraries(test_replay_battery_restore PRIVATE core_powertrain core_math)
  set_target_properties(test_replay_battery_restore PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_replay_battery_restore PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME replay_battery_restore_unit COMMAND test_replay_battery_restore)

  # T-209: согласованность токового предела powertrain и конверт пресетов.
  add_executable(test_powertrain_current_limit
    tests/unit/test_powertrain_current_limit.c
    src/app/mt_preset.c src/app/mt_default_desc.c)
  target_include_directories(test_powertrain_current_limit PRIVATE
    src/app src/core/powertrain src/core/math)
  target_link_libraries(test_powertrain_current_limit PRIVATE
    core_physics core_body core_powertrain core_math)
  set_target_properties(test_powertrain_current_limit PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_powertrain_current_limit PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME powertrain_current_limit_unit
    COMMAND test_powertrain_current_limit)
  set_tests_properties(powertrain_current_limit_unit PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

  add_executable(test_core_physics tests/unit/test_core_physics.c)
  target_include_directories(test_core_physics PRIVATE src/core/math)
  target_link_libraries(test_core_physics PRIVATE core_physics core_body core_powertrain core_math)
  set_target_properties(test_core_physics PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_core_physics PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME core_physics_unit COMMAND test_core_physics)

  add_executable(test_core_physics_refs tests/unit/test_core_physics_refs.c)
  target_include_directories(test_core_physics_refs PRIVATE src/core/math)
  target_link_libraries(test_core_physics_refs PRIVATE core_physics core_body core_powertrain core_math)
  set_target_properties(test_core_physics_refs PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_core_physics_refs PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME core_physics_refs COMMAND test_core_physics_refs)

  add_executable(test_fc_sitl tests/unit/test_fc_sitl.c)
  target_include_directories(test_fc_sitl PRIVATE src/core/math src/fc_sitl/bf_host)
  target_link_libraries(test_fc_sitl PRIVATE fc_sitl core_math)
  set_target_properties(test_fc_sitl PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_fc_sitl PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME fc_sitl_unit COMMAND test_fc_sitl)

  # T-130/ADR-040: приватный профиль паритета (чистые функции, без fc_ctx).
  add_executable(test_fc_parity
    tests/unit/test_fc_parity.c src/fc_sitl/fc_parity.c)
  target_include_directories(test_fc_parity PRIVATE src/fc_sitl src/core/math)
  target_link_libraries(test_fc_parity PRIVATE core_math)
  set_target_properties(test_fc_parity PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_fc_parity PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME fc_parity_unit COMMAND test_fc_parity)

  # T-128: единый RC-центр и карта газ->мотор для Betaflight.
  if(TRUE)
    add_executable(test_rc_center_throttle tests/unit/test_rc_center_throttle.c)
    target_include_directories(test_rc_center_throttle PRIVATE src/fc_sitl/bf_host)
    target_link_libraries(test_rc_center_throttle PRIVATE fc_sitl core_math)
    set_target_properties(test_rc_center_throttle PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_rc_center_throttle PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    target_compile_definitions(test_rc_center_throttle PRIVATE MT_FC_BACKEND_BETAFLIGHT=1)
    add_test(NAME rc_center_throttle COMMAND test_rc_center_throttle)
  endif()

  # T-212: unit-контракт RC-тайминга и IMU-конвейера Betaflight.
  if(TRUE)
    add_executable(test_t212_parity tests/unit/test_t212_parity.c)
    target_include_directories(test_t212_parity PRIVATE
      src/fc_sitl src/fc_sitl/bf_host src/core/math)
    target_link_libraries(test_t212_parity PRIVATE fc_sitl core_math)
    set_target_properties(test_t212_parity PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_t212_parity PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME t212_parity COMMAND test_t212_parity)
  endif()

  # T-134: единый профиль ADR-040 и согласованные дефолты приложения
  # (FC/RC/IMU/газ/висение/таймлайн) для Betaflight (вкл. WASM).
  if(TRUE)
    add_executable(test_app_fc_defaults
      tests/unit/test_app_fc_defaults.c
      src/app/mt_sim_fc.c
      src/app/mt_default_desc.c)
    target_include_directories(test_app_fc_defaults PRIVATE src/app src/core/math)
    target_link_libraries(test_app_fc_defaults PRIVATE fc_sitl core_powertrain core_math mt_api)
    set_target_properties(test_app_fc_defaults PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_app_fc_defaults PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    target_compile_definitions(test_app_fc_defaults PRIVATE MT_FC_BACKEND_BETAFLIGHT=1)
    add_test(NAME app_fc_defaults COMMAND test_app_fc_defaults)
  endif()

  # T-092 / HR-002-PP4: e2e-проверка управления полётом (стики -> рейты/наклон)
  # для обеих сборок: детерминированный прогон cp_step + fc_step с идеальным IMU.
  add_executable(test_flight_control_e2e
    tests/unit/test_flight_control_e2e.c
    src/app/mt_sim_fc.c
    src/app/mt_default_desc.c)
  target_include_directories(test_flight_control_e2e PRIVATE src/app src/core/math src/fc_sitl)
  target_link_libraries(test_flight_control_e2e PRIVATE fc_sitl core_physics core_math)
  set_target_properties(test_flight_control_e2e PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(NOT MSVC)
    target_link_libraries(test_flight_control_e2e PRIVATE m)
  endif()
  if(MT_WERROR)
    target_compile_options(test_flight_control_e2e PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  target_compile_definitions(test_flight_control_e2e PRIVATE MT_FC_BACKEND_BETAFLIGHT=1)
  add_test(NAME flight_control_e2e COMMAND test_flight_control_e2e)

  # T-133: e2e-набор `flight_control_parity`. C-тест гоняет общую матрицу
  # сценариев под текущий бэкенд, считает метрики Level A/B одинаковым кодом
  # и выдаёт их в JSON. Прямое сравнение CR vs BF делает Python-компаратор
  # (--a / --b — пути к двум бинарникам из разных build-деревьев).
  add_executable(test_flight_control_parity
    tests/unit/test_flight_control_parity.c
    src/app/mt_sim_fc.c
    src/app/mt_default_desc.c
    src/app/mt_preset.c)
  target_include_directories(test_flight_control_parity PRIVATE
    src/app src/core/math src/fc_sitl)
  target_link_libraries(test_flight_control_parity PRIVATE
    fc_sitl core_physics core_powertrain core_math)
  target_compile_definitions(test_flight_control_parity PRIVATE
    MT_PRESETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/presets")
  # T-193: тесту нужны per-class профиль/рейты (fc_parity_default_for_class и др.).
  target_sources(test_flight_control_parity PRIVATE src/fc_sitl/fc_parity.c)
  set_target_properties(test_flight_control_parity PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(NOT MSVC)
    target_link_libraries(test_flight_control_parity PRIVATE m)
  endif()
  if(MT_WERROR)
    target_compile_options(test_flight_control_parity PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  target_compile_definitions(test_flight_control_parity PRIVATE MT_FC_BACKEND_BETAFLIGHT=1)
  # Метки/таймауты по образцу существующих тестов: fast = быстрый срез
  # (~3-5 с/бэкенд) в default `ctest -LE slow`; slow = полная матрица
  # (~12-15 с/бэкенд) в `ctest -L slow`; comparator без peer-бинарника
  # возвращает SKIP (77), чтобы default-ctest с одним бэкендом был зелёным.
  add_test(NAME flight_control_parity_fast
    COMMAND test_flight_control_parity --fast)
  # T-199: 31 fast-сценарий на QEMU ARM64 (~4-5 мин) не укладывался в 120 с;
  # 600 с — запас без изменения набора проверок (full/slow остаётся 300 с).
  set_tests_properties(flight_control_parity_fast PROPERTIES
    LABELS "fast;parity" TIMEOUT 600)
  add_test(NAME flight_control_parity
    COMMAND test_flight_control_parity)
  set_tests_properties(flight_control_parity PROPERTIES
    LABELS "slow;parity" TIMEOUT 300)

  if(TRUE)
    add_executable(test_fc_sitl_bf_smoke tests/unit/test_fc_sitl_bf_smoke.c)
    target_link_libraries(test_fc_sitl_bf_smoke PRIVATE fc_sitl core_math)
    set_target_properties(test_fc_sitl_bf_smoke PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_fc_sitl_bf_smoke PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME fc_sitl_bf_smoke COMMAND test_fc_sitl_bf_smoke)

    add_executable(test_fc_sitl_bf_vspi tests/unit/test_fc_sitl_bf_vspi.c)
    target_include_directories(test_fc_sitl_bf_vspi PRIVATE src/fc_sitl/bf_host)
    target_link_libraries(test_fc_sitl_bf_vspi PRIVATE fc_sitl core_math)
    set_target_properties(test_fc_sitl_bf_vspi PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_fc_sitl_bf_vspi PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME fc_sitl_bf_vspi COMMAND test_fc_sitl_bf_vspi)

    add_executable(test_fc_sitl_bf_osd_bb tests/unit/test_fc_sitl_bf_osd_bb.c)
    target_include_directories(test_fc_sitl_bf_osd_bb PRIVATE src/fc_sitl/bf_host)
    target_link_libraries(test_fc_sitl_bf_osd_bb PRIVATE fc_sitl core_math)
    set_target_properties(test_fc_sitl_bf_osd_bb PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_fc_sitl_bf_osd_bb PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME fc_sitl_bf_osd_bb COMMAND test_fc_sitl_bf_osd_bb)

    add_executable(test_fc_sitl_bf_msp tests/unit/test_fc_sitl_bf_msp.c)
    target_include_directories(test_fc_sitl_bf_msp PRIVATE src/fc_sitl/bf_host)
    target_link_libraries(test_fc_sitl_bf_msp PRIVATE fc_sitl core_math)
    set_target_properties(test_fc_sitl_bf_msp PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_fc_sitl_bf_msp PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME fc_sitl_bf_msp COMMAND test_fc_sitl_bf_msp
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/bf_configurator_e2e_transcript.hex")

    # T-218: per-drone профиль управления (ADR-047) — live apply/readback/откат, общие PG,
    # ARM-блокировка, дефолтные профили presets/control, миграция, web-карта.
    add_executable(test_app_drone_control tests/unit/test_app_drone_control.c
      src/app/app_drone_control.c src/fc_sitl/fc_parity.c "${MT_DRONE_CONTROL_GEN_C}"
      "${MT_DRONE_CONTROL_GEN_H}")
    target_include_directories(test_app_drone_control PRIVATE src/app src/fc_sitl
      src/fc_sitl/bf_host "${CMAKE_CURRENT_SOURCE_DIR}/include" "${MT_DRONE_CONTROL_GEN_DIR}")
    target_link_libraries(test_app_drone_control PRIVATE fc_sitl core_math)
    set_target_properties(test_app_drone_control PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_app_drone_control PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME app_drone_control_unit COMMAND test_app_drone_control
      "${CMAKE_CURRENT_SOURCE_DIR}/presets")

    add_executable(test_fc_sitl_bf_imu_noise tests/unit/test_fc_sitl_bf_imu_noise.c)
    target_include_directories(test_fc_sitl_bf_imu_noise PRIVATE src/fc_sitl/bf_host)
    target_link_libraries(test_fc_sitl_bf_imu_noise PRIVATE fc_sitl core_math)
    set_target_properties(test_fc_sitl_bf_imu_noise PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_fc_sitl_bf_imu_noise PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME fc_sitl_bf_imu_noise COMMAND test_fc_sitl_bf_imu_noise)

    # T-127: e2e-сценарии RC smoothing (ранний arm/газ и высокий газ) — только
    # betaflight-бэкенд, где реальный pt3-фильтр BF инициализируется на 1.0 с.
    add_executable(test_fc_sitl_bf_rc_smoothing
      tests/unit/test_fc_sitl_bf_rc_smoothing.c
      src/app/mt_sim_fc.c
      src/app/mt_default_desc.c)
    target_include_directories(test_fc_sitl_bf_rc_smoothing
      PRIVATE src/app src/fc_sitl/bf_host src/core/math)
    target_link_libraries(test_fc_sitl_bf_rc_smoothing
      PRIVATE fc_sitl core_physics core_math)
    if(NOT MSVC)
      # T-127: тест считает наклон через acosf; на Linux/libm линкуется явно,
      # на Windows (clang-cl/MSVC) `acosf` доступен из CRT.
      target_link_libraries(test_fc_sitl_bf_rc_smoothing PRIVATE m)
    endif()
    set_target_properties(test_fc_sitl_bf_rc_smoothing PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_fc_sitl_bf_rc_smoothing PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME fc_sitl_bf_rc_smoothing COMMAND test_fc_sitl_bf_rc_smoothing)

    # T-016 (AUDIT-006 A-005): информативный bench-harness (строки BENCH ... us/tick),
    # без порогов по времени; методика — docs/perf/fc_sitl.md.
    add_executable(test_fc_sitl_bf_bench tests/unit/test_fc_sitl_bf_bench.c)
    target_link_libraries(test_fc_sitl_bf_bench PRIVATE fc_sitl core_math)
    set_target_properties(test_fc_sitl_bf_bench PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_fc_sitl_bf_bench PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME fc_sitl_bf_bench COMMAND test_fc_sitl_bf_bench)

    # T-019: автотест MSP-моста (framing/частичные кадры/reconnect и
    # инвариантность fc_state_hash/sim_state_hash к MSP/CLI-трафику).
    add_executable(test_fc_sitl_bf_bridge
      tests/unit/test_fc_sitl_bf_bridge.c
      src/app/fc_msp_bridge.c
      src/app/fc_bridge_transport.c
      src/app/fc_bridge_io.c
      src/app/mt_sim_fc.c
      src/app/mt_default_desc.c)
    target_include_directories(test_fc_sitl_bf_bridge PRIVATE src/app src/core/math)
    target_link_libraries(test_fc_sitl_bf_bridge PRIVATE fc_sitl core_math core_physics)
    set_target_properties(test_fc_sitl_bf_bridge PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(WIN32)
      target_link_libraries(test_fc_sitl_bf_bridge PRIVATE ws2_32)
    else()
      target_compile_definitions(test_fc_sitl_bf_bridge PRIVATE _POSIX_C_SOURCE=200809L)
    endif()
    if(MT_WERROR)
      target_compile_options(test_fc_sitl_bf_bridge PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME fc_sitl_bf_bridge COMMAND test_fc_sitl_bf_bridge)

    # T-078: загрузка OSD-шрифтов/стартовых картинок (MSP_OSD_CHAR_WRITE ->
    # MAX7456 NVM -> fc_osd_font/font_rev), логотип 160..255 в кадре.
    add_executable(test_fc_sitl_bf_osd_upload tests/unit/test_fc_sitl_bf_osd_upload.c)
    target_include_directories(test_fc_sitl_bf_osd_upload PRIVATE src/fc_sitl/bf_host)
    target_link_libraries(test_fc_sitl_bf_osd_upload PRIVATE fc_sitl core_math)
    set_target_properties(test_fc_sitl_bf_osd_upload PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_fc_sitl_bf_osd_upload PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME fc_sitl_bf_osd_upload COMMAND test_fc_sitl_bf_osd_upload)

    # T-006: реальный BF-бипер (USE_BEEPER) и DShot-команды -> очередь событий.
    add_executable(test_fc_sitl_bf_beeper_dshot tests/unit/test_fc_sitl_bf_beeper_dshot.c)
    target_include_directories(test_fc_sitl_bf_beeper_dshot PRIVATE src/fc_sitl/bf_host)
    target_link_libraries(test_fc_sitl_bf_beeper_dshot PRIVATE fc_sitl core_math)
    set_target_properties(test_fc_sitl_bf_beeper_dshot PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_fc_sitl_bf_beeper_dshot PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME fc_sitl_bf_beeper_dshot COMMAND test_fc_sitl_bf_beeper_dshot)
  endif()

  add_executable(test_replay tests/unit/test_replay.c src/app/mt_replay.c src/core/math/mt_xxh64.c)
  target_include_directories(test_replay PRIVATE src/app src/core/math)
  target_link_libraries(test_replay PRIVATE mt_deterministic)
  set_target_properties(test_replay PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_replay PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME replay_v1_v2 COMMAND test_replay "${CMAKE_CURRENT_BINARY_DIR}")

  add_executable(test_headers tests/headers_all.c)
  target_include_directories(test_headers PRIVATE include)
  add_test(NAME headers_compile COMMAND test_headers)

  # T-069: camera core unit test (lens/view/vib/link/analog/post mask).
  add_executable(test_camera tests/unit/test_camera.c)
  target_include_directories(test_camera PRIVATE src/ui/camera)
  target_link_libraries(test_camera PRIVATE camera core_math)
  set_target_properties(test_camera PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_camera PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME camera_unit COMMAND test_camera)

  # T-254: audio_synth unit/contract (v1.1 append-only API, очереди, seqlock, детерминизм,
  # профили/mute/master, mic ring, границы блоков/каналов). Тест видит приватное состояние
  # (src/audio/audio_internal.h) только для проверки seqlock-ретраев и счётчиков.
  add_executable(test_audio_synth tests/unit/test_audio_synth.c)
  target_include_directories(test_audio_synth PRIVATE src/audio)
  target_link_libraries(test_audio_synth PRIVATE audio_synth core_math)
  set_target_properties(test_audio_synth PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_audio_synth PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME audio_synth_unit COMMAND test_audio_synth)

  # T-256: слои синтеза и событийный голос (BPF/B=2..6, BLDC/ESC, шум, профили,
  # стартовые последовательности BLHeli_S/Bluejay, удары/касание, детерминизм, клики).
  add_executable(test_audio_layers tests/unit/test_audio_layers.c)
  target_include_directories(test_audio_layers PRIVATE src/audio)
  target_link_libraries(test_audio_layers PRIVATE audio_synth core_math)
  set_target_properties(test_audio_layers PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_audio_layers PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME audio_layers_unit COMMAND test_audio_layers)

  # T-257 (ADR-048 §4, RESEARCH-16 §8.1): постобработка audio_synth — фильтры/сатурация,
  # компрессор (статика/attack/release/linked), шины событий/ударов и sidechain-приоритет,
  # профили Low/Medium/High, bypass, peak ceiling, THD, детерминизм, anti-zipper, CPU-bench.
  add_executable(test_audio_post tests/unit/test_audio_post.c)
  target_include_directories(test_audio_post PRIVATE src/audio)
  target_link_libraries(test_audio_post PRIVATE audio_synth core_math)
  # T-257: тест использует sin/cos/pow/log10 из math.h — на Unix/Linux нужна libm
  # (как у test_app_audio_output/mt_app); Windows CRT и Emscripten libm не требуют -lm.
  if(NOT WIN32)
    target_link_libraries(test_audio_post PRIVATE m)
  endif()
  set_target_properties(test_audio_post PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_audio_post PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME audio_post_unit COMMAND test_audio_post)

  # T-069: camera profiles P1-P5 (+16:9 variants) golden test.
  add_executable(test_camera_profiles tests/unit/test_camera_profiles.c)
  target_include_directories(test_camera_profiles PRIVATE src/ui/camera)
  target_link_libraries(test_camera_profiles PRIVATE camera core_math)
  set_target_properties(test_camera_profiles PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_camera_profiles PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME camera_profiles_unit COMMAND test_camera_profiles)

  # T-074: ui_layer unit/contract/golden tests (mock rr_draw_list + platform_hid stubs, no GL).
  add_executable(test_ui_layer tests/unit/test_ui_layer.c)
  target_include_directories(test_ui_layer PRIVATE src/ui)
  target_link_libraries(test_ui_layer PRIVATE ui_layer core_math)
  set_target_properties(test_ui_layer PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_ui_layer PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME ui_layer_unit COMMAND test_ui_layer)
  # T-149: таблица этапов и монотонный прогресс реальной загрузки уровня.
  add_executable(test_app_loading
    tests/unit/test_app_loading.c
    src/app/app_loading.c)
  target_include_directories(test_app_loading PRIVATE src/app src/ui)
  set_target_properties(test_app_loading PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_app_loading PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME app_loading_unit COMMAND test_app_loading)
  # T-161: скользящее окно 500 мс для оценки FPS в UI (синтетические кадры).
  add_executable(test_app_fps_window
    tests/unit/test_app_fps_window.c
    src/app/app_fps_window.c)
  target_include_directories(test_app_fps_window PRIVATE src/app)
  set_target_properties(test_app_fps_window PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_app_fps_window PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME app_fps_window_unit COMMAND test_app_fps_window)
  # T-151: диагностический CSV-лог полёта (формат/шаг/лимит/сегменты/meta.json).
  add_executable(test_app_flight_log
    tests/unit/test_app_flight_log.c
    src/app/app_flight_log.c)
  target_include_directories(test_app_flight_log PRIVATE src/app)
  set_target_properties(test_app_flight_log PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_app_flight_log PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME app_flight_log_unit COMMAND test_app_flight_log
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
  # T-151: сравнение CSV-лога с Betaflight Blackbox (.bbl), stdlib Python.
  add_test(NAME flight_log_compare_selftest
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_flight_log_compare.py"
            --script "${CMAKE_SOURCE_DIR}/scripts/compare_flight_log_bb.py"
            --fixture "${CMAKE_SOURCE_DIR}/docs/handoff/evidence/AUDIT-006-A-001/capture.bbl"
            --workdir "${CMAKE_CURRENT_BINARY_DIR}/flight_log_compare_work")
  # T-114: settings_graphics.json (пресеты/Custom/валидация/миграция/GPU).
  add_executable(test_app_graphics
    tests/unit/test_app_graphics.c
    src/app/app_graphics.c)
  target_include_directories(test_app_graphics PRIVATE src/app src/ui
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_link_libraries(test_app_graphics PRIVATE ui_layer core_math)
  set_target_properties(test_app_graphics PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_app_graphics PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME app_graphics_unit COMMAND test_app_graphics)
  # T-255: settings_audio.json — модель/клампы/валидация/сериализация/загрузка/
  # сохранение/битый файл/no-save/события изменения/независимость от графики.
  add_executable(test_app_audio
    tests/unit/test_app_audio.c
    src/app/app_audio.c)
  target_include_directories(test_app_audio PRIVATE src/app src/ui
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_link_libraries(test_app_audio PRIVATE ui_layer core_math)
  set_target_properties(test_app_audio PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_app_audio PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME app_audio_unit COMMAND test_app_audio)
  # T-001-esc_simulation_bluejay: settings_esc.json — формат/валидация/клампы/
  # round-trip defaults/by_drone/by_motor, атомарная запись, corrupt, приоритет
  # overrides, 4 независимых ESC, применение к cp_world/esc_4way_engine,
  # конвертеры и детерминизм.
  add_executable(test_app_esc_settings
    tests/unit/test_app_esc_settings.c
    src/app/app_esc_settings.c
    src/app/esc_4way_engine.c
    src/app/mt_default_desc.c)
  target_include_directories(test_app_esc_settings PRIVATE src/app src/core/physics
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_link_libraries(test_app_esc_settings PRIVATE core_physics core_powertrain core_body
    core_math)
  set_target_properties(test_app_esc_settings PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_app_esc_settings PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME app_esc_settings_test COMMAND test_app_esc_settings)
  # T-258: маппинг настроек/телеметрии/событий app_audio_output (без устройства;
  # mt_audio_device собирается в stub-режиме MT_AUDIO_SDL=0).
  add_executable(test_app_audio_output
    tests/unit/test_app_audio_output.c
    src/app/app_audio_output.c
    src/platform/mt_audio_device.c)
  target_include_directories(test_app_audio_output PRIVATE src/app src/platform src/ui src/audio
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_link_libraries(test_app_audio_output PRIVATE audio_synth core_math)
  target_compile_definitions(test_app_audio_output PRIVATE MT_AUDIO_SDL=0)
  if(NOT WIN32)
    target_link_libraries(test_app_audio_output PRIVATE m)
  endif()
  set_target_properties(test_app_audio_output PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_app_audio_output PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME app_audio_output_unit COMMAND test_app_audio_output)
  # T-144: settings_calibration.json v2 по устройствам, миграция v1, ключи и политика.
  add_executable(test_app_calibration
    tests/unit/test_app_calibration.c
    src/app/app_settings.c
    src/app/app_graphics.c
    src/app/app_audio.c
    src/app/app_esc_settings.c
    src/app/esc_4way_engine.c)
  target_include_directories(test_app_calibration PRIVATE src/app src/ui src/platform/hid
    src/core/physics src/fc_sitl/bf_host "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_link_libraries(test_app_calibration PRIVATE ui_layer core_math platform_hid
    core_physics core_powertrain core_body)
  set_target_properties(test_app_calibration PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_app_calibration PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME app_calibration_unit COMMAND test_app_calibration)
  # T-102: горячий TCP/MSP-мост Betaflight Configurator (app_bf_bridge):
  # реальный loopback TCP + MSP.
  add_executable(test_app_bf_bridge
    tests/unit/test_app_bf_bridge.c
    src/app/app_bf_bridge.c)
  target_include_directories(test_app_bf_bridge PRIVATE src/app src/core/math
    src/fc_sitl/bf_host "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_link_libraries(test_app_bf_bridge PRIVATE core_math core_physics fc_sitl mt_api)
  target_sources(test_app_bf_bridge PRIVATE
    src/app/fc_bridge_io.c
    src/app/fc_bridge_transport.c
    src/app/mt_sim_fc.c
    src/app/mt_default_desc.c)
  target_compile_definitions(test_app_bf_bridge PRIVATE
    MT_FC_BACKEND_BETAFLIGHT=1 FC_BRIDGE_IO_NO_LEGACY=1)
  if(WIN32)
    target_link_libraries(test_app_bf_bridge PRIVATE ws2_32)
  else()
    set_source_files_properties(src/app/fc_bridge_transport.c PROPERTIES
      COMPILE_DEFINITIONS "_POSIX_C_SOURCE=200809L")
  endif()
  set_target_properties(test_app_bf_bridge PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_app_bf_bridge PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME app_bf_bridge_test COMMAND test_app_bf_bridge)
  # T-004-esc_simulation_bluejay: транспортно-независимый движок 4-way/EEPROM
  # Bluejay v0.21 (layout 208) — CRC/кадры/4 канала/round-trip/детерминизм.
  add_executable(test_esc_4way
    tests/unit/test_esc_4way.c
    src/app/esc_4way_engine.c)
  target_include_directories(test_esc_4way PRIVATE src/app)
  set_target_properties(test_esc_4way PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_esc_4way PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME esc_4way_engine_test COMMAND test_esc_4way)
  # T-004-esc_simulation_bluejay: TCP-мост ESC 127.0.0.1:5762 (MSP_SET_PASSTHROUGH
  # → 4-way → InterfaceExit), loopback-тест по образцу app_bf_bridge.
  add_executable(test_app_esc_bridge
    tests/unit/test_app_esc_bridge.c
    src/app/app_esc_bridge.c
    src/app/esc_4way_engine.c)
  target_include_directories(test_app_esc_bridge PRIVATE src/app
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_sources(test_app_esc_bridge PRIVATE
    src/app/fc_bridge_io.c
    src/app/fc_bridge_transport.c)
  target_compile_definitions(test_app_esc_bridge PRIVATE FC_BRIDGE_IO_NO_LEGACY=1)
  if(WIN32)
    target_link_libraries(test_app_esc_bridge PRIVATE ws2_32)
  else()
    set_source_files_properties(src/app/fc_bridge_transport.c PROPERTIES
      COMPILE_DEFINITIONS "_POSIX_C_SOURCE=200809L")
  endif()
  set_target_properties(test_app_esc_bridge PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_app_esc_bridge PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME app_esc_bridge_test COMMAND test_app_esc_bridge)
  if(TRUE)
    # T-183: транспорт MSP-моста — raw TCP + WebSocket (RFC6455), 16/64-бит
    # исходящие фреймы, backpressure.
    add_executable(test_fc_bridge_transport
      tests/unit/test_fc_bridge_transport.c
      src/app/fc_bridge_transport.c)
    target_include_directories(test_fc_bridge_transport PRIVATE src/app)
    if(WIN32)
      target_link_libraries(test_fc_bridge_transport PRIVATE ws2_32)
    else()
      set_source_files_properties(src/app/fc_bridge_transport.c PROPERTIES
        COMPILE_DEFINITIONS "_POSIX_C_SOURCE=200809L")
    endif()
    set_target_properties(test_fc_bridge_transport PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_fc_bridge_transport PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME fc_bridge_transport_test COMMAND test_fc_bridge_transport)
  endif()
  # T-073: platform_hid unit test (виртуальный/инъекционный бэкенд; публичный контракт).
  add_executable(test_platform_hid tests/unit/test_platform_hid.c)
  target_include_directories(test_platform_hid PRIVATE src/platform/hid)
  target_link_libraries(test_platform_hid PRIVATE platform_hid)
  set_target_properties(test_platform_hid PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_platform_hid PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  if(MT_HID_BACKEND STREQUAL "virtual")
    target_compile_definitions(test_platform_hid PRIVATE MT_HID_TEST_VIRTUAL=1)
  endif()
  add_test(NAME platform_hid_unit COMMAND test_platform_hid)
  if(MT_HID_BACKEND STREQUAL "desktop")
    add_executable(test_platform_hid_smoke tests/unit/test_platform_hid_smoke.c)
    target_include_directories(test_platform_hid_smoke PRIVATE src/platform/hid)
    target_link_libraries(test_platform_hid_smoke PRIVATE platform_hid)
    set_target_properties(test_platform_hid_smoke PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_platform_hid_smoke PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME platform_hid_smoke COMMAND test_platform_hid_smoke)
  endif()
  if(NOT EMSCRIPTEN)
    add_executable(test_platform_hid_bench tests/unit/test_platform_hid_bench.c)
    target_include_directories(test_platform_hid_bench PRIVATE src/platform/hid)
    target_link_libraries(test_platform_hid_bench PRIVATE platform_hid)
    set_target_properties(test_platform_hid_bench PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_platform_hid_bench PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME platform_hid_bench COMMAND test_platform_hid_bench)
  endif()

  # T-082: радиотракт/VTX — video_link в пресетах, дом пилота = спавн уровня,
  # динамический SNR/окклюзия/Френель, analog-параметры, AGC/freeze, детерминизм.
  add_executable(test_video_link tests/unit/test_video_link.c
    src/app/mt_preset.c)
  target_include_directories(test_video_link PRIVATE src/app src/core/math)
  target_link_libraries(test_video_link PRIVATE video_link render_retro camera
    core_math core_physics core_body core_powertrain)
  set_target_properties(test_video_link PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_video_link PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME video_link_unit COMMAND test_video_link
    "${CMAKE_CURRENT_SOURCE_DIR}/presets/drone_3_cinewhoop.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/presets/drone_5_freestyle.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/presets/drone_7_longrange.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/levels/race_ring/race_ring.mtlvl"
    "${CMAKE_CURRENT_SOURCE_DIR}/levels/bando/bando.mtlvl")

  # T-066 (ADR-030 §6): контракт версии mt_api — строка "1.1" и макросы.
  add_executable(test_api_version tests/unit/test_api_version.c)
  target_link_libraries(test_api_version PRIVATE mt_api)
  set_target_properties(test_api_version PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_api_version PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME api_version_contract COMMAND test_api_version)

  add_executable(test_presets tests/unit/test_presets.c
    src/app/mt_preset.c src/app/mt_default_desc.c)
  target_include_directories(test_presets PRIVATE src/app src/core/math)
  target_link_libraries(test_presets PRIVATE core_physics core_body core_powertrain core_math)
  set_target_properties(test_presets PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_presets PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME preset_loader
    COMMAND test_presets
            "presets/drone_3_cinewhoop.json"
            "presets/drone_5_freestyle.json"
            "presets/drone_7_longrange.json"
            "presets/drone_tinywhoop_75.json")
  set_tests_properties(preset_loader PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

  add_executable(test_render_retro_level tests/unit/test_render_retro_level.c)
  target_include_directories(test_render_retro_level PRIVATE src/render)
  target_link_libraries(test_render_retro_level PRIVATE render_retro)
  set_target_properties(test_render_retro_level PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_render_retro_level PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME mtlvl_unit COMMAND test_render_retro_level
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.mtlvl")

  if(NOT EMSCRIPTEN)
    # T-094 (HR-002-2e): перенос COLL .mtlvl в физический мир (OBB/материалы) —
    # дрон садится на верх коллайдера уровня (wall race_ring, convex silo bando),
    # а без коллайдеров проваливается; детерминизм двух прогонов. Host-only:
    # тест читает файлы уровней с диска (в WASM-сборке не регистрируется).
    add_executable(test_level_colliders
      tests/unit/test_level_colliders.c
      src/app/app_level_colliders.c
      src/app/mt_preset.c)
    target_include_directories(test_level_colliders PRIVATE
      src/app src/render src/core/physics src/core/math)
    target_link_libraries(test_level_colliders PRIVATE
      render_retro core_physics core_body core_powertrain core_math mt_api)
    if(NOT WIN32)
      target_link_libraries(test_level_colliders PRIVATE m)
    endif()
    target_compile_definitions(test_level_colliders PRIVATE
      MT_LEVELS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/levels"
      MT_PRESETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/presets")
    set_target_properties(test_level_colliders PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_level_colliders PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME level_colliders_test COMMAND test_level_colliders)

    # T-125: устойчивая контактная опора на земле (4 сферы в точках лучей,
    # дедупликация ground_y_m/OBB-пола, покой на 3"/5"/7" и yaw 0/30/60/90,
    # наклонные/краевые поверхности, посадка, равенство тяг в покое).
    add_executable(test_ground_support
      tests/unit/test_ground_support.c
      src/app/mt_preset.c)
    target_include_directories(test_ground_support PRIVATE
      src/app src/core/body src/core/physics src/core/math)
    target_link_libraries(test_ground_support PRIVATE
      core_physics core_body core_powertrain core_math mt_api)
    if(NOT WIN32)
      target_link_libraries(test_ground_support PRIVATE m)
    endif()
    target_compile_definitions(test_ground_support PRIVATE
      MT_PRESETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/presets")
    set_target_properties(test_ground_support PROPERTIES
      C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(MT_WERROR)
      target_compile_options(test_ground_support PRIVATE
        ${MT_TEST_WARN_AS_ERROR_FLAGS})
    endif()
    add_test(NAME ground_support_test COMMAND test_ground_support
      "${CMAKE_CURRENT_SOURCE_DIR}/presets/drone_3_cinewhoop.json"
      "${CMAKE_CURRENT_SOURCE_DIR}/presets/drone_5_freestyle.json"
      "${CMAKE_CURRENT_SOURCE_DIR}/presets/drone_7_longrange.json")
    # T-198: перф-гейт 25 мкс/тик (best of 3, clock()) чувствителен к конкуренции
    # CPU в `ctest -j`; тест запускается последовательно (порог не меняется).
    set_tests_properties(ground_support_test PROPERTIES RUN_SERIAL TRUE)
  endif()

  # T-023: mock-GL shader runtime test (render_retro already contains rr_shader.c
  # and the generated catalog; mock table supplies all GL calls, no real GL).
  add_executable(test_rr_shader tests/unit/test_rr_shader.c)
  target_include_directories(test_rr_shader PRIVATE
    src/render "${MT_SHADER_GEN_DIR}")
  target_link_libraries(test_rr_shader PRIVATE render_retro)
  set_target_properties(test_rr_shader PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_rr_shader PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME render_retro_shader_unit COMMAND test_rr_shader)

  # T-024: mock-GL GL-core test (lifecycle/caps/RT/FBO/quality/shader init,
  # mock table supplies all GL calls, no real GL).
  add_executable(test_rr_core tests/unit/test_rr_core.c)
  target_include_directories(test_rr_core PRIVATE
    src/render "${MT_SHADER_GEN_DIR}")
  target_link_libraries(test_rr_core PRIVATE render_retro)
  set_target_properties(test_rr_core PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_rr_core PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME render_retro_core_unit COMMAND test_rr_core)

  # T-026: CPU reference rasteriser unit test (no GL). Uses the existing
  # example fixture (zero geometry) and the synthetic asset fixture.
  add_executable(test_rr_ref tests/unit/test_rr_ref.c)
  target_include_directories(test_rr_ref PRIVATE src/render)
  target_link_libraries(test_rr_ref PRIVATE rr_ref render_retro)
  set_target_properties(test_rr_ref PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_rr_ref PRIVATE
      ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME render_retro_ref_unit COMMAND test_rr_ref
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.mtlvl"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/rr_ref/synthetic_assets.mtlvl")

  add_test(NAME mtool_mtlvl
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_mtlvl_build.py"
            --tool "${CMAKE_SOURCE_DIR}/tools/mtlvl_build.py"
            --json "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.json"
            --mlvl "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.mtlvl"
            --c-checker "$<TARGET_FILE:test_render_retro_level>")

  add_test(NAME mtool_mtlvl_1_1
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_mtlvl_1_1.py"
            --tool "${CMAKE_SOURCE_DIR}/tools/mtlvl_build.py"
            --mtool "${CMAKE_SOURCE_DIR}/tools/mtool.py"
            --json "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.json"
            --mlvl "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.mtlvl")

  add_test(NAME mtool_mtlvl_t063
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_mtlvl_t063.py"
            --tool "${CMAKE_SOURCE_DIR}/tools/mtlvl_build.py"
            --mtool "${CMAKE_SOURCE_DIR}/tools/mtool.py"
            --json "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.json"
            --mlvl "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.mtlvl")

  # T-230: web-вариант .mtlvl (RGBA8/RGB565/ETC1, RGBA4444-лайтмапы) и форматы.
  add_test(NAME mtool_mtlvl_web_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_mtlvl_web.py"
            --tool "${CMAKE_SOURCE_DIR}/tools/mtlvl_web.py"
            --builder "${CMAKE_SOURCE_DIR}/tools/mtlvl_build.py"
            --fixture "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/rr_ref/synthetic_assets.mtlvl"
            --levels-dir "${CMAKE_SOURCE_DIR}/levels"
            --c-checker "$<TARGET_FILE:test_render_retro_level>"
            --workdir "${CMAKE_CURRENT_BINARY_DIR}/mtool_mtlvl_web_work")

  # T-154: restricted YAML loader (vendored pure-Python PyYAML 6.0.5).
  add_test(NAME level_yaml_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_level_yaml.py"
            --tools "${CMAKE_SOURCE_DIR}/tools")

  # T-155: YAML/JSON CLI integration for level tools (mtlvl_build/mtool).
  add_test(NAME level_yaml_cli_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_level_yaml_cli.py"
            --tools "${CMAKE_SOURCE_DIR}/tools")

  # T-156: deterministic YAML emitter with anchors/aliases (>=75 B subtrees).
  add_test(NAME level_yaml_dump_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_level_yaml_dump.py"
            --tools "${CMAKE_SOURCE_DIR}/tools")

  # T-157: dual-format levels (levels/*/level.yaml next to level.json).
  add_test(NAME level_yaml_dual_format_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_level_yaml_dual_format.py"
            --tools "${CMAKE_SOURCE_DIR}/tools")

  # T-223: универсальный offline PID-пайплайн/инструмент (algorithm v2, T-251).
  add_test(NAME pid_tuning_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_pid_tuning.py"
            --repo-root "${CMAKE_SOURCE_DIR}"
            --tool "${CMAKE_SOURCE_DIR}/tools/pid_tune.py"
            --workdir "${CMAKE_CURRENT_BINARY_DIR}/pid_tuning_test_work")

  add_test(NAME mtool_gen_texture_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_gen_texture.py"
            --mtool "${CMAKE_SOURCE_DIR}/tools/mtool.py"
            --workdir "${CMAKE_CURRENT_BINARY_DIR}/mtool_gen_texture")

  add_test(NAME mtool_gen_mesh_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_gen_mesh.py"
            --mtool "${CMAKE_SOURCE_DIR}/tools/mtool.py"
            --workdir "${CMAKE_CURRENT_BINARY_DIR}/mtool_gen_mesh")

  add_test(NAME props_catalog_test COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_props_catalog.py" --mtool "${CMAKE_SOURCE_DIR}/tools/mtool.py" --props-dir "${CMAKE_SOURCE_DIR}/assets/props" --builder "${CMAKE_SOURCE_DIR}/tools/props_catalog_build.py")

  add_test(NAME shader_gen_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_shader_gen.py"
            --tool "${CMAKE_SOURCE_DIR}/tools/shader_gen.py"
            --shaders "${CMAKE_SOURCE_DIR}/shaders")

  # T-077: конвертер OSD-шрифта MAX7456/Betaflight .mcm <-> компактный шрифт.
  add_test(NAME mtool_osd_mcm_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_osd_mcm.py"
            --tool "${CMAKE_SOURCE_DIR}/tools/osd_mcm.py"
            --workdir "${CMAKE_CURRENT_BINARY_DIR}/mtool_osd_mcm")

  # T-078: загрузка OSD-шрифта .mcm по MSP_OSD_CHAR_WRITE в SITL-мост (TCP).
  add_test(NAME mtool_upload_osd_font_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_upload_osd_font.py"
            --tool "${CMAKE_SOURCE_DIR}/tools/upload_osd_font.py"
            --workdir "${CMAKE_CURRENT_BINARY_DIR}/mtool_upload_osd_font")

  if(TARGET mt_ref_render)
    add_test(NAME mtool_preview_test
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_mtool_preview.py"
              --tool "${CMAKE_SOURCE_DIR}/tools/mtool.py"
              --json "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.json"
              --mlvl "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.mtlvl"
              --ref-level "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/rr_ref/synthetic_assets.mtlvl"
              --ref-renderer "$<TARGET_FILE:mt_ref_render>"
              --workdir "${CMAKE_CURRENT_BINARY_DIR}/mtool_preview")
    add_test(NAME mt_ref_render_test
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_mt_ref_render.py"
              --tool "$<TARGET_FILE:mt_ref_render>"
              --mlvl "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.mtlvl"
              --asset-level "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/rr_ref/synthetic_assets.mtlvl"
              --workdir "${CMAKE_CURRENT_BINARY_DIR}/mt_ref_render_test_work")
    if(TARGET mt_gl_smoke)
      add_test(NAME mt_gl_smoke_test
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_mt_gl_smoke.py"
                --tool "$<TARGET_FILE:mt_gl_smoke>"
                --level "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/rr_ref/synthetic_assets.mtlvl"
                --example-level "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.mtlvl"
                --workdir "${CMAKE_CURRENT_BINARY_DIR}/mt_gl_smoke_test_work")
      set_tests_properties(mt_gl_smoke_test PROPERTIES SKIP_RETURN_CODE 77)
      # T-072: deterministic test-frame PNG generator (analog/SNR + OSD).
      add_test(NAME mt_test_frames_test
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_test_frames.py"
                --tool "$<TARGET_FILE:mt_test_frames>"
                --cameras "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/rr_ref/level_render_cameras.json"
                --repo-root "${CMAKE_SOURCE_DIR}"
                --workdir "${CMAKE_CURRENT_BINARY_DIR}/mt_test_frames_test_work")
      set_tests_properties(mt_test_frames_test PROPERTIES SKIP_RETURN_CODE 77)
      add_test(NAME render_golden_test
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_render_golden.py"
                --ref-tool "$<TARGET_FILE:mt_ref_render>"
                --gl-tool "$<TARGET_FILE:mt_gl_smoke>"
                --level "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/rr_ref/synthetic_assets.mtlvl"
                --cameras "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/rr_ref/golden_cameras.json"
                --hashes "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/rr_ref/golden_hashes.json"
                --ssim-tool "${CMAKE_SOURCE_DIR}/tools/mt_ssim.py"
                --levels-cameras "${CMAKE_SOURCE_DIR}/tests/fixtures/rr_ref/level_render_cameras.json"
                --levels-hashes "${CMAKE_SOURCE_DIR}/tests/fixtures/rr_ref/level_render_hashes.json"
                --repo-root "${CMAKE_SOURCE_DIR}"
                --workdir "${CMAKE_CURRENT_BINARY_DIR}/render_golden_test_work")
      set_tests_properties(render_golden_test PROPERTIES SKIP_RETURN_CODE 77)
      # T-050: synthetic dense-prop stress scene (AUDIT-007a A-004) — budgets
      # close to the Stage 3 limits (210 DC / 131 270 tris), determinism,
      # CPU golden, GL/CPU SSIM and the 1280x720 --bench FPS gate.
      add_test(NAME render_stress_scene_test
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_stress_scene.py"
                --gl-tool "$<TARGET_FILE:mt_gl_smoke>"
                --ref-tool "$<TARGET_FILE:mt_ref_render>"
                --fixture "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/stress/stress_scene.mtlvl"
                --golden "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/stress/stress_scene_golden.json"
                --generator "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/stress/make_stress_scene.py"
                --mtlvl-tool "${CMAKE_SOURCE_DIR}/tools/mtlvl_build.py"
                --ssim-tool "${CMAKE_SOURCE_DIR}/tools/mt_ssim.py"
                --workdir "${CMAKE_CURRENT_BINARY_DIR}/render_stress_scene_test_work")
      set_tests_properties(render_stress_scene_test PROPERTIES SKIP_RETURN_CODE 77)
      # T-070: real-GL post/analog/draw-list/capture-after-post smoke test.
      add_executable(test_rr_post_gl tests/unit/test_rr_post_gl.c)
      target_include_directories(test_rr_post_gl PRIVATE src/render)
      target_link_libraries(test_rr_post_gl PRIVATE render_retro mt_platform rr_ref
        core_math mt_deterministic)
      target_compile_definitions(test_rr_post_gl PRIVATE _CRT_SECURE_NO_WARNINGS)
      if(NOT WIN32)
        target_link_libraries(test_rr_post_gl PRIVATE m)
      endif()
      set_target_properties(test_rr_post_gl PROPERTIES
        C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
      if(MT_WERROR)
        target_compile_options(test_rr_post_gl PRIVATE ${MT_WARN_AS_ERROR_FLAGS})
      endif()
      add_test(NAME render_retro_post_gl_test
        COMMAND $<TARGET_FILE:test_rr_post_gl>
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/rr_ref/synthetic_assets.mtlvl")
      set_tests_properties(render_retro_post_gl_test PROPERTIES SKIP_RETURN_CODE 77)
    endif()
  else()
    add_test(NAME mtool_preview_test
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_mtool_preview.py"
              --tool "${CMAKE_SOURCE_DIR}/tools/mtool.py"
              --json "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.json"
              --mlvl "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.mtlvl"
              --workdir "${CMAKE_CURRENT_BINARY_DIR}/mtool_preview")
  endif()

  if(TARGET mtbake)
    add_test(NAME mtbake_core_test
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_mtbake.py"
              --tool "$<TARGET_FILE:mtbake>"
              --workdir "${CMAKE_CURRENT_BINARY_DIR}/mtbake_test_work")
    add_test(NAME mtool_lightmap_test
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_lightmap_pipeline.py"
              --mtool "${CMAKE_SOURCE_DIR}/tools/mtool.py"
              --mtlvl-build "${CMAKE_SOURCE_DIR}/tools/mtlvl_build.py"
              --mtbake "$<TARGET_FILE:mtbake>"
              --c-checker "$<TARGET_FILE:test_render_retro_level>"
              --fixture-json "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.json"
              --fixture-mlvl "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mtlvl/example_level.mtlvl"
              --workdir "${CMAKE_CURRENT_BINARY_DIR}/mtool_lightmap")
    add_test(NAME level_bando_test
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_level_bando.py"
              --mtool "${CMAKE_SOURCE_DIR}/tools/mtool.py"
              --mtbake "$<TARGET_FILE:mtbake>"
              --c-checker "$<TARGET_FILE:test_render_retro_level>"
              --level-dir "${CMAKE_SOURCE_DIR}/levels/bando"
              --workdir "${CMAKE_CURRENT_BINARY_DIR}/level_bando_test")
    # T-046: fast single-run gate stays in the default CTest set; the full
    # deterministic double-run rebuild carries the `slow` label and is run by
    # `ctest -L slow` (dedicated job / nightly / local, never every PR job).
    add_test(NAME level_race_ring_test
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_level_race_ring.py"
              --mtool "${CMAKE_SOURCE_DIR}/tools/mtool.py"
              --mtbake "$<TARGET_FILE:mtbake>"
              --level-dir "${CMAKE_SOURCE_DIR}/levels/race_ring"
              --layout-plan "${CMAKE_SOURCE_DIR}/docs/current_research/02_level_race_ring/layout_plan.json"
              --c-checker "$<TARGET_FILE:test_render_retro_level>"
              --workdir "${CMAKE_CURRENT_BINARY_DIR}/level_race_ring"
              --mode fast)
    set_tests_properties(level_race_ring_test PROPERTIES LABELS "level")
    add_test(NAME level_race_ring_test_slow
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_level_race_ring.py"
              --mtool "${CMAKE_SOURCE_DIR}/tools/mtool.py"
              --mtbake "$<TARGET_FILE:mtbake>"
              --level-dir "${CMAKE_SOURCE_DIR}/levels/race_ring"
              --layout-plan "${CMAKE_SOURCE_DIR}/docs/current_research/02_level_race_ring/layout_plan.json"
              --c-checker "$<TARGET_FILE:test_render_retro_level>"
              --workdir "${CMAKE_CURRENT_BINARY_DIR}/level_race_ring_test_slow"
              --mode full)
    set_tests_properties(level_race_ring_test_slow PROPERTIES LABELS "slow;level")
    # T-046: level-agnostic fast gate for any additional level directory
    # present in the tree (e.g. levels/bando once T-041 lands).  Per-level full
    # double-run tests keep their own coverage under the `slow` label.
    if(EXISTS "${CMAKE_SOURCE_DIR}/levels/bando/level.json")
      add_test(NAME level_bando_fast
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_level_fast.py"
                --mtool "${CMAKE_SOURCE_DIR}/tools/mtool.py"
                --mtbake "$<TARGET_FILE:mtbake>"
                --c-checker "$<TARGET_FILE:test_render_retro_level>"
                --level-dir "${CMAKE_SOURCE_DIR}/levels/bando"
                --workdir "${CMAKE_CURRENT_BINARY_DIR}/level_bando_fast")
      set_tests_properties(level_bando_fast PROPERTIES LABELS "level")
    endif()
    if(TEST level_bando_test)
      set_tests_properties(level_bando_test PROPERTIES LABELS "slow;level")
    endif()
  endif()

  # T-174: динамическое обнаружение уровней/метаданных (без правок C-кода).
  add_executable(test_app_levels tests/unit/test_app_levels.c
    src/app/app_levels.c src/app/app_paths.c)
  target_include_directories(test_app_levels PRIVATE src/app)
  set_target_properties(test_app_levels PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_app_levels PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME app_levels_unit COMMAND test_app_levels)

  # T-206: динамическое обнаружение пресетов дрона и их метаданных.
  add_executable(test_app_presets tests/unit/test_app_presets.c
    src/app/app_presets.c src/app/app_paths.c)
  target_include_directories(test_app_presets PRIVATE src/app)
  set_target_properties(test_app_presets PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_app_presets PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME app_presets_unit COMMAND test_app_presets)

  # T-229: web-точка входа: загрузка .mtlvl через submit-путь (как из JS-моста),
  # ошибки формата/размера, реальные уровни race_ring/bando.
  add_executable(test_web_level tests/unit/test_web_level.c)
  target_include_directories(test_web_level PRIVATE src/app
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_link_libraries(test_web_level PRIVATE mt_web_core)
  set_target_properties(test_web_level PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_web_level PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME web_level_unit COMMAND test_web_level
    "${CMAKE_CURRENT_SOURCE_DIR}/levels/race_ring/race_ring.mtlvl"
    "${CMAKE_CURRENT_SOURCE_DIR}/levels/bando/bando.mtlvl")

  # T-231: storage-адаптер браузерных настроек (UI/graphics/HID-профиль).
  add_executable(test_web_runtime tests/unit/test_web_runtime.c)
  target_include_directories(test_web_runtime PRIVATE src/app src/ui src/platform/hid
    src/core/physics "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_link_libraries(test_web_runtime PRIVATE mt_web_core)
  set_target_properties(test_web_runtime PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_web_runtime PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  target_include_directories(test_web_runtime PRIVATE src/fc_sitl/bf_host)
  add_test(NAME web_runtime_unit COMMAND test_web_runtime)

  # T-259: web-аудио — маппинг настроек/дескриптора/телеметрии/событий
  # (чистые функции app_web_audio + контракт mt_web_audio_info).
  add_executable(test_web_audio tests/unit/test_web_audio.c)
  target_include_directories(test_web_audio PRIVATE src/app src/ui src/audio
    src/core/math src/core/physics "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_link_libraries(test_web_audio PRIVATE mt_web_core)
  set_target_properties(test_web_audio PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(MT_WERROR)
    target_compile_options(test_web_audio PRIVATE ${MT_TEST_WARN_AS_ERROR_FLAGS})
  endif()
  add_test(NAME web_audio_unit COMMAND test_web_audio)

  # T-231: JS-глю ввода/хранилища/сценария (Node, без npm).
  add_test(NAME web_runtime_js_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_web_runtime.py"
            --repo-root "${CMAKE_SOURCE_DIR}")
  set_tests_properties(web_runtime_js_test PROPERTIES SKIP_RETURN_CODE 77)

  # T-259: Node-тест WebAudio-моста (AudioWorklet/ScriptProcessor/autoplay/ошибки).
  add_test(NAME web_audio_js_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_web_audio_js.py"
            --repo-root "${CMAKE_SOURCE_DIR}")
  set_tests_properties(web_audio_js_test PROPERTIES SKIP_RETURN_CODE 77)

  # T-229: JS-мост fetch -> HEAPU8 -> _mt_web_level_submit (Node, без npm).
  add_test(NAME web_bridge_js_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_web_bridge.py"
            --bridge "${CMAKE_SOURCE_DIR}/web/mt_web_bridge.js"
            --test "${CMAKE_SOURCE_DIR}/tests/tooling/web_bridge_test.js")
  set_tests_properties(web_bridge_js_test PROPERTIES SKIP_RETURN_CODE 77)

  # T-229: детерминированная упаковка/манифест/WASM-контракт/бюджеты.
  add_test(NAME web_bundle_unit_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_web_bundle.py"
            --repo-root "${CMAKE_SOURCE_DIR}")
  if(TARGET mt_web_bundle)
    add_test(NAME web_bundle_check_test
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/scripts/check_web_bundle.py"
              --bundle "${MT_WEB_BUNDLE_DIR}"
              --require-levels race_ring,bando
              --size-report "${CMAKE_SOURCE_DIR}/scripts/size_report.py")
  endif()

  if(TARGET mt_app)
    # T-174: портативность (перенос папки сборки/другой cwd/новая папка уровня),
    # отсутствие абсолютных compile-time путей в выводе и упаковка.
    add_test(NAME portable_dist_test
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_portable_dist.py"
              --app "$<TARGET_FILE:mt_app>"
              --source-root "${CMAKE_SOURCE_DIR}"
              --presets-dir "${CMAKE_CURRENT_SOURCE_DIR}/presets"
              --workdir "${CMAKE_CURRENT_BINARY_DIR}/portable_dist_work")
    # T-075: headless-smoke mt_app (без окна/GL) и опциональный реальный GL
    # smoke/скриншот (нет SDL/дисплея -> SKIP 77, если не MT_APP_REQUIRE_GL=1).
    add_test(NAME mt_app_smoke
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_mt_app.py"
              --mode headless
              --app "$<TARGET_FILE:mt_app>"
              --level "${CMAKE_CURRENT_SOURCE_DIR}/levels/race_ring/race_ring.mtlvl"
              --level-bando "${CMAKE_CURRENT_SOURCE_DIR}/levels/bando/bando.mtlvl"
              --presets-dir "${CMAKE_CURRENT_SOURCE_DIR}/presets"
              --workdir "${CMAKE_CURRENT_BINARY_DIR}/mt_app_smoke_work"
              --fc-backend "${MT_FC_BACKEND}")
    add_test(NAME mt_app_gl_smoke
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_mt_app.py"
              --mode gl
              --app "$<TARGET_FILE:mt_app>"
              --level "${CMAKE_CURRENT_SOURCE_DIR}/levels/race_ring/race_ring.mtlvl"
              --level-bando "${CMAKE_CURRENT_SOURCE_DIR}/levels/bando/bando.mtlvl"
              --presets-dir "${CMAKE_CURRENT_SOURCE_DIR}/presets"
              --workdir "${CMAKE_CURRENT_BINARY_DIR}/mt_app_gl_smoke_work"
              --fc-backend "${MT_FC_BACKEND}")
    set_tests_properties(mt_app_gl_smoke PROPERTIES SKIP_RETURN_CODE 77)
    # T-076: e2e headless сценарии Stage 4 (UI/HID/настройки/калибровка).
    add_test(NAME mt_app_e2e
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_mt_app.py"
              --mode e2e
              --app "$<TARGET_FILE:mt_app>"
              --level "${CMAKE_CURRENT_SOURCE_DIR}/levels/race_ring/race_ring.mtlvl"
              --level-bando "${CMAKE_CURRENT_SOURCE_DIR}/levels/bando/bando.mtlvl"
              --presets-dir "${CMAKE_CURRENT_SOURCE_DIR}/presets"
              --workdir "${CMAKE_CURRENT_BINARY_DIR}/mt_app_e2e_work"
              --fc-backend "${MT_FC_BACKEND}")
    # T-151: CSV-лог полёта (формат/шаг/wall_time/лимит/сегменты) и Blackbox .bbl.
    add_test(NAME flight_log_e2e
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_flight_log_e2e.py"
              --app "$<TARGET_FILE:mt_app>"
              --workdir "${CMAKE_CURRENT_BINARY_DIR}/flight_log_e2e_work"
              --fc-backend "${MT_FC_BACKEND}"
              --compare-script "${CMAKE_SOURCE_DIR}/scripts/compare_flight_log_bb.py")
  endif()

  add_test(NAME check_symbols_selftest
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_check_symbols.py"
            --script "${CMAKE_SOURCE_DIR}/scripts/check_symbols.py")

  # T-106: идемпотентность prepare_betaflight (stamp/инвалидация/force, лёгкий тест
  # на фиктивном submodule, без сборки Betaflight).
  add_test(NAME betaflight_prepare_idempotency_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_betaflight_prepare_idempotent.py"
            --prepare "${CMAKE_SOURCE_DIR}/src/fc_sitl/bf_host/prepare_betaflight.cmake"
            --patchset "${CMAKE_SOURCE_DIR}/scripts/betaflight_patchset.py"
            --cmake "${CMAKE_COMMAND}"
            --workdir "${CMAKE_CURRENT_BINARY_DIR}/betaflight_prepare_test_work")

  # T-079: гигиена кодировки — mojibake/UTF-8 во всех текстовых файлах репозитория.
  add_test(NAME encoding_hygiene_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_encoding_hygiene.py"
            --script "${CMAKE_SOURCE_DIR}/scripts/check_mojibake.py"
            --root "${CMAKE_SOURCE_DIR}")

  # T-137: офлайн-бенчмарк настроек графики (stdlib): план/покрытие, парсер
  # вывода mt_app, timestamp мс, метаданные в заголовке, ошибки/таймауты,
  # форматы JSONL/CSV, AST-проверка импортов, упаковка комплекта.
  add_test(NAME gfx_bench_unit_test
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/tooling/test_gfx_benchmark.py"
            --tool "${CMAKE_SOURCE_DIR}/tools/gfx_bench/mt_gfx_bench.py"
            --core "${CMAKE_SOURCE_DIR}/tools/gfx_bench/bench_core.py"
            --package "${CMAKE_SOURCE_DIR}/tools/gfx_bench/package_bundle.py"
            --repo "${CMAKE_SOURCE_DIR}"
            --workdir "${CMAKE_CURRENT_BINARY_DIR}/gfx_bench_unit_work")

  add_test(NAME determinism_free_fall
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/scripts/run_determinism.py"
            --sim "$<TARGET_FILE:mt_sim>"
            --replay "${CMAKE_SOURCE_DIR}/tests/replays/free_fall.mtreplay"
            --golden "${CMAKE_SOURCE_DIR}/tests/determinism/golden/free_fall.hashes"
            --workdir "${CMAKE_CURRENT_BINARY_DIR}")

  foreach(scen hover step terminal crash)
    add_test(NAME det_${scen}
      COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/scripts/run_determinism.py"
              --sim "$<TARGET_FILE:mt_sim>"
              --replay "${CMAKE_SOURCE_DIR}/tests/replays/${scen}.mtreplay"
              --golden "${CMAKE_SOURCE_DIR}/tests/determinism/golden/${scen}.hashes"
              --workdir "${CMAKE_CURRENT_BINARY_DIR}/det_${scen}"
              --scenario ${scen})
  endforeach()

  add_test(NAME det_hover_bf
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/scripts/run_determinism.py"
            --sim "$<TARGET_FILE:mt_sim>"
            --replay "${CMAKE_SOURCE_DIR}/tests/replays/hover_bf.mtreplay"
            --golden "${CMAKE_SOURCE_DIR}/tests/determinism/golden/hover_bf.hashes"
            --workdir "${CMAKE_CURRENT_BINARY_DIR}/det_hover_bf"
            --scenario hover_bf)

  # T-046: cost hints for parallel `ctest -j` (CTest launches the highest COST
  # tests first, so long level/tooling tests overlap instead of forming a tail;
  # estimated seconds per test, measured on the dev machine).
  foreach(_cost IN ITEMS
      "level_race_ring_test_slow=120" "level_bando_test=120"
      "level_race_ring_test=60" "level_bando_fast=60"
      "mtool_mtlvl=30" "mtool_mtlvl_1_1=20" "mtool_mtlvl_t063=15" "mtool_gen_texture_test=20"
      "mtool_mtlvl_web_test=40"
      "mtool_lightmap_test=20" "render_golden_test=35" "mt_gl_smoke_test=15"
      "mt_test_frames_test=25"
      "mt_app_smoke=20" "mt_app_gl_smoke=25" "mt_app_e2e=30"
      "mtool_preview_test=12" "mtool_gen_mesh_test=10"
      "render_stress_scene_test=6")
    string(REPLACE "=" ";" _kv "${_cost}")
    list(GET _kv 0 _tn)
    list(GET _kv 1 _tc)
    if(TEST ${_tn})
      set_tests_properties(${_tn} PROPERTIES COST ${_tc})
    endif()
  endforeach()
endif()

if(EMSCRIPTEN)
  set(MT_WASM_NODE_FLAGS -sENVIRONMENT=node -sEXIT_RUNTIME=1)
  # T-197: test_flight_control_parity читает Racing-пресеты с диска (T-193) —
  # без NODERAWFS WASM/Node-сборка видит только пустую MEMFS.
  foreach(tgt mt_sim test_replay test_presets test_powertrain_current_limit
          test_render_retro_level test_rr_ref
          test_video_link test_flight_control_parity test_fc_sitl_bf_msp
          test_web_level test_app_drone_control test_app_esc_settings)
    target_link_options(${tgt} PRIVATE ${MT_WASM_NODE_FLAGS}
      -sFILESYSTEM=1 -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1
      -sINITIAL_MEMORY=67108864 -sMAXIMUM_MEMORY=268435456
      -sSTACK_SIZE=1048576 -sMALLOC=emmalloc -sABORTING_MALLOC=0)
  endforeach()
  # TCP/MSP-мост в WASM/Node: реальный node:net вместо WebSocket-эмуляции
  # Emscripten (которая требует npm-пакет ws).
  foreach(tgt test_fc_sitl_bf_bridge test_app_bf_bridge test_fc_bridge_transport
          test_app_esc_bridge fc_e2e_bridge)
    target_link_options(${tgt} PRIVATE -sNODERAWSOCKETS=1)
  endforeach()
  # Тесты моста используют ожидание событий в цикле: в Node/WASM нужен
  # Asyncify + emscripten_sleep, чтобы отдавать управление event loop (node:net).
  foreach(tgt test_fc_sitl_bf_bridge test_app_bf_bridge test_fc_bridge_transport)
    target_link_options(${tgt} PRIVATE -sASYNCIFY=1)
  endforeach()
  foreach(tgt test_detmath test_core_math_extra test_headers test_api_version
          test_rr_shader test_rr_core test_camera test_camera_profiles
          test_audio_synth test_audio_layers test_audio_post test_platform_hid
          test_esc_4way)
    target_link_options(${tgt} PRIVATE ${MT_WASM_NODE_FLAGS})
  endforeach()
  foreach(tgt test_core_body test_core_powertrain test_core_physics test_core_physics_refs)
    target_link_options(${tgt} PRIVATE ${MT_WASM_NODE_FLAGS})
  endforeach()
endif()
