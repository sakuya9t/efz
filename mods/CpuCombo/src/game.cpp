// What the agent's code calls of the game's and of the native game's platform layer: the
// game's own CPlayer tests, called in efz.exe (src/efz.h declares them; the mod has no
// copy of the game's code), and opening a file by its UTF-8 path.
#include "efzgame.h"

#include <stdio.h>
#include <string>
#include <windows.h>

#include "efz402.h"
#include "platform.h"
#include "text.h"

namespace {

typedef int(__fastcall* Test)(CPlayer*, void*);

} // namespace

int CPlayer::IsGuarding()
{
    return ((Test)cpucombo::efz402::kIsGuarding)(this, nullptr);
}

int CPlayer::IsInHitstun()
{
    return ((Test)cpucombo::efz402::kIsInHitstun)(this, nullptr);
}

int CPlayer::IsDashing()
{
    return ((Test)cpucombo::efz402::kIsDashing)(this, nullptr);
}

namespace efz {

FILE* OpenPath(const char* path, const char* mode)
{
    return _wfopen(cpucombo::Wide(path).c_str(), cpucombo::Wide(mode).c_str());
}

} // namespace efz
