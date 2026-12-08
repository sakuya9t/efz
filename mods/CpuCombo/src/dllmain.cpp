// CpuCombo.dll: EfzModManager loads it (mods\CpuCombo\CpuCombo.dll, from its dinput.dll's
// DllMain) before efz.exe's WinMain runs. Under the loader's lock: the hooks are written
// and the settings read here, the agent files only when a fight needs them.
#include <windows.h>

#include "mod.h"

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved)
{
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(module);
        cpucombo::Install(module);
        break;
    case DLL_PROCESS_DETACH:
        // At the process's end (reserved non-null) the other threads are gone and the
        // game's objects may be: only the mod's own counts are logged.
        cpucombo::Uninstall();
        break;
    }
    return TRUE;
}
