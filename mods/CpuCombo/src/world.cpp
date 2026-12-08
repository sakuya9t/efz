#include "efzgame.h"
#include "world.h"

#include <string.h>
#include <windows.h>

#include "agent/observe.h"
#include "efz402.h"
#include "fpu.h"
#include "log.h"

namespace cpucombo {

namespace {

// The copies' rand: the CRT's own formula, on a seed the snapshots carry.
uint32_t g_planRand = 1;

// The CRT's seed (_getptd()->_holdrand): what the game's rand draws from next, when it is
// the CRT's (not EfzRevival's).
uint32_t GameSeed()
{
    typedef char*(__cdecl * GetPtd)();
    char* ptd = ((GetPtd)efz402::kGetPtd)();
    return ptd ? *(uint32_t*)(ptd + efz402::kHoldrand) : 1;
}

// A thiscall method of the game's with no arguments: ecx the object (fastcall's first
// argument; its second, edx, is unused).
BYTE CallUpdate(CScene3* fight)
{
    typedef BYTE(__fastcall * Fn)(CScene3*, void*);
    return ((Fn)efz402::kScene3Update)(fight, nullptr);
}

CPlayer* P(int p)
{
    CScene3* fight = Fight();
    return fight ? fight->m_players[p] : nullptr;
}

} // namespace

extern "C" int __cdecl CpuComboPlanRand()
{
    g_planRand = g_planRand * 214013u + 2531011u;
    return (int)((g_planRand >> 16) & 0x7fff);
}

CGame* Game()
{
    return *(CGame**)efz402::kGame;
}

CScene3* Fight()
{
    return ((CScene3**)efz402::kScenes)[3];
}

int SceneId()
{
    return *(BYTE*)efz402::kScene;
}

ModWorld::ModWorld()
{
    using namespace efz402;
    swaps_.push_back(Swap::Return(kScene3Draw, 0));
    swaps_.push_back(Swap::Return(kScene3HandleKeys, 0));
    swaps_.push_back(Swap::Return(kSoundPlay, 8));
    swaps_.push_back(Swap::Return(kSoundStop, 4));
    swaps_.push_back(Swap::Return(kSoundSetVolume, 8));
    swaps_.push_back(Swap::Return(kPlayMusic, 4));
    swaps_.push_back(Swap::Return(kStopMusic, 0));
    swaps_.push_back(Swap::Return(kFadeMusic, 8));
    swaps_.push_back(Swap(kCheckHitsRects, std::vector<uint8_t>(
                                               kCheckHitsRectsBytes,
                                               kCheckHitsRectsBytes + sizeof(kCheckHitsRectsBytes))));
    swaps_.push_back(Swap::Jump(kRand, (const void*)&CpuComboPlanRand));
}

void ModWorld::SetCheck(bool on)
{
    checking_ = on;
    if (!on || dataEnd_)
        return;
    // efz.exe's .data section, with its .bss (the section's virtual size).
    char* base = (char*)GetModuleHandleW(nullptr);
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, section++) {
        if (memcmp(section->Name, ".data", 6) == 0) {
            dataStart_ = (uintptr_t)base + section->VirtualAddress;
            dataEnd_ = dataStart_ + section->Misc.VirtualSize;
        }
    }
    LogInfo("check", "efz.exe's data checked after each plan's work: 0x%lx-0x%lx",
            (unsigned long)dataStart_, (unsigned long)dataEnd_);
}

void ModWorld::Enter()
{
    cw_ = FpuControl();
    if (checking_ && dataEnd_)
        before_.assign((char*)dataStart_, (char*)dataEnd_);
    // The planner saves the real fight first thing and loads it back last thing, but
    // nothing would if an error broke out in between (Abort).
    rescue_.valid = false;
    if (Fight())
        Save(&rescue_);
    g_planRand = GameSeed();
    for (Swap& s : swaps_)
        s.On();
    planning_ = true;
}

void ModWorld::Abort()
{
    if (!planning_)
        return;
    if (Load(rescue_))
        LogWarn("mod", "planning stopped part way: the fight put back as it was");
    else
        LogWarn("mod", "planning stopped part way: the fight could not be put back");
    Leave();
}

