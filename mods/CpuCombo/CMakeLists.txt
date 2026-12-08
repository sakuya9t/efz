# CpuCombo.dll, an EfzModManager mod for efz.exe 4.02: the game's CPU plays its combos
# from agent files (README.md). Built on its own, from this folder:
#   cmake --preset vs2022-x86 && cmake --build --preset vs2022-x86 --config Release
#   scripts/build.sh            (Linux: MinGW-w64 in the efz-native docker image)
# It compiles the native game's agent code (../../port/agent) against the game's
# declarations (../../src/efz.h), which a 32-bit build lays out as efz.exe does.
cmake_minimum_required(VERSION 3.24)
project(CpuCombo VERSION 1.0.0 LANGUAGES CXX RC)

if(NOT WIN32)
    message(FATAL_ERROR
        "CpuCombo is a Windows DLL: build it with Visual Studio (x86) or MinGW-w64 i686 "
        "(cmake --preset mingw-x86, or scripts/build.sh).")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR
        "efz.exe is a 32-bit process, so CpuCombo must be built for x86 (Win32): configure "
        "with `-A Win32` or use the vs2022-x86 / vs2019-x86 / mingw-x86 presets.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(EFZ_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/version.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
    @ONLY)

add_library(CpuCombo SHARED
    src/dllmain.cpp
    src/game.cpp
    src/log.cpp
    src/mod.cpp
    src/patch.cpp
    src/world.cpp
    "${EFZ_ROOT}/port/agent/observe.cpp"
    "${EFZ_ROOT}/port/agent/policy.cpp"
    "${EFZ_ROOT}/port/agent/routes.cpp"
    "${EFZ_ROOT}/port/agent/mix.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/version.rc")

# src/compat first: its platform.h is the one port/agent/policy.cpp gets.
target_include_directories(CpuCombo PRIVATE
    src/compat
    src
    "${EFZ_ROOT}/port"
    "${EFZ_ROOT}/src")
target_compile_definitions(CpuCombo PRIVATE
    CPUCOMBO_VERSION="${PROJECT_VERSION}"
    UNICODE
    _UNICODE
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS)
set_target_properties(CpuCombo PROPERTIES
    OUTPUT_NAME CpuCombo
    PREFIX ""
    SUFFIX ".dll")

if(MSVC)
    # The static CRT: no Visual C++ runtime to install. SSE2 for the network's
    # arithmetic (the game's own stays on the x87, untouched).
    set_property(TARGET CpuCombo PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
    target_compile_options(CpuCombo PRIVATE /W3 /utf-8 /arch:SSE2 /EHsc)
else()
    # Nothing but Windows' own DLLs at run time: libstdc++ and libgcc linked in.
    target_compile_options(CpuCombo PRIVATE -Wall -O2 -msse2 -mfpmath=sse)
    target_link_options(CpuCombo PRIVATE -static -static-libgcc -static-libstdc++
        -Wl,--enable-stdcall-fixup)
endif()
