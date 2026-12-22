// A saved build of neutral.cpp can play a later build in the same match.
// Keep the module's C++ objects and their allocation inside that module.
#ifndef EFZ_CPU_VERSION_H
#define EFZ_CPU_VERSION_H

#include "agent/neutral.h"
#ifdef _WIN32
#define EFZ_MATRIX_EXPORT extern "C" __declspec(dllexport)
#else
#define EFZ_MATRIX_EXPORT extern "C" __attribute__((visibility("default")))
#endif

// Bump the entry point suffix for incompatible Exchange changes, including
// changes to the meaning of a field which don't change its size.
struct CpuVersion {
    unsigned exchangeSize;
    void* (*create)(int character, int opponent, int level, uint32_t seed);
    void (*destroy)(void*);
    void (*reset)(void*);
    uint8_t (*step)(void*, const efz::agent::Exchange*); // null in v2
};

// Preserve the v1 prefix for archived modules. The v2 entry point returns
// both the pad byte and a command without changing the match entry layout.
struct CpuVersionV2 : CpuVersion {
    uint8_t (*decide)(void*, const efz::agent::Exchange*, uint8_t* command);
};

#endif