void ModWorld::Leave()
{
    for (size_t i = swaps_.size(); i-- > 0;)
        swaps_[i].Off();
    planning_ = false;
    if (FpuControl() != cw_)
        SetFpuControl(cw_);
    if (!checking_ || !dataEnd_ || before_.size() != dataEnd_ - dataStart_)
        return;
    checked_++;
    const char* now = (const char*)dataStart_;
    int logged = 0;
    for (size_t i = 0; i < before_.size(); i++) {
        if (before_[i] == now[i])
            continue;
        // The frame timer thread's own, written meanwhile.
        uintptr_t at = dataStart_ + i;
        if (at == efz402::kFrameWait || (at >= efz402::kStartTime && at < efz402::kStartTime + 4))
            continue;
        leaks_++;
        if (leaks_ <= 20 && logged++ < 4)
            LogWarn("check", "efz.exe's 0x%lx changed by a plan's frames: 0x%02x -> 0x%02x",
                    (unsigned long)at, (unsigned char)before_[i],
                    (unsigned char)now[i]);
    }
}

void ModWorld::Regions(std::vector<efz::agent::Snapshot::Region>* out)
{
    // What EfzRevival's save states copy (GameState.cpp), less what drawing alone
    // changes (the screen's palette and back buffer: the copies don't draw) and its
    // own hit boxes (the copies don't keep them).
    out->clear();
    auto add = [&](void* at, size_t size) {
        efz::agent::Snapshot::Region r;
        r.at = (char*)at;
        r.size = size;
        r.offset = 0;
        out->push_back(r);
    };
    add((void*)efz402::kFkeyHeld, sizeof(int));
    CScene3* fight = Fight();
    CGame* game = Game();
    if (!fight || !game)
        return;
    add(fight, sizeof(CScene3));
    add(game, sizeof(CGame));
    for (int i = 0; i < 2; i++) {
        CPlayer* p = fight->m_players[i];
        if (p && p->m_charId >= 0 && p->m_charId < 25)
            add(p, efz402::kCharacterSizes[(int)p->m_charId]);
    }
    if (CAnimBg* bg = game->m_background) {
        // Four objects of 0x70 bytes for bg16, two for the others (bg10's second is
        // past its one, as EfzRevival copies it).
        if (bg->m_objects)
            add(bg->m_objects, bg->m_number == 16 ? 0x1c0 : 0xe0);
    }
}

void ModWorld::Save(efz::agent::Snapshot* s)
{
    Regions(&s->regions);
    size_t total = 0;
    for (efz::agent::Snapshot::Region& r : s->regions) {
        r.offset = total;
        total += r.size;
    }
    s->bytes.resize(total);
    for (const efz::agent::Snapshot::Region& r : s->regions)
        memcpy(s->bytes.data() + r.offset, r.at, r.size);
    s->rng = planning_ ? g_planRand : GameSeed();
    s->tag = fight_;
    s->valid = true;
}

bool ModWorld::Load(const efz::agent::Snapshot& s)
{
    if (!s.valid || s.tag != fight_)
        return false;
    Regions(&check_);
    if (check_.size() != s.regions.size())
        return false;
    for (size_t i = 0; i < check_.size(); i++) {
        if (check_[i].at != s.regions[i].at || check_[i].size != s.regions[i].size)
            return false;
    }
    for (const efz::agent::Snapshot::Region& r : s.regions)
        memcpy(r.at, s.bytes.data() + r.offset, r.size);
    // The game's own generator is never drawn from on the copies: only theirs is set.
    g_planRand = s.rng;
    return true;
}

bool ModWorld::Step(const uint8_t input[2])
{
    CScene3* fight = Fight();
    CGame* game = Game();
    if (!planning_ || !fight || !game || SceneId() != 3)
        return false;
    input_[0] = input[0];
    input_[1] = input[1];
    // Not written to a replay (the game records in its REPLAY menu only; EfzRevival's
    // replaces the writing), and every frame's parity flipped as WinMain flips it.
    char mode = game->m_replayMode;
    game->m_replayMode = 0;
    game->m_oddFrame = !game->m_oddFrame;
    BYTE next = CallUpdate(fight);
    game->m_replayMode = mode;
    return next == 3 && fight->m_enter == 0;
}

void ModWorld::View(int side, float* out)
{
    efz::agent::WriteView(out, Fight(), Game(), side, 0, 0);
}

int ModWorld::Facing(int p)
{
    return P(p)->facing;
}

int ModWorld::Hp(int p)
{
    return P(p)->m_hp > 0 ? P(p)->m_hp : 0;
}

int ModWorld::ComboHits(int p)
{
    return P(p)->m_comboHits;
}

uint8_t ModWorld::Read(int p)
{
    return efz::agent::ControlsRead(P(p));
}

bool ModWorld::Over()
{
    CGame* game = Game();
    CScene3* fight = Fight();
    return !game || !fight || game->m_roundOver != 0 || fight->m_leave == 2;
}

} // namespace cpucombo
