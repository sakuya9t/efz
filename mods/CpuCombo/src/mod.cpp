// The game's CPU with combos, in efz.exe 4.02 (mod.h).
//
// As in the native game (port/agent/play.cpp, whose code this follows): a side the
// game's CPU plays in ARCADE (with score or not) or VS CPU plays its combos from an agent
// file of its character, the first by name in agents\cpu of the mod's folder, then of
// the game's (the native game's place for them). The CPU plays as it always does: its
// neutral, guard, recoil guards and okizeme are its own. While its opponent is in a hit
// reaction and not down, the side is the file's: its player, which has watched the
// fight all along, plays the combo, planned from its routes on copies of the fight
// (CPlayer::m_cpu off for those frames: the CPU's decisions stop and the side reads its
// controls, which the mod gives); once the opponent is out of it, or the round over, the
// CPU has the side back. Its level sets what the combos aim at: level 4 the most
// damaging option the planner finds at the hit, 3 the one nearest three quarters of
// that, 2 half, 1 a quarter.
//
// Three hooks, written when the DLL loads:
//   - CScene3's vtable: its Update, a frame of the fight. Before it, who has each CPU
//     side and the file's input for it.
//   - CPlayer::ReadInput's call of CInput::GetInput: a side the file has reads the
//     file's input; the planner's copies read the plan's.
//   - WinMain's wait for the next frame: the plans are worked on in the time left
//     (world.h has what the copies' frames may not touch).
// A network match has no CPU: nothing of this runs in one.
#include "efzgame.h"
#include "mod.h"

#include <math.h>
#include <stdint.h>
#include <string.h>
#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "agent/observe.h"
#include "agent/policy.h"
#include "agent/routes.h"
#include "efz402.h"
#include "fpu.h"
#include "log.h"
#include "patch.h"
#include "text.h"
#include "world.h"

#ifndef CPUCOMBO_VERSION
#define CPUCOMBO_VERSION "dev"
#endif

