// efz.exe 4.02: the addresses the mod reads, calls and patches, and the bytes each patch
// site holds in the original.
//
// They come from the link map of the matching decompilation (the tags v1.0.0 and
// compat-reference build an efz.exe whose SHA-256 is the original's, 3a1616d6...6dd66481,
// docs/decomp.md); the objects' layouts come from src/efz.h, which a 32-bit build gives
// the original's offsets and sizes (CPlayer 0x3138, CGame 0x142f0, CScene3 0x598).
//
// EfzRevival 1.02h patches efz.exe too (revival/EfzRevival/EfzRevival.cpp, setup). The
// mod's own patches are at places Revival leaves alone (the CScene3 vtable, the call of
// CInput::GetInput in CPlayer::ReadInput, WinMain's wait for the next frame); the ones it
// writes only while it plans (World::Enter to Leave) go over whatever is there, Revival's
// jumps included, and put it back.
#ifndef CPUCOMBO_EFZ402_H
#define CPUCOMBO_EFZ402_H

#include <stdint.h>

namespace cpucombo {
namespace efz402 {

// --- Globals (src/main.cpp, src/scene3.cpp)
const uintptr_t kGame = 0x79010c;       // g_game: CGame*
const uintptr_t kScenes = 0x790110;     // g_scenes: CScene*[9]; 3 is the fight (CScene3)
const uintptr_t kFrameEvent = 0x790140; // g_frameEvent: the timer thread sets it each frame
const uintptr_t kScene = 0x790148;      // g_scene: BYTE, the scene running
const uintptr_t kFkeyHeld = 0x7b1290;   // g_fkeyHeld: int, part of the fight's state
// The frame timer thread's (FrameTimerThread), which it writes while the game runs:
const uintptr_t kFrameWait = 0x78f040;  // g_frameWait: BYTE
const uintptr_t kStartTime = 0x790100;  // g_startTime: DWORD

// --- The fight scene's vtable (??_7CScene3@@6B@): Draw, Update, HandleKeys.
const uintptr_t kScene3Vtable = 0x7895dc;
const uintptr_t kScene3Draw = 0x7642a0;       // CScene3::Draw
const uintptr_t kScene3Update = 0x763c20;     // CScene3::Update: a frame (3 ticks), drawn
const uintptr_t kScene3HandleKeys = 0x765660; // CScene3::HandleKeys: Esc, F4-F8

// --- Input
const uintptr_t kGetInput = 0x40cd00;      // BYTE CInput::GetInput(BYTE player)
const uintptr_t kReadInputCall = 0x411cff; // in CPlayer::ReadInput: call CInput::GetInput
const uint8_t kReadInputCallBytes[5] = {0xe8, 0xfc, 0xaf, 0xff, 0xff};

// --- WinMain's loop: WaitForSingleObject(g_frameEvent, INFINITE), its indirect call
// through the import table (EfzRevival replaces the 8 bytes before it, the scene's
// Update call, and leaves this one).
const uintptr_t kWaitCall = 0x401652;
const uint8_t kWaitCallBytes[6] = {0xff, 0x15, 0x24, 0x70, 0x78, 0x00};

// --- The CRT's rand (LIBCMT): its seed is _getptd()->_holdrand. EfzRevival replaces it
// with its own generator.
const uintptr_t kRand = 0x777d61;
const uintptr_t kGetPtd = 0x778d11; // __getptd
const int kHoldrand = 0x14;         // _tiddata::_holdrand

// --- Sound and music: thiscall, the callee pops its arguments (ret N).
const uintptr_t kSoundStop = 0x40de40;     // CSound::Stop(WORD id)              ret 4
const uintptr_t kSoundPlay = 0x40de80;     // CSound::Play(WORD id, int repeat)  ret 8
const uintptr_t kSoundSetVolume = 0x40e5d0; // CSound::SetVolume(WORD id, int)   ret 8
const uintptr_t kPlayMusic = 0x4068b0;     // CGame::PlayMusic(WORD id)          ret 4
const uintptr_t kStopMusic = 0x406a10;     // CGame::StopMusic()                 ret
const uintptr_t kFadeMusic = 0x406a70;     // CGame::FadeMusic(int, float)       ret 8

// --- EfzRevival's hook in CScene3::CheckHits (its hit boxes for the box display): the
// original's 7 bytes there, `movsx ecx, word ptr [eax+0x2cc]`.
const uintptr_t kCheckHitsRects = 0x7668e5;
const uint8_t kCheckHitsRectsBytes[7] = {0x0f, 0xbf, 0x88, 0xcc, 0x02, 0x00, 0x00};

// --- CPlayer's tests of its action (src/player.cpp), thiscall, no arguments.
const uintptr_t kIsGuarding = 0x410340;
const uintptr_t kIsInHitstun = 0x4103a0;
const uintptr_t kIsDashing = 0x410420;

// The size of each character's CPlayer (the original's `new`, src/efz.h SIZE), by
// character number (CPlayer::m_charId), as EfzRevival's save states copy them.
const int kCharacterSizes[25] = {
    0x3470, 0x3450, 0x3458, 0x3450, 0x3450, 0x3448, 0x34b0, 0x3448, 0x3458, 0x3458,
    0x3460, 0x3458, 0x3468, 0x3450, 0x3478, 0x3478, 0x3468, 0x3458, 0x3460, 0x3458,
    0x3478, 0x3458, 0x3460, 0x3488, 0x3460,
};

// CGame::m_gameMode's values the CPU plays in.
const int kArcade = 0, kArcadeScore = 2, kVsCpu = 3, kDemo = 6;

} // namespace efz402
} // namespace cpucombo

#endif
