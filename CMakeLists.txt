# The native game: the recovered sources (src/) with SDL3 in place of Win32 and DirectX
# (port/), for Windows, macOS and Linux, 64-bit. The Makefile builds the original
# efz.exe; this builds the same game to run natively. See docs/native.md.
#
# The same sources also build headless (port/headless/, docs/headless.md): efz_env, a
# library that runs batches of games on all cores without a window or sound, for
# training agents; efz-headless, the game run that way for the compatibility test; and
# efz-bench. -DEFZ_GAME=OFF builds only those, without SDL3.
#
#   cmake -B build-native -G Ninja && cmake --build build-native
#   build-native/efz --data /path/to/EFZ
cmake_minimum_required(VERSION 3.16)
# The oldest macOS the programs start on; without it, the build machine's SDK's version
# (a build on macOS 15 would start on nothing older). Before project(), which reads it.
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "The oldest macOS the programs run on")
project(efz LANGUAGES C CXX)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(EFZ_GAME "Build the game (needs SDL3)" ON)
option(EFZ_HEADLESS "Build the headless library and tools (port/headless/)" ON)

# SDL3: a pinned release, built with the game and linked statically, unless
# EFZ_SYSTEM_SDL3 asks for an installed one. EFZ_SDL3_ARCHIVE can point at a local copy
# of the release tarball.
option(EFZ_SYSTEM_SDL3 "Use an installed SDL3 instead of building one" OFF)
set(EFZ_SDL3_VERSION 3.4.18)
set(EFZ_SDL3_SHA256 9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3)
set(EFZ_SDL3_ARCHIVE
    "https://github.com/libsdl-org/SDL/releases/download/release-${EFZ_SDL3_VERSION}/SDL3-${EFZ_SDL3_VERSION}.tar.gz"
    CACHE STRING "SDL3 release tarball (URL or path)")
if(EFZ_GAME)
  if(EFZ_SYSTEM_SDL3)
    find_package(SDL3 REQUIRED CONFIG)
  else()
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL3 URL "${EFZ_SDL3_ARCHIVE}" URL_HASH SHA256=${EFZ_SDL3_SHA256})
    FetchContent_MakeAvailable(SDL3)
  endif()
endif()

# Video files of fights (port/mp4.cpp, docs/logging.md): H.264 pictures from minih264's
# encoder (one header, public domain: CC0) and Opus sound from libopus (BSD), in an MP4
# written by the game. Pinned like SDL3; EFZ_OPUS_ARCHIVE and EFZ_MINIH264_HEADER can
# point at local copies.
set(EFZ_OPUS_VERSION 1.5.2)
set(EFZ_OPUS_SHA256 65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1)
set(EFZ_OPUS_ARCHIVE
    "https://downloads.xiph.org/releases/opus/opus-${EFZ_OPUS_VERSION}.tar.gz"
    CACHE STRING "libopus release tarball (URL or path)")
set(EFZ_MINIH264_COMMIT b0baea7a80ef9d12da97301dd1099b8791b5ba43)
set(EFZ_MINIH264_SHA256 661afe7802b4e1174e8389632f3ee437b903e036a9c91a7f035830947c6a7aae)
set(EFZ_MINIH264_HEADER
    "https://raw.githubusercontent.com/lieff/minih264/${EFZ_MINIH264_COMMIT}/minih264e.h"
    CACHE STRING "minih264's encoder header, minih264e.h (URL or path)")