namespace cpucombo {

namespace {

namespace agent = efz::agent;
typedef std::chrono::steady_clock Clock;

// The steps after its hit at which a route begins (at most: a file's route_confirm or
// delay may be fewer), the frames' idle time for its plan meanwhile; how long a frame
// waits for a combo's first plan not done then (hardly: the stutter would be the
// person's), and for a later plan of the combo. As the native game's.
const int kCpuLead = 8;
const double kCpuPatience = 8, kPatienceAgain = 8;

Settings g_settings;
std::wstring g_modDir, g_gameDir;
ModWorld* g_world = nullptr;
bool g_failed = false; // an error: the mod stands aside for the rest of the run

typedef BYTE(__fastcall* UpdateFn)(CScene3*, void*);
typedef BYTE(__fastcall* GetInputFn)(CInput*, void*, BYTE);
UpdateFn g_update = nullptr;

struct CpuFile {
    std::string path, file, name, version;
    int character = -1;
    std::shared_ptr<agent::Policy> policy; // read when first played
    bool broken = false;                   // couldn't be read
};

std::vector<CpuFile> g_files;

// A side the game's CPU plays.
struct Side {
    bool cpu = false;       // its combos are a file's
    bool handed = false;    // the file has the side now (CPlayer::m_cpu off)
    bool cpuPlayed = false; // the CPU played the frame just run
    bool playing = false;   // this frame's input is the file's
    uint8_t input = 0;
    int level = 0;          // the CPU's level (1-4), and the share of the best it aims at
    float share = 1;
    int handoffs = 0;       // the times the CPU handed it the side, this fight
    std::string file, name;
    std::shared_ptr<agent::Policy> policy;
    std::unique_ptr<agent::Player> player;
    std::unique_ptr<agent::Planner> planner;
    // The combos, counted: the hit reactions it had its opponent in, and the HP the
    // opponent lost in them after the hit that began each (in Watch too).
    bool counting = false;  // the opponent is in one
    int hp0 = 0;
    int combos = 0;
    long dealt = 0;
    int most = 0;
};

Side g_cpu[2];
bool g_inFight = false; // the fight scene has run since another scene did
bool g_decided = false; // this fight's CPU sides set up

uint64_t Seed()
{
    static uint64_t n = 0;
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (uint64_t)t.QuadPart ^ (++n * 0x9e3779b97f4a7c15ull);
}

std::string CharacterLabel(int c)
{
    const char* name = agent::CharacterName(c);
    if (!name)
        return "any character";
    std::string s = name;
    s[0] = (char)toupper((unsigned char)s[0]);
    return s;
}

std::wstring Folder(const std::wstring& path)
{
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

std::wstring ModulePath(HMODULE module)
{
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        DWORD n = GetModuleFileNameW(module, &path[0], (DWORD)path.size());
        if (n == 0)
            return L"";
        if (n < path.size()) {
            path.resize(n);
            return path;
        }
        path.resize(path.size() * 2);
    }
}

// --- The files

void ScanCpu()
{
    std::vector<CpuFile> found;
    for (const std::wstring& base : {g_modDir, g_gameDir}) {
        std::wstring dir = base + L"\\agents\\cpu";
        std::vector<std::wstring> names;
        WIN32_FIND_DATAW data;
        HANDLE h = FindFirstFileW((dir + L"\\*.efzagent").c_str(), &data);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                    names.push_back(data.cFileName);
            } while (FindNextFileW(h, &data));
            FindClose(h);
        }
        std::sort(names.begin(), names.end());
        for (const std::wstring& name : names) {
            CpuFile e;
            e.path = Utf8(dir + L"\\" + name);
            e.file = Utf8(name);
            std::string error;
            if (!agent::Policy::Peek(e.path.c_str(), &e.name, &e.character, &e.version, &error)) {
                LogWarn("agent", "%s: %s", e.path.c_str(), error.c_str());
                continue;
            }
            bool seen = false;
            for (const CpuFile& f : found)
                seen = seen || f.character == e.character;
            if (!seen && e.character >= 0)
                found.push_back(std::move(e));
        }
    }
    for (CpuFile& e : found) { // (read already: kept)
        for (CpuFile& old : g_files) {
            if (old.path == e.path) {
                e.policy = std::move(old.policy);
                e.broken = old.broken;
            }
        }
    }
    g_files.swap(found);
}

CpuFile* CpuFileFor(int character)
{
    for (CpuFile& e : g_files) {
        if (e.character == character)
            return &e;
    }
    return nullptr;
}

bool CpuLoad(CpuFile& e)
{
    if (e.policy || e.broken)
        return e.policy != nullptr;
    auto p = std::make_shared<agent::Policy>();
    std::string error;
    if (!p->Load(e.path.c_str(), &error) || p->routes.Empty()) {
        LogWarn("agent", "%s: %s", e.path.c_str(),
                error.empty() ? "no routes: nothing to play the CPU's combos with" : error.c_str());
        e.broken = true;
        return false;
    }
    // The route as soon after the hit as the frames' time for a plan allows (a file made
    // for training begins it the step after: league_combos.py's route_confirm).
    if (p->routes.confirm <= 0 || p->routes.confirm < kCpuLead)
        p->routes.confirm = kCpuLead;
    e.policy = p;
    LogInfo("agent", "%s: \"%s\"%s, %s, the CPU's combos from %d routes (%s), planned %s, %d "
                     "tried, the route %d steps after its hit",
            e.path.c_str(), p->name.c_str(), p->version.empty() ? "" : (" " + p->version).c_str(),
            CharacterLabel(p->character).c_str(), (int)p->routes.list.size(),
            p->routes.source.c_str(),
            p->routes.replan ? "again at each new move's hit" : "at the first hit",
            p->routes.perStart, std::min(p->routes.confirm, p->delay));
    return true;
}

// --- The fight

