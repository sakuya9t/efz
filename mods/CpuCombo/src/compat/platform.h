// What port/agent/policy.cpp takes from the native game's port/platform.h: opening a file
// by its UTF-8 path. The mod's include path puts this one first.
#ifndef CPUCOMBO_PLATFORM_H
#define CPUCOMBO_PLATFORM_H

#include <stdio.h>

namespace efz {

FILE* OpenPath(const char* path, const char* mode);

} // namespace efz

#endif
