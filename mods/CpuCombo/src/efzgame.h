// src/efz.h, the game's declarations, for the mod's sources, which include it first:
// with <windows.h>'s near and far taken out after it (empty macros left from 16-bit
// Windows), since the agent's code (port/agent) has members by those names.
#ifndef CPUCOMBO_EFZGAME_H
#define CPUCOMBO_EFZGAME_H

#include "efz.h"
#undef near
#undef far

#endif