// A fight begins (before its first tick: the players match setup made, which the fight
// scene takes as it enters): its CPU sides, with their characters' files.
void CpuSetUp(CPlayer* const players[2], CGame* game)
{
    for (Side& s : g_cpu)
        s = Side();
    int mode = game->m_gameMode;
    if (mode != efz402::kArcade && mode != efz402::kArcadeScore && mode != efz402::kVsCpu &&
        !(g_settings.demo && mode == efz402::kDemo))
        return;
    ScanCpu();
    for (int side = 0; side < 2; side++) {
        CPlayer* p = players[side];
        if (!p || !p->m_cpu)
            continue;
        const char* who = side ? "P2" : "P1";
        Side& s = g_cpu[side];
        int level = g_settings.level > 0 ? g_settings.level : (int)lround(p->m_cpuSkill);
        s.level = std::max(1, std::min(4, level));
        s.share = s.level / 4.0f;
        if (g_settings.watch) {
            s.cpu = true;
            LogInfo("agent", "%s, the CPU (%s, level %d): its own combos, counted (Watch)", who,
                    CharacterLabel(p->m_charId).c_str(), s.level);
            continue;
        }
        CpuFile* e = CpuFileFor(p->m_charId);
        if (!e) {
            LogInfo("agent", "%s, the CPU (%s): no file of its character in the agents folders' "
                             "cpu folder, its combos its own",
                    who, CharacterLabel(p->m_charId).c_str());
            continue;
        }
        if (!CpuLoad(*e))
            continue;
        s.file = e->file;
        s.name = e->name + (e->version.empty() ? "" : " " + e->version);
        s.policy = e->policy;
        s.player.reset(new agent::Player(s.policy.get(), Seed()));
        s.planner.reset(new agent::Planner(s.policy.get(), g_world, Seed()));
        s.planner->SetShare(s.share);
        s.planner->SetOwnLast(true);
        s.player->SetPlanner(s.planner.get(), side, kCpuPatience, kPatienceAgain);
        if (!s.player->Planning()) {
            LogWarn("agent", "%s: can't plan combos (it must decide every frame, see the game "
                             "late and see its own inputs)", e->path.c_str());
            s = Side();
            continue;
        }
        s.cpu = true;
        LogInfo("agent", "%s, the CPU (%s, level %d): its combos from %s, aimed at %d%% of the "
                         "most damaging found at each hit",
                who, CharacterLabel(p->m_charId).c_str(), s.level, e->file.c_str(),
                (int)lround(s.share * 100));
    }
}

// What a CPU side's combos did, for the log.
void LogCpu(int side)
{
    Side& s = g_cpu[side];
    if (!s.cpu)
        return;
    std::string who = std::string(side ? "P2" : "P1") + ", the CPU,";
    LogInfo("agent", "%s %s its side for its combos %d time(s) (level %d, %d%% of the most "
                     "damaging); its opponent's hit reactions: %d, HP lost in them after their "
                     "first hit %ld (%.0f each, at most %d)",
            who.c_str(), g_settings.watch ? "would have handed" : "handed", s.handoffs, s.level,
            (int)lround(s.share * 100), s.combos, s.dealt,
            s.combos ? (double)s.dealt / s.combos : 0.0, s.most);
    if (!s.player || !s.player->Planning())
        return;
    const agent::RouteStats& r = s.player->Stats();
    int asked = r.plans + r.dropped();
    if (!asked)
        return;
    LogInfo("agent", "%s's routes: %d plans asked (%d at a later move's hit of a combo): %d "
                     "made (%d of them not done when due and chosen from the options played "
                     "by then), a route chosen in %d; %d dropped (late %d, of them %d a "
                     "combo's first played by the chooser's route; the game elsewhere %d, the "
                     "combo over %d, not this opponent %d, the fight over %d); planning %.1f "
                     "ms a plan (at most %.1f), the game waited %.2f ms a plan (at most %.1f)",
            who.c_str(), asked, r.again, r.plans, r.settled, r.routes, r.dropped(), r.late,
            r.chooser, r.elsewhere, r.over, r.own, r.apart,
            r.planMs / std::max(1, asked - r.late - r.own), r.planMsMost, r.waitedMs / asked,
            r.waitedMsMost);
}