if(EFZ_GAME)
  include(FetchContent)
  set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
  set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
  set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
  set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
  set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(opus URL "${EFZ_OPUS_ARCHIVE}" URL_HASH SHA256=${EFZ_OPUS_SHA256})
  FetchContent_MakeAvailable(opus)
  FetchContent_Declare(minih264 URL "${EFZ_MINIH264_HEADER}"
                       URL_HASH SHA256=${EFZ_MINIH264_SHA256} DOWNLOAD_NO_EXTRACT TRUE)
  FetchContent_MakeAvailable(minih264)
  # (The header is downloaded under the name it had: given back its own.)
  file(GLOB EFZ_MINIH264_FILE ${minih264_SOURCE_DIR}/*.h)
  configure_file(${EFZ_MINIH264_FILE} ${CMAKE_BINARY_DIR}/minih264/minih264e.h COPYONLY)
  add_library(efz_minih264 STATIC ${CMAKE_SOURCE_DIR}/port/minih264.c)
  target_include_directories(efz_minih264 PUBLIC ${CMAKE_BINARY_DIR}/minih264)
endif()

# sin, cos and atan2 from this CPU's x87 instead of their emulation (port/x87.cpp): the
# original's results on this machine exactly, but no longer the same on every machine.
# For the replay test on x86; GCC or Clang.
# The custom music's decoders (port/revival/music.cpp, EfzRevival's BGMFolder): dr_mp3,
# dr_flac and stb_vorbis, each one file.
set(EFZ_DRLIBS_MP3_COMMIT aec2dd20667f54acfdb66031217df6d240f56c52)  # dr_mp3 0.7.4
set(EFZ_DRMP3_SHA256 f5c8020eeebb79877184432efdd2651f24869f5bb8f379d45450fd0aed1ee915)
set(EFZ_DRMP3_HEADER
    "https://raw.githubusercontent.com/mackron/dr_libs/${EFZ_DRLIBS_MP3_COMMIT}/dr_mp3.h"
    CACHE STRING "dr_mp3.h (URL or path)")
set(EFZ_DRLIBS_FLAC_COMMIT 806ee9ada8ca9827b22f76827f739c290f37ba48) # dr_flac 0.13.4
set(EFZ_DRFLAC_SHA256 b8078eeb5d523502eb7964508cd7ec8450bc79d383bec90aa17fd9e2fefd9c24)
set(EFZ_DRFLAC_HEADER
    "https://raw.githubusercontent.com/mackron/dr_libs/${EFZ_DRLIBS_FLAC_COMMIT}/dr_flac.h"
    CACHE STRING "dr_flac.h (URL or path)")
set(EFZ_STB_COMMIT 033efa1bcb750136ac98e997d53833b758e0089b)         # stb_vorbis 1.25
set(EFZ_STBVORBIS_SHA256 97a8febc738e6a29fafc8d8bc557c7f17ad3db7ba6544485f59395cc6008b764)
set(EFZ_STBVORBIS_SOURCE
    "https://raw.githubusercontent.com/nothings/stb/${EFZ_STB_COMMIT}/stb_vorbis.c"
    CACHE STRING "stb_vorbis.c (URL or path)")
if(EFZ_GAME)
  include(FetchContent)
  foreach(dec drmp3 drflac stbvorbis)
    if(dec STREQUAL "drmp3")
      set(url ${EFZ_DRMP3_HEADER})
      set(hash ${EFZ_DRMP3_SHA256})
      set(name dr_mp3.h)
    elseif(dec STREQUAL "drflac")
      set(url ${EFZ_DRFLAC_HEADER})
      set(hash ${EFZ_DRFLAC_SHA256})
      set(name dr_flac.h)
    else()
      set(url ${EFZ_STBVORBIS_SOURCE})
      set(hash ${EFZ_STBVORBIS_SHA256})
      set(name stb_vorbis.c)
    endif()
    FetchContent_Declare(${dec} URL "${url}" URL_HASH SHA256=${hash} DOWNLOAD_NO_EXTRACT TRUE)
    FetchContent_MakeAvailable(${dec})
    file(GLOB file ${${dec}_SOURCE_DIR}/*)
    configure_file(${file} ${CMAKE_BINARY_DIR}/decoders/${name} COPYONLY)
  endforeach()
  add_library(efz_decoders STATIC ${CMAKE_SOURCE_DIR}/port/revival/decoders.c)
  target_include_directories(efz_decoders PUBLIC ${CMAKE_BINARY_DIR}/decoders)
endif()

option(EFZ_HOST_X87 "Take sin, cos and atan2 from this CPU's x87" OFF)

# Line coverage (gcov) of the game, for `tools/compat.py coverage`: what the
# compatibility test's cases run. GCC or Clang.
option(EFZ_COVERAGE "Instrument the game for gcov" OFF)

# The game's own sources, less the four the platform layer replaces; the platform
# layer's parts every build shares; and SDL3's, with the game's log, crash reports and
# fight records (docs/logging.md).
file(GLOB EFZ_GAME_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.cpp)
foreach(f main graphics input sound)
  list(REMOVE_ITEM EFZ_GAME_SOURCES ${CMAKE_SOURCE_DIR}/src/${f}.cpp)
endforeach()
set(EFZ_PORT_SOURCES)
foreach(f arena graphics layout win32 x87)
  list(APPEND EFZ_PORT_SOURCES ${CMAKE_SOURCE_DIR}/port/${f}.cpp)
endforeach()
# Trained agents: their view of a fight, their network and their routes (port/agent/,
# docs/agents.md), in the game and the training library alike.
set(EFZ_AGENT_SOURCES)
foreach(f observe policy routes mix)
  list(APPEND EFZ_AGENT_SOURCES ${CMAKE_SOURCE_DIR}/port/agent/${f}.cpp)
endforeach()
set(EFZ_SDL_SOURCES)
foreach(f main input sound video log crash record records mp4 tool options)
  list(APPEND EFZ_SDL_SOURCES ${CMAKE_SOURCE_DIR}/port/${f}.cpp)
endforeach()
# Netplay: EfzRevival 1.02h's, built in (port/netplay/, docs/netplay.md).
foreach(f net protocol session palettes titleitem netplay)
  list(APPEND EFZ_SDL_SOURCES ${CMAKE_SOURCE_DIR}/port/netplay/${f}.cpp)
endforeach()
foreach(f config keys music local practice replay tournament)
  list(APPEND EFZ_SDL_SOURCES ${CMAKE_SOURCE_DIR}/port/revival/${f}.cpp)
endforeach()
# Agents playing in the game: on character select and in netplay (docs/agents.md).
list(APPEND EFZ_SDL_SOURCES ${CMAKE_SOURCE_DIR}/port/agent/play.cpp
                            ${CMAKE_SOURCE_DIR}/port/agent/neutral.cpp
                            ${CMAKE_SOURCE_DIR}/port/agent/exchange.cpp)

# What every target compiling the game needs. The recovered code reads every structure
# through casts of other types, so the compiler may not assume the types keep apart;
# signed arithmetic wraps and char is signed, as with the original's compiler; and no
# multiply-add is fused, so that the floating point rounds where the original's did.
# EFZ_TRACE: the replay test's harness (src/trace.cpp), idle unless asked for.
function(efz_game_target target)
  target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/port ${CMAKE_SOURCE_DIR}/src)
  target_compile_definitions(${target} PRIVATE EFZ_NATIVE EFZ_TRACE)
  if(EFZ_HOST_X87)
    target_compile_definitions(${target} PRIVATE EFZ_HOST_X87)
  endif()
  if(EFZ_COVERAGE)
    target_compile_options(${target} PRIVATE --coverage)
  endif()
  if(MSVC)
    target_compile_options(${target} PRIVATE /utf-8 /bigobj /fp:precise /fp:contract- /W2 /wd4244
                                             /wd4305 /wd4309 /wd4146 /wd4200 /wd4838 /wd4996)
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
  else()
    target_compile_options(${target} PRIVATE -fno-strict-aliasing -fwrapv -fsigned-char
                                             -ffp-contract=off -fno-fast-math
                                             -Wno-conversion-null -Wno-narrowing
                                             $<$<CXX_COMPILER_ID:GNU>:-Wno-aggressive-loop-optimizations>)
  endif()
endfunction()

if(EFZ_GAME)
  # The game's code once, for two programs: the game (efz), and the replay tool
  # (efz-convert: records and replays converted, and fights made into videos, in a small
  # window of its own; port/tool.cpp).
  add_library(efz_game OBJECT ${EFZ_GAME_SOURCES} ${EFZ_PORT_SOURCES} ${EFZ_AGENT_SOURCES}
              ${EFZ_SDL_SOURCES})
  efz_game_target(efz_game)
  target_link_libraries(efz_game PRIVATE SDL3::SDL3 opus efz_minih264 efz_decoders)
  # The revision and configuration the log names (port/log.cpp), from git at each build.
  add_custom_target(efz-buildinfo
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_SOURCE_DIR} -DOUT=${CMAKE_BINARY_DIR}/efz_build.h
            -P ${CMAKE_SOURCE_DIR}/tools/buildinfo.cmake
    BYPRODUCTS ${CMAKE_BINARY_DIR}/efz_build.h
    VERBATIM)
  add_dependencies(efz_game efz-buildinfo)
  target_include_directories(efz_game PRIVATE ${CMAKE_BINARY_DIR})
  target_compile_definitions(efz_game PRIVATE EFZ_BUILD_CONFIG="$<CONFIG>")
  foreach(program efz efz-convert)
    if(program STREQUAL "efz")
      set(entry ${CMAKE_SOURCE_DIR}/port/sdlmain.cpp)
    else()
      set(entry ${CMAKE_SOURCE_DIR}/port/toolmain.cpp)
    endif()
    add_executable(${program} WIN32 MACOSX_BUNDLE ${entry} $<TARGET_OBJECTS:efz_game>)
    target_link_libraries(${program} PRIVATE SDL3::SDL3 opus efz_minih264 efz_decoders)
    if(EFZ_COVERAGE)
      target_link_options(${program} PRIVATE --coverage)
    endif()
    if(MINGW)
      target_link_options(${program} PRIVATE -static)
    endif()
    # The crash report's stack traces and minidumps (port/crash.cpp); netplay's sockets
    # and the host's network adapters.
    if(WIN32)
      target_link_libraries(${program} PRIVATE dbghelp ws2_32 iphlpapi)
    else()
      target_link_libraries(${program} PRIVATE ${CMAKE_DL_LIBS})
    endif()
  endforeach()
endif()

# The headless library: the game compiled once more, each game in an arena of its own
# (EFZ_MULTI_INSTANCE), with the headless platform in place of SDL3's. Built for speed:
# fully inlined, and on MSVC with link-time code generation.
if(EFZ_HEADLESS)
  set(EFZ_HEADLESS_SOURCES
      ${CMAKE_SOURCE_DIR}/port/headless/platform.cpp
      ${CMAKE_SOURCE_DIR}/port/headless/env.cpp)
  add_library(efz_headless OBJECT ${EFZ_GAME_SOURCES} ${EFZ_PORT_SOURCES} ${EFZ_AGENT_SOURCES}
              ${EFZ_HEADLESS_SOURCES})
  efz_game_target(efz_headless)
  target_include_directories(efz_headless PRIVATE ${CMAKE_SOURCE_DIR}/port/headless)
  target_compile_definitions(efz_headless PRIVATE EFZ_MULTI_INSTANCE EFZ_ENV_BUILD)
  set_target_properties(efz_headless PROPERTIES POSITION_INDEPENDENT_CODE ON
                                                CXX_VISIBILITY_PRESET hidden
                                                VISIBILITY_INLINES_HIDDEN ON)
  # On Linux the arena's base pointers take the static TLS model (EFZ_THREAD_LOCAL,
  # port/guest.h), and only they.
  if(MSVC)
    target_compile_options(efz_headless PRIVATE $<$<NOT:$<CONFIG:Debug>>:/Ob2 /Oi /GL>)
  endif()

  # efz_env: the C API of port/headless/efz_env.h, for Python (python/efz_env) and
  # anything else. Its operator new is the arena's and stays its own: on Linux the
  # library binds its own symbols and exports only efz_env_*.
  add_library(efz_env SHARED $<TARGET_OBJECTS:efz_headless>)
  target_include_directories(efz_env INTERFACE ${CMAKE_SOURCE_DIR}/port/headless)
  find_package(Threads REQUIRED)
  target_link_libraries(efz_env PRIVATE Threads::Threads)
  if(MSVC)
    target_link_options(efz_env PRIVATE $<$<NOT:$<CONFIG:Debug>>:/LTCG>)
  elseif(APPLE)
    target_link_options(efz_env PRIVATE -Wl,-exported_symbol,_efz_env_*)
  else()
    file(WRITE ${CMAKE_BINARY_DIR}/efz_env.map "{ global: efz_env_*; local: *; };\n")
    target_link_options(efz_env PRIVATE -Wl,-Bsymbolic -Wl,--version-script=${CMAKE_BINARY_DIR}/efz_env.map)
  endif()
  if(MINGW)
    target_link_options(efz_env PRIVATE -static)
  endif()

  # efz-headless: the game on the headless platform, for tools/compat.py.
  add_executable(efz-headless ${CMAKE_SOURCE_DIR}/port/headless/runner.cpp $<TARGET_OBJECTS:efz_headless>)
  efz_game_target(efz-headless)
  target_compile_definitions(efz-headless PRIVATE EFZ_MULTI_INSTANCE EFZ_ENV_BUILD)
  target_link_libraries(efz-headless PRIVATE Threads::Threads)
  if(MSVC)
    target_link_options(efz-headless PRIVATE $<$<NOT:$<CONFIG:Debug>>:/LTCG>)
  endif()
  if(MINGW)
    target_link_options(efz-headless PRIVATE -static)
  endif()
  if(EFZ_COVERAGE)
    target_link_options(efz_env PRIVATE --coverage)
    target_link_options(efz-headless PRIVATE --coverage)
  endif()

  # tools/cpu_matrix.py. Keep the rules in a small, separately archivable
  # library so two revisions can play in the very same headless game.
  add_library(efz-cpu-rules SHARED port/agent/neutral.cpp port/headless/cpu_version.cpp)
  target_include_directories(efz-cpu-rules PRIVATE port src)
  target_compile_definitions(efz-cpu-rules PRIVATE EFZ_NATIVE)
  add_library(efz-cpu-matrix SHARED port/headless/cpu_matrix.cpp port/agent/exchange.cpp
              $<TARGET_OBJECTS:efz_headless>)
  efz_game_target(efz-cpu-matrix)
  target_include_directories(efz-cpu-matrix PRIVATE port/headless)
  target_compile_definitions(efz-cpu-matrix PRIVATE EFZ_MULTI_INSTANCE EFZ_ENV_BUILD)
  target_link_libraries(efz-cpu-matrix PRIVATE Threads::Threads)
  add_dependencies(efz-cpu-matrix efz-cpu-rules)
  set_target_properties(efz-cpu-rules efz-cpu-matrix PROPERTIES PREFIX ""
                        CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
  if(MSVC)
    target_link_options(efz-cpu-matrix PRIVATE $<$<NOT:$<CONFIG:Debug>>:/LTCG>)
  elseif(MINGW)
    target_link_options(efz-cpu-matrix PRIVATE -static)
    target_link_options(efz-cpu-rules PRIVATE -static)
  elseif(NOT APPLE)
    # As for efz_env, keep the game's arena allocator local.
    target_link_options(efz-cpu-matrix PRIVATE -Wl,-Bsymbolic)
  endif()
  if(EFZ_COVERAGE)
    target_link_options(efz-cpu-matrix PRIVATE --coverage)
  endif()

  # efz-bench: speed and determinism of efz_env.
  add_executable(efz-bench ${CMAKE_SOURCE_DIR}/port/headless/bench.cpp)
  target_link_libraries(efz-bench PRIVATE efz_env)
  if(MINGW)
    target_link_options(efz-bench PRIVATE -static)
  endif()
endif()

enable_testing()

# Offline CPU decisions without SDL or game assets.
add_executable(efz-neutral-test tests/neutral_test.cpp port/agent/neutral.cpp)
target_include_directories(efz-neutral-test PRIVATE port src)
target_compile_definitions(efz-neutral-test PRIVATE EFZ_NATIVE)
add_test(NAME neutral COMMAND efz-neutral-test)

# The floating point emulation must give the same bits everywhere (tests/x87_test.cpp).
add_executable(efz-x87-test tests/x87_test.cpp port/x87.cpp)
target_include_directories(efz-x87-test PRIVATE port)
target_compile_options(efz-x87-test PRIVATE
                       $<IF:$<CXX_COMPILER_ID:MSVC>,/fp:precise /fp:contract-,-ffp-contract=off>)
add_test(NAME x87 COMMAND efz-x87-test)

# Netplay's network layer and EfzRevival's rand (tests/netplay_test.cpp): zlib, protobuf's
# wire format, the random numbers both sides draw, a socket over the loopback. No game
# data and no peer.
add_executable(efz-netplay-test tests/netplay_test.cpp port/netplay/net.cpp port/x87.cpp)
target_include_directories(efz-netplay-test PRIVATE port)
target_compile_options(efz-netplay-test PRIVATE
                       $<IF:$<CXX_COMPILER_ID:MSVC>,/fp:precise /fp:contract-,-ffp-contract=off>)
if(WIN32)
  target_link_libraries(efz-netplay-test PRIVATE ws2_32 iphlpapi)
endif()
add_test(NAME netplay COMMAND efz-netplay-test)

# EfzRevival.ini's reading and the launcher's endpoints (tests/revival_test.cpp).
add_executable(efz-revival-test tests/revival_test.cpp port/revival/config.cpp
               port/netplay/net.cpp)
target_include_directories(efz-revival-test PRIVATE port)
if(WIN32)
  target_link_libraries(efz-revival-test PRIVATE ws2_32 iphlpapi)
endif()
add_test(NAME revival COMMAND efz-revival-test)

# A crash or a hang must leave a report (port/crash.cpp, docs/logging.md): the game
# crashes or hangs on purpose, which needs no game data.
if(EFZ_GAME)
  foreach(kind segv abort fatal hang)
    add_test(NAME crash-${kind}
             COMMAND ${CMAKE_COMMAND} -DEFZ=$<TARGET_FILE:efz> -DKIND=${kind}
                     -DDIR=${CMAKE_BINARY_DIR}/crash-test-${kind}
                     -P ${CMAKE_SOURCE_DIR}/tests/crash_test.cmake)
  endforeach()
endif()

# What the headless library relies on, checked without the game's data (labelled
# headless: ctest -L headless). The game itself is the compatibility suite's, which
# tools/compat.py runs in both the game and efz-headless.
if(EFZ_HEADLESS)
  add_executable(efz-headless-test tests/headless_test.cpp $<TARGET_OBJECTS:efz_headless>)
  efz_game_target(efz-headless-test)
  target_include_directories(efz-headless-test PRIVATE ${CMAKE_SOURCE_DIR}/port/headless)
  target_compile_definitions(efz-headless-test PRIVATE EFZ_MULTI_INSTANCE EFZ_ENV_BUILD)
  target_link_libraries(efz-headless-test PRIVATE Threads::Threads)
  if(MSVC)
    target_link_options(efz-headless-test PRIVATE $<$<NOT:$<CONFIG:Debug>>:/LTCG>)
  endif()
  if(MINGW)
    target_link_options(efz-headless-test PRIVATE -static)
  endif()
  if(EFZ_COVERAGE)
    target_link_options(efz-headless-test PRIVATE --coverage)
  endif()
  add_test(NAME headless COMMAND efz-headless-test)
  # The Python package against the library (skipped without numpy).
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    if(Python3_VERSION VERSION_GREATER_EQUAL 3.9)
      add_test(NAME cpu-matrix COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/cpu_matrix_test.py)
      set_tests_properties(cpu-matrix PROPERTIES LABELS headless
                           ENVIRONMENT "EFZ_MATRIX_BUILD=$<TARGET_FILE_DIR:efz-cpu-matrix>")
    endif()
    add_test(NAME headless-python
             COMMAND Python3::Interpreter -m unittest discover -s python/tests -t python -v
             WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(headless-python PROPERTIES LABELS headless
                         ENVIRONMENT "EFZ_ENV_LIBRARY=$<TARGET_FILE:efz_env>")
  endif()
  set_tests_properties(headless PROPERTIES LABELS headless)
endif()
