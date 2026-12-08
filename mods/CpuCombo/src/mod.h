// The mod: the game's CPU plays its combos from an agent file of its character, as the
// native game's OPTIONS CPU COMBO makes it (port/agent/play.cpp, "The game's CPU with
// combos"), in efz.exe 4.02 with or without EfzRevival.
#ifndef CPUCOMBO_MOD_H
#define CPUCOMBO_MOD_H

#include <windows.h>

namespace cpucombo {

// CpuCombo.ini, beside the DLL.
struct Settings {
    bool enabled = true;
    int level = 0;       // the share of the best combo aimed at: 0 the CPU's own level, 1-4
    int minPlanMs = 2;   // a frame's planning between frames: at least, when the game has
    int maxPlanMs = 14;  // no time to spare, and at most
    bool check = false;  // [Debug] Check: what a plan's frames left changed in efz.exe's data
    bool watch = false;  // [Debug] Watch: the CPU keeps its side; its combos only counted
    bool demo = false;   // [Debug] Demo: the title's demo fights too (CPU against CPU)
};

// From DllMain: the settings read, efz.exe checked and the hooks written; false if
// nothing was (turned off, or not efz.exe 4.02).
bool Install(HMODULE self);
// The process ends: the fight's counts to the log.
void Uninstall();

} // namespace cpucombo

#endif