// The fight as player `side` sees it, whether its controls do anything (as training's:
// no intro, no KO waiting; and no pause) and where it faces; false before the fight
// scene has taken its players.
bool View(int side, float* view, bool* actionable, int* facing)
{
    CScene3* fight = Fight();
    CGame* game = Game();
    if (!fight || !game || fight->m_enter != 0 || !fight->m_players[0] || !fight->m_players[1])
        return false;
    agent::WriteView(view, fight, game, side, 0, 0);
    *actionable = game->m_intro == 0 && game->m_roundOver == 0 && fight->m_paused == 0;
    *facing = fight->m_players[side]->facing;
    return true;
}

// Forward and back as the screen's right and left (its own inverse).
uint8_t ToScreen(uint8_t bits, int facing)
{
    if (facing < 0)
        bits = (uint8_t)((bits & ~3) | (bits & 1) << 1 | (bits & 2) >> 1);
    return bits;
}

uint8_t FightInput(Side& s, int side)
{
    float view[agent::kObsDim];
    bool actionable = false;
    int facing = 1;
    bool seen = View(side, view, &actionable, &facing);
    return ToScreen(s.player->Step(view, seen && actionable), facing);
}

// A frame of a fight: whose the CPU side is, and the file's input for it.
void CpuFrame(int side, CScene3* fight, CGame* game)
{
    Side& s = g_cpu[side];
    CPlayer* p = fight->m_players[side];
    CPlayer* q = fight->m_players[1 - side];
    if (!p || !q)
        return;
    // What the CPU pressed on the frame just run goes in the player's history, as the
    // game read it (forward and back: ToScreen turns the screen's into those too).
    if (s.cpuPlayed && s.player)
        s.player->Played(ToScreen(agent::ControlsRead(p), p->facing));
    if (fight->m_paused == 0) {
        bool live = game->m_intro == 0 && game->m_roundOver == 0;
        bool down = q->pattern >= 0x60 && q->pattern <= 0x63; // wake-up, the knockdowns, lying
        bool want = live && q->IsInHitstun() && !down;
        if (want != s.counting) {
            if (want) {
                s.hp0 = q->m_hp;
            } else {
                int dealt = std::max(0, s.hp0 - std::max(0, q->m_hp));
                s.combos++;
                s.dealt += dealt;
                s.most = std::max(s.most, dealt);
            }
            s.counting = want;
        }
        if (want != s.handed) {
            if (s.player)
                p->m_cpu = want ? 0 : 1;
            s.handed = want;
            s.handoffs += want;
        }
    }
    if (!s.player) { // Watch: the CPU's
        s.cpuPlayed = false;
        return;
    }
    s.input = FightInput(s, side);
    s.playing = s.handed;
    s.cpuPlayed = !s.handed;
}

// The sides back to the CPU (an error, or the mod's end).
void GiveBack()
{
    CScene3* fight = Fight();
    for (int side = 0; side < 2; side++) {
        Side& s = g_cpu[side];
        if (s.planner)
            s.planner->Cancel();
        if (s.handed && fight && fight->m_enter == 0 && fight->m_players[side])
            fight->m_players[side]->m_cpu = 1;
        s.handed = s.playing = false;
    }
}

void FightOver()
{
    LogCpu(0);
    LogCpu(1);
    for (Side& s : g_cpu) {
        if (s.planner)
            s.planner->Cancel();
        s = Side();
    }
    if (g_settings.check && g_world->Checked())
        LogInfo("check", "%ld plan pieces worked so far, %ld bytes of efz.exe's data left "
                         "changed by them",
                g_world->Checked(), g_world->Leaks());
    g_inFight = false;
}

void Fail(const char* where, const char* what)
{
    LogWarn("mod", "%s: %s; the CPU plays on its own for the rest of the run", where, what);
    g_failed = true;
    if (g_world)
        g_world->Abort();
    GiveBack();
}

// Before a frame of the fight.
void BeforeFrame(CScene3* fight)
{
    CGame* game = Game();
    if (!game)
        return;
    if (!g_inFight) {
        g_inFight = true;
        g_decided = false;
        g_world->NewFight();
    }
    for (Side& s : g_cpu) {
        s.playing = false;
        s.input = 0;
    }
    CPlayer* players[2] = {*fight->m_player1Ref, *fight->m_player2Ref};
    if (!g_decided && players[0] && players[1]) {
        CpuSetUp(players, game);
        g_decided = true;
    }
    for (int side = 0; side < 2 && fight->m_enter == 0 && fight->m_players[side]; side++) {
        if (g_cpu[side].cpu)
            CpuFrame(side, fight, game);
    }
}

