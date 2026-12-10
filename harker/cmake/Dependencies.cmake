# Dependencies: SDL3 and the native audio libraries.
include_guard(GLOBAL)

# --- optional local sysroot ----------------------------------------------------
# Headers and libraries that are not installed system-wide, in a tree that
# mirrors /usr. This is for machines where the distro packages cannot be
# installed; a normal build does not need it and never picks one up by itself.
#
# The path must be plain ASCII: pkg-config escapes everything else in its
# output, which breaks the flags it hands to CMake.
set(HARKER_SYSROOT "" CACHE PATH "Root of a local tree with extra headers and libraries")

if(HARKER_SYSROOT)
  message(STATUS "harker: using local sysroot ${HARKER_SYSROOT}")
  list(APPEND CMAKE_PREFIX_PATH "${HARKER_SYSROOT}/usr")
  set(_harker_pc_dirs "${HARKER_SYSROOT}/usr/lib/pkgconfig" "${HARKER_SYSROOT}/usr/share/pkgconfig")
  if(CMAKE_LIBRARY_ARCHITECTURE)
    list(APPEND CMAKE_PREFIX_PATH "${HARKER_SYSROOT}/usr/${CMAKE_LIBRARY_ARCHITECTURE}")
    list(PREPEND _harker_pc_dirs
         "${HARKER_SYSROOT}/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}/pkgconfig")
  endif()
  # Search only the sysroot, and rewrite the /usr paths in its .pc files to
  # point inside it.
  list(JOIN _harker_pc_dirs ":" _harker_pc_path)
  set(ENV{PKG_CONFIG_LIBDIR} "${_harker_pc_path}")
  set(ENV{PKG_CONFIG_SYSROOT_DIR} "${HARKER_SYSROOT}")
endif()

# --- SDL3 ----------------------------------------------------------------------
# An installed SDL3 is used when there is one. Otherwise the pinned release is
# downloaded and built as part of this project, so a clean checkout builds the
# same way on every platform. To build from a copy that is already on disk,
# pass -DFETCHCONTENT_SOURCE_DIR_SDL3=/path/to/SDL3-3.4.22 instead.
option(HARKER_FETCH_SDL3 "Download SDL3 when no installed copy is found" ON)

# HarmonyOS needs SDL's OHOS port, which is only on SDL's main branch and not
# in any release yet. Set this to the commit that carries the port and has been
# tested on a device to build SDL from git instead of the pinned release:
#
#   cmake -S . -B build -DHARKER_SDL3_GIT_TAG=<commit>
#
# Desktop and Android keep using the pinned release, so their builds stay
# reproducible.
set(HARKER_SDL3_GIT_TAG "" CACHE STRING "SDL3 commit to build (empty: the pinned release)")

find_package(SDL3 3.4 QUIET CONFIG)
if(NOT SDL3_FOUND)
  if(NOT HARKER_FETCH_SDL3)
    message(FATAL_ERROR
      "SDL3 was not found. Install its development package, or configure with "
      "-DHARKER_FETCH_SDL3=ON to download it.")
  endif()

  include(FetchContent)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
  set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(SDL_TESTS OFF CACHE BOOL "" FORCE)

  # SDL3 refuses to configure on Linux when an X11 extension it was asked for
  # is missing, so the ones the game does not need are switched off here.
  # XTest only fakes pointer events.
  set(SDL_X11_XTEST OFF CACHE BOOL "" FORCE)
  # XScreenSaver keeps the screen awake while the game is played by touch
  # alone. It needs libxss; without it the feature is dropped.
  find_package(X11 QUIET)
  if(NOT X11_Xss_FOUND)
    message(STATUS "harker: libxss not found, SDL3 is built without screensaver support")
    set(SDL_X11_XSCRNSAVER OFF CACHE BOOL "" FORCE)
  endif()

  if(HARKER_SDL3_GIT_TAG)
    message(STATUS "harker: building SDL3 from git at ${HARKER_SDL3_GIT_TAG}")
    FetchContent_Declare(SDL3
      GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
      GIT_TAG ${HARKER_SDL3_GIT_TAG}
      GIT_SHALLOW OFF
    )
  else()
    FetchContent_Declare(SDL3
      URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
      URL_HASH SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
  endif()
  FetchContent_MakeAvailable(SDL3)
endif()

# --- the platform's own monotonic clock -----------------------------------------
# The host clock is SDL's tick counter. The audio backends of a platform report
# their timestamps in that platform's own monotonic clock, so the platform layer
# has to read that clock to convert between the two. One source file per
# platform; a platform with none cannot build.
function(harker_add_host_clock target)
  if(WIN32)
    target_sources(${target} PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/windows/host_time_windows.cpp")
  elseif(APPLE)
    target_sources(${target} PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/macos/host_time_macos.cpp")
  else()
    target_sources(${target} PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/posix/host_time_posix.cpp")
  endif()
endfunction()

# --- native audio backends -----------------------------------------------------
# Compiles the backends this system provides into `target` and defines the
# HARKER_AUDIO_* switches that make the factory pick them up. A new platform
# adds one branch here and one source file; nothing else changes.
function(harker_add_audio_backends target)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig REQUIRED)

    pkg_check_modules(PIPEWIRE IMPORTED_TARGET libpipewire-0.3)
    if(PIPEWIRE_FOUND)
      target_sources(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/linux/audio_pipewire.cpp")
      target_compile_definitions(${target} PRIVATE HARKER_AUDIO_PIPEWIRE)
      target_link_libraries(${target} PRIVATE PkgConfig::PIPEWIRE)
      message(STATUS "harker: audio backend pipewire ${PIPEWIRE_VERSION}")
    endif()

    pkg_check_modules(ALSA IMPORTED_TARGET alsa)
    if(ALSA_FOUND)
      target_sources(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/linux/audio_alsa.cpp")
      target_compile_definitions(${target} PRIVATE HARKER_AUDIO_ALSA)
      target_link_libraries(${target} PRIVATE PkgConfig::ALSA)
      message(STATUS "harker: audio backend alsa ${ALSA_VERSION}")
    endif()

    if(NOT PIPEWIRE_FOUND AND NOT ALSA_FOUND)
      message(WARNING
        "harker: neither PipeWire nor ALSA was found. Only the null audio "
        "backend is available; install libpipewire-0.3-dev and libasound2-dev.")
    endif()
  else()
    message(WARNING
      "harker: no native audio backend for ${CMAKE_SYSTEM_NAME} yet. Only the "
      "null audio backend is available.")
  endif()
endfunction()
