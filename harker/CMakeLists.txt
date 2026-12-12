cmake_minimum_required(VERSION 3.20)
project(harker VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(HARKER_BUILD_TESTS "Build the core tests" ON)
option(HARKER_BUILD_GAME "Build the game and tools (needs SDL3)" ON)
option(HARKER_ENABLE_AI "Build the chart generator backends (see cmake/GeneratorBackends.cmake)" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# Warnings that apply to everything in the tree.
add_library(harker_options INTERFACE)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(harker_options INTERFACE -Wall -Wextra -Wpedantic)
endif()

# --- core ---------------------------------------------------------------------
# Chart, judgement, replay, clock mapping and mixing. No SDL, no OS headers:
# this target is what every platform shares, and it builds on its own with
# -DHARKER_BUILD_GAME=OFF.
add_library(harker_core STATIC
  src/core/chart.cpp
  src/core/judge.cpp
  src/core/mixer.cpp
  src/core/replay.cpp
  src/core/session.cpp
  src/core/song_clock.cpp
)
target_include_directories(harker_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(harker_core PRIVATE harker_options)

# --- process ------------------------------------------------------------------
# Starting a child process and reading its output while it runs. No SDL and no
# core, so the generator's subprocess backend and the game can both use it.
add_library(harker_process STATIC)
target_include_directories(harker_process PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(harker_process PRIVATE harker_options)
if(WIN32)
  target_sources(harker_process PRIVATE src/platform/windows/process_windows.cpp)
else()
  target_sources(harker_process PRIVATE src/platform/posix/process_posix.cpp)
endif()

# --- generator ----------------------------------------------------------------
# The chart generator's interface, its registry, the reference backend and the
# Mapperatorinator backend. No SDL and no core, so it also builds with
# -DHARKER_BUILD_GAME=OFF; the Mapperatorinator backend starts a process
# through harker_process, which is the operating system and not a library that
# has to be found. With HARKER_ENABLE_AI=OFF nothing else is compiled in; see
# cmake/GeneratorBackends.cmake.
add_library(harker_generator STATIC
  src/generator/generator.cpp
  src/generator/backends/canned.cpp
  src/generator/backends/mapperatorinator.cpp
)
target_include_directories(harker_generator PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(harker_generator PUBLIC harker_process PRIVATE harker_options)

if(HARKER_ENABLE_AI)
  include(GeneratorBackends)
  harker_add_generator_backends(harker_generator)
endif()

# --- tests --------------------------------------------------------------------
if(HARKER_BUILD_TESTS)
  enable_testing()
  add_executable(harker_core_tests tests/core_tests.cpp src/platform/zip_reader.cpp)
  target_link_libraries(harker_core_tests PRIVATE harker_core harker_options)
  add_test(NAME harker_core_tests COMMAND harker_core_tests)

  # The configuration file and the key bindings need no SDL.
  add_executable(harker_config_tests
    tests/config_tests.cpp
    src/app/config.cpp
    src/platform/keymap.cpp
  )
  # config.hpp includes generator/generator.hpp, so this links the generator
  # target even though nothing in it has to be resolved yet.
  target_link_libraries(harker_config_tests PRIVATE
    harker_core harker_generator harker_options)
  add_test(NAME harker_config_tests COMMAND harker_config_tests)

  # The chart generator, the checks a generated chart has to pass and the
  # choice of a chart's source need neither SDL nor a window.
  add_executable(harker_generator_tests
    tests/generator_tests.cpp
    src/app/chart_source.cpp
    src/app/config.cpp
    src/platform/keymap.cpp
  )
  target_link_libraries(harker_generator_tests PRIVATE
    harker_core harker_generator harker_options)
  add_test(NAME harker_generator_tests COMMAND harker_generator_tests)

  # The parts of the presentation layer that need neither SDL nor a window:
  # what the picture knows about the notes, and the geometry of the lanes.
  add_executable(harker_app_tests
    tests/app_tests.cpp
    src/app/game/melody.cpp
    src/app/game/spectrum.cpp
    src/app/key_sound.cpp
    src/app/note_states.cpp
  )
  target_link_libraries(harker_app_tests PRIVATE harker_core harker_options)
  add_test(NAME harker_app_tests COMMAND harker_app_tests)
endif()

# --- chart_gen ----------------------------------------------------------------
# Makes a chart for an audio file, or checks one, without a window and without
# SDL: it is there in a core-only build too.
add_executable(chart_gen
  tools/chart_gen.cpp
  src/app/chart_source.cpp
  src/app/config.cpp
  src/platform/keymap.cpp
)
target_link_libraries(chart_gen PRIVATE harker_core harker_generator harker_options)

if(HARKER_BUILD_GAME)
  include(Dependencies)

  # --- platform ---------------------------------------------------------------
  # The window and input (SDL, shared by all desktops) plus the native audio
  # backends of this system.
  find_package(Threads REQUIRED)

  add_library(harker_platform STATIC
    src/platform/audio_convert.cpp
    src/platform/audio_decode.cpp
    src/platform/audio_output.cpp
    src/platform/host_time.cpp
    src/platform/desktop/keymap_sdl.cpp
    src/platform/desktop/sdl_host.cpp
    src/platform/keymap.cpp
    src/platform/null/audio_null.cpp
  )
  target_link_libraries(harker_platform
    PUBLIC harker_core SDL3::SDL3 Threads::Threads
    PRIVATE harker_options harker_process
  )
  harker_add_host_clock(harker_platform)
  harker_add_audio_backends(harker_platform)

  # --- game -------------------------------------------------------------------
  # The sources of the presentation layer and the shell around it. The game
  # and the offscreen screenshot tool draw the same screens, so they share
  # this list; only their entry points differ.
  set(HARKER_APP_SOURCES
    src/app/app.cpp
    src/app/audio_assets.cpp
    src/app/chart_source.cpp
    src/app/config.cpp
    src/app/environment.cpp
    src/app/font.cpp
    src/app/game/spectrum.cpp
    src/app/game/melody.cpp
    src/app/game/visualizer.cpp
    src/app/key_sound.cpp
    src/app/library.cpp
    src/app/menu/draw.cpp
    src/app/menu/layout.cpp
    src/app/menu/menu.cpp
    src/app/menu/pages.cpp
    src/app/menu/state.cpp
    src/app/note_states.cpp
    src/app/overlay/overlay.cpp
    src/app/package_source.cpp
    src/app/paint.cpp
    src/app/resources.cpp
    src/app/theme.cpp
    src/app/ui/fracture.cpp
    src/app/ui/shapes.cpp
    src/app/ui/term.cpp
    src/app/ui/widgets.cpp
    src/app/game/view.cpp
    src/platform/zip_reader.cpp
  )
  add_executable(harker ${HARKER_APP_SOURCES} src/app/main.cpp)
  target_link_libraries(harker PRIVATE harker_platform harker_generator harker_options)
  # Where the menu's icons, fonts and wallpaper live. The game reads them at
  # run time; HARKER_ASSETS overrides this path.
  target_compile_definitions(harker PRIVATE
    HARKER_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets/y2k")

  # The offscreen screenshot tool: it builds fixed frames and writes them as
  # PNGs, without a window and without an X display. See tools/shot/README.md.
  add_executable(harker_shot ${HARKER_APP_SOURCES} tools/shot/shot.cpp)
  target_link_libraries(harker_shot PRIVATE harker_platform harker_generator harker_options)
  target_compile_definitions(harker_shot PRIVATE
    HARKER_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets/y2k")

  # --- tools ------------------------------------------------------------------
  add_executable(touch_probe tools/touch_probe.cpp src/app/audio_assets.cpp)
  target_link_libraries(touch_probe PRIVATE harker_platform harker_options)

  # What the keys sound like, with and without the rules, as WAV files to
  # listen to. Needs the game's SDL only to decode the two key sounds.
  add_executable(key_sound_demo
    tools/key_sound_demo.cpp
    src/app/audio_assets.cpp
    src/app/game/melody.cpp
    src/app/game/spectrum.cpp
    src/app/key_sound.cpp
  )
  target_link_libraries(key_sound_demo PRIVATE harker_platform harker_options)

  add_executable(clock_probe tools/clock_probe.cpp)
  target_link_libraries(clock_probe PRIVATE harker_platform harker_options)

  # --- platform tests ---------------------------------------------------------
  # The key names of the configuration are this platform's own, so checking
  # them needs the SDL platform layer.
  if(HARKER_BUILD_TESTS)
    add_executable(harker_platform_tests tests/platform_tests.cpp)
    target_link_libraries(harker_platform_tests PRIVATE harker_platform harker_options)
    add_test(NAME harker_platform_tests COMMAND harker_platform_tests)
  endif()
endif()