bool Busy()
{
    for (Side& s : g_cpu) {
        if (s.planner && s.planner->Busy())
            return true;
    }
    return false;
}

// Between frames: the plans worked on until the timer says the next frame is due (but
// for minPlanMs at least, and maxPlanMs at most). True if the frame's signal was taken.
bool Idle(HANDLE event)
{
    int scene = SceneId();
    if (g_inFight && scene != 3)
        FightOver();
    CScene3* fight = Fight();
    if (event != *(HANDLE*)efz402::kFrameEvent || scene != 3 || !fight || fight->m_enter != 0 ||
        !Busy())
        return false;
    Clock::time_point start = Clock::now();
    Clock::time_point least = start + std::chrono::milliseconds(g_settings.minPlanMs);
    Clock::time_point most = start + std::chrono::milliseconds(g_settings.maxPlanMs);
    bool signaled = false;
    while (Busy()) {
        Clock::time_point now = Clock::now();
        if (!signaled && WaitForSingleObject(event, 0) == WAIT_OBJECT_0)
            signaled = true;
        if ((signaled && now >= least) || now >= most)
            break;
        Clock::time_point until = std::min(now + std::chrono::milliseconds(2), signaled ? least : most);
        for (Side& s : g_cpu) {
            if (s.planner && s.planner->Busy())
                s.planner->Work(until);
        }
    }
    return signaled;
}

// --- The hooks

BYTE __fastcall UpdateHook(CScene3* fight, void*)
{
    if (!g_failed) {
        FpuKeep keep;
        try {
            BeforeFrame(fight);
        } catch (const std::exception& e) {
            Fail("a frame", e.what());
        } catch (...) {
            Fail("a frame", "an error");
        }
    }
    return g_update(fight, nullptr);
}

BYTE __fastcall GetInputHook(CInput* input, void*, BYTE player)
{
    if (g_world && g_world->Planning())
        return g_world->PlanInput(player);
    if (!g_failed && player < 2 && g_cpu[player].playing)
        return g_cpu[player].input;
    return ((GetInputFn)efz402::kGetInput)(input, nullptr, player);
}

DWORD WINAPI WaitHook(HANDLE event, DWORD ms)
{
    if (!g_failed) {
        FpuKeep keep;
        bool signaled = false;
        try {
            signaled = Idle(event);
        } catch (const std::exception& e) {
            Fail("planning", e.what());
        } catch (...) {
            Fail("planning", "an error");
        }
        if (signaled)
            return WAIT_OBJECT_0;
    }
    return WaitForSingleObject(event, ms);
}

void ReadSettings(const std::wstring& ini)
{
    const wchar_t* path = ini.c_str();
    g_settings.enabled = GetPrivateProfileIntW(L"CpuCombo", L"Enabled", 1, path) != 0;
    g_settings.level = std::max(0, std::min(4, (int)GetPrivateProfileIntW(L"CpuCombo", L"Level", 0, path)));
    g_settings.minPlanMs = std::max(0, std::min(16, (int)GetPrivateProfileIntW(L"CpuCombo", L"MinPlanMs", 2, path)));
    g_settings.maxPlanMs = std::max(g_settings.minPlanMs,
                                    std::min(32, (int)GetPrivateProfileIntW(L"CpuCombo", L"MaxPlanMs", 14, path)));
    g_settings.check = GetPrivateProfileIntW(L"Debug", L"Check", 0, path) != 0;
    g_settings.watch = GetPrivateProfileIntW(L"Debug", L"Watch", 0, path) != 0;
    g_settings.demo = GetPrivateProfileIntW(L"Debug", L"Demo", 0, path) != 0;
}

// efz.exe 4.02, as the mod expects it where it writes: the original's bytes.
bool Expected(std::string* what)
{
    using namespace efz402;
    const uintptr_t* vtable = (const uintptr_t*)kScene3Vtable;
    const uint8_t prologue[3] = {0x55, 0x8b, 0xec}; // push ebp; mov ebp, esp
    if (!Readable(kScene3Vtable, 12) || vtable[0] != kScene3Draw ||
        vtable[1] != kScene3Update || vtable[2] != kScene3HandleKeys)
        *what = "the fight scene's vtable";
    else if (!Holds(kReadInputCall, kReadInputCallBytes, sizeof(kReadInputCallBytes)))
        *what = "CPlayer::ReadInput's call of CInput::GetInput";
    else if (!Holds(kWaitCall, kWaitCallBytes, sizeof(kWaitCallBytes)))
        *what = "WinMain's wait for the next frame";
    else if (!Holds(kScene3Update, prologue, 3) || !Holds(kGetInput, prologue, 3) ||
             !Holds(kScene3Draw, prologue, 3) || !Holds(kScene3HandleKeys, prologue, 3))
        *what = "the fight scene's and the input's code";
    else
        return true;
    return false;
}

} // namespace

bool Install(HMODULE self)
{
    std::wstring dll = ModulePath(self);
    g_modDir = Folder(dll);
    g_gameDir = Folder(ModulePath(nullptr));
    OpenLog((g_modDir + L"\\CpuCombo.log").c_str());
    LogInfo("mod", "CpuCombo %s: the game's CPU plays its combos from agents\\cpu files (%s)",
            CPUCOMBO_VERSION, Utf8(dll).c_str());
    ReadSettings(g_modDir + L"\\CpuCombo.ini");
    if (!g_settings.enabled) {
        LogInfo("mod", "off (CpuCombo.ini: Enabled=0)");
        return false;
    }
    std::string what;
    if (!Expected(&what)) {
        LogWarn("mod", "not efz.exe 4.02 as the mod knows it (%s differs): nothing changed",
                what.c_str());
        return false;
    }
    static ModWorld world;
    g_world = &world;
    world.SetCheck(g_settings.check);
    try {
        ScanCpu();
    } catch (...) {
        g_files.clear();
    }
    LogInfo("mod", "%d character file(s) in %s\\agents\\cpu and %s\\agents\\cpu; level %s; "
                   "planning %d-%d ms a frame%s%s%s",
            (int)g_files.size(), Utf8(g_modDir).c_str(), Utf8(g_gameDir).c_str(),
            g_settings.level ? std::to_string(g_settings.level).c_str() : "the CPU's own",
            g_settings.minPlanMs, g_settings.maxPlanMs, g_settings.check ? "; Check" : "",
            g_settings.watch ? "; Watch: the CPU keeps its side" : "",
            g_settings.demo ? "; Demo" : "");
    // All three or none: a side handed over with no input hook would read the keyboard.
    void* old = nullptr;
    if (!Slot(efz402::kScene3Vtable + 4, (const void*)&UpdateHook, &old)) {
        LogWarn("mod", "efz.exe's code could not be written");
        return false;
    }
    g_update = (UpdateFn)old;
    if (!Redirect(efz402::kReadInputCall, 5, (const void*)&GetInputHook) ||
        !Redirect(efz402::kWaitCall, 6, (const void*)&WaitHook)) {
        Write(efz402::kReadInputCall, efz402::kReadInputCallBytes,
              sizeof(efz402::kReadInputCallBytes));
        Slot(efz402::kScene3Vtable + 4, old, nullptr);
        LogWarn("mod", "efz.exe's code could not be written: nothing changed");
        return false;
    }
    LogInfo("mod", "hooks in: CScene3::Update (vtable 0x%lx), CPlayer::ReadInput's input "
                   "(0x%lx), WinMain's frame wait (0x%lx)",
            (unsigned long)(efz402::kScene3Vtable + 4), (unsigned long)efz402::kReadInputCall,
            (unsigned long)efz402::kWaitCall);
    return true;
}

void Uninstall()
{
    if (g_inFight && !g_failed) {
        try {
            FightOver();
        } catch (...) {
        }
    }
    LogInfo("mod", "the game ends");
    CloseLog();
}

} // namespace cpucombo
