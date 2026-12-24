// The training library (efz_env.h): batches of headless games stepped on a pool of
// threads.
//
// Each environment is a game in an arena of its own (port/guest.h). A thread runs an
// environment by binding its arena; nothing else in a game is shared, so any thread can
// run any environment, one at a time. A match starts from a saved copy of the game just
// after its intro: the first time a match (characters, stage, palettes, CPU sides) is
// asked for, a game is set up for it as the menus would and played through scene 2
// (the loading) and the intro, and its arena saved (Snapshot); after that, starting
// that match is copying the bytes back (LoadArena). A batch keeps the last cache_size
// of these. With first_intro the copy is saved at the fight scene's start instead, and
// the match plays its intro from there.
//
// Nothing here allocates while an arena is bound, except through Unbound: operator new
// takes from the bound arena (arena.cpp), which must hold the game alone.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
// Before efz.h, whose x87.h makes sin, cos and atan2 macros: agent/policy.h and
// agent/routes.h need these, and the <cmath> they bring does not compile after them.
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#define EFZ_PAUSE() _mm_pause()
#elif defined(__x86_64__) || defined(__i386__)
#define EFZ_PAUSE() __builtin_ia32_pause()
#elif defined(__aarch64__)
#define EFZ_PAUSE() __asm__ __volatile__("yield")
#else
#define EFZ_PAUSE() ((void)0)
#endif

#include "efz.h"
#include "efz_env.h"
#include "headless.h"
#include "agent/observe.h"
#include "agent/policy.h"
#include "agent/routes.h"
#include "agent/mix.h"
#include "platform.h"

using namespace efz;
using namespace efz::headless;

namespace {

// --- Observations: per environment, each player's view, self first (agent/observe.h,
// which the game's agents see too).

using agent::kObsDim;

// Characters drawn when a match's pool is 0: all but 22 (a second Nayuki) and 24 (the
// boss Mizuka, not on the select screen).
const uint32_t kDefaultCharPool = ((1u << EFZ_CHARACTERS) - 1) & ~(1u << 22) & ~(1u << 24);
const uint32_t kDefaultStagePool = (1u << EFZ_STAGES) - 1;

// --- Saved games.

// The bytes of an arena (guest.h): a whole game.
struct Snapshot {
    char* bytes = nullptr;
    size_t size = 0;

    Snapshot() = default;
    Snapshot(const Snapshot&) = delete;
    Snapshot& operator=(const Snapshot&) = delete;
    ~Snapshot() { free(bytes); }

    // The bound game. malloc, not new: it may be called with an arena bound.
    bool Save()
    {
        free(bytes);
        size = ArenaUsed();
        bytes = (char*)malloc(size);
        if (!bytes)
            return false;
        memcpy(bytes, g_arena, size);
        return true;
    }
    void Load() const { LoadArena(bytes, size); }
};

// While it lives, no arena is bound: operator new takes from the C library's heap.
struct Unbound {
    char* saved;
    Unbound() : saved(g_arena) { BindArena(nullptr); }
    ~Unbound() { BindArena(saved); }
};

// What a match is, as the key of the cache.
struct Match {
    int8_t chars[2];
    int8_t stage;
    int8_t palettes[2];
    uint8_t cpu[2];

    uint64_t Key() const
    {
        return (uint64_t)(uint8_t)chars[0] | (uint64_t)(uint8_t)chars[1] << 8 |
               (uint64_t)(uint8_t)stage << 16 | (uint64_t)(uint8_t)palettes[0] << 24 |
               (uint64_t)(uint8_t)palettes[1] << 32 | (uint64_t)cpu[0] << 40 |
               (uint64_t)cpu[1] << 48;
    }
};

struct CacheEntry {
    std::mutex lock;
    bool ready = false;
    bool failed = false;
    Snapshot snapshot;
};

// The matches ready to start, the least recently used dropped first.
class MatchCache {
public:
    void SetCapacity(size_t capacity) { m_capacity = capacity < 1 ? 1 : capacity; }

    std::shared_ptr<CacheEntry> Get(uint64_t key)
    {
        Unbound unbound;
        std::lock_guard<std::mutex> lock(m_lock);
        auto it = m_map.find(key);
        if (it != m_map.end()) {
            m_lru.splice(m_lru.begin(), m_lru, it->second.second);
            return it->second.first;
        }
        auto entry = std::make_shared<CacheEntry>();
        m_lru.push_front(key);
        m_map.emplace(key, std::make_pair(entry, m_lru.begin()));
        while (m_map.size() > m_capacity) {
            m_map.erase(m_lru.back());
            m_lru.pop_back();
        }
        return entry;
    }

    void Clear()
    {
        std::lock_guard<std::mutex> lock(m_lock);
        m_map.clear();
        m_lru.clear();
    }

private:
    std::mutex m_lock;
    size_t m_capacity = 64;
    std::list<uint64_t> m_lru;
    std::unordered_map<uint64_t, std::pair<std::shared_ptr<CacheEntry>, std::list<uint64_t>::iterator>> m_map;
};

// --- The threads.

// A job: fn(0..n-1), run by the pool's workers and the thread that waits for it.
struct Job {
    std::function<void(int)> fn;
    int n = 0;
    std::atomic<int> next{0};
    int done = 0;   // under the pool's lock
    int active = 0; // workers inside it; under the pool's lock
    bool queued = false;
    bool running = false;
};

// One pool of threads for every batch of the process, so that batches stepped one after
// another (double-buffered, step_async) find its threads awake, and don't compete with
// threads of their own. Jobs are taken in the order they come. Each worker sets its
// stack window (guest.h) once; a thread waiting for a job helps with it and sets its
// own. The pool lives as long as the process: its threads are never joined, which on
// Windows a library mustn't do while it unloads.
class Pool {
public:
    static Pool& Get()
    {
        static Pool* pool = new Pool;
        return *pool;
    }

    // At least `threads` threads (the waiting one included) work on jobs.
    void Grow(int threads)
    {
        std::lock_guard<std::mutex> lock(m_lock);
        while ((int)m_workers + 1 < threads) {
            std::thread([this] { Work(); }).detach();
            m_workers++;
        }
    }

    void Launch(Job& job, int n, std::function<void(int)> fn)
    {
        std::lock_guard<std::mutex> lock(m_lock);
        job.fn = std::move(fn);
        job.n = n;
        job.next.store(0);
        job.done = 0;
        job.active = 0;
        job.running = true;
        job.queued = true;
        m_queue.push_back(&job);
        m_pending.store((int)m_queue.size(), std::memory_order_release);
        m_wake.notify_all();
    }

    void Wait(Job& job)
    {
        if (!job.running)
            return;
        int stackMark;
        SetStack(&stackMark);
        int did = RunItems(job);
        std::unique_lock<std::mutex> lock(m_lock);
        job.done += did;
        Dequeue(job);
        m_finished.wait(lock, [&] { return job.done == job.n && job.active == 0; });
        job.running = false;
        job.fn = nullptr;
    }

private:
    static int RunItems(Job& job)
    {
        int did = 0;
        for (;;) {
            int i = job.next.fetch_add(1);
            if (i >= job.n)
                return did;
            job.fn(i);
            did++;
        }
    }

    // Under the lock: the job has no items left to hand out.
    void Dequeue(Job& job)
    {
        if (!job.queued)
            return;
        job.queued = false;
        for (size_t k = 0; k < m_queue.size(); k++) {
            if (m_queue[k] == &job) {
                m_queue.erase(m_queue.begin() + k);
                break;
            }
        }
        m_pending.store((int)m_queue.size(), std::memory_order_release);
    }

    void Work()
    {
        int stackMark;
        SetStack(&stackMark);
        for (;;) {
            // A short spin first: steps come back to back while a program trains.
            for (int spin = 0; spin < 4000 && m_pending.load(std::memory_order_acquire) == 0; spin++)
                EFZ_PAUSE();
            std::unique_lock<std::mutex> lock(m_lock);
            m_wake.wait(lock, [&] { return !m_queue.empty(); });
            Job& job = *m_queue.front();
            job.active++;
            lock.unlock();
            int did = RunItems(job);
            lock.lock();
            job.done += did;
            Dequeue(job);
            if (--job.active == 0 && job.done == job.n)
                m_finished.notify_all();
        }
    }

    std::mutex m_lock;
    std::condition_variable m_wake, m_finished;
    std::vector<Job*> m_queue;
    std::atomic<int> m_pending{0};
    size_t m_workers = 0;
};

// --- The environments.

uint64_t SplitMix(uint64_t& state)
{
    uint64_t z = (state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

int DrawFromPool(uint32_t pool, uint64_t& rng)
{
    int count = 0;
    for (uint32_t p = pool; p; p &= p - 1)
        count++;
    int pick = (int)(SplitMix(rng) % (uint64_t)count);
    for (int i = 0; i < 32; i++) {
        if ((pool >> i & 1) && pick-- == 0)
            return i;
    }
    return 0;
}

// What a save state holds besides the arena: the environment's match so far.
struct Episode {
    Match match;
    int32_t frame;
    int32_t episode;
    int32_t prevHp[2];
    int8_t prevRounds[2];
    int8_t opening; // first_intro: the first round's intro is playing; frame stays 0
    float ret[2];
    uint64_t rng;
};

struct Slot {
    char* arena = nullptr;
    EfzMatch spec;
    Episode ep;
    bool started = false;
    bool broken = false;   // its game asked to close (a file it needs is missing)
    bool pending = false;  // its match ended: the next step starts the next (NEXT_STEP)
    bool finished = false; // its match ended: it waits for efz_env_reset (DISABLED)
    int recordPage = 0;    // efz_env_record: its next match is recorded to this slot
    int recordSlot = 0;
    bool recording = false; // the game is writing its match's replay
    std::string playNext;  // efz_env_play: its next match plays this replay back
    Match playMatch;       // the replay's characters, stage and palettes
    long playTrailer = 0;  // bytes at the replay's end that aren't the game's
    bool playing = false;  // the game is reading its match's replay
    bool inputTaken = false; // input[] holds the step's first frame's
    uint8_t input[2] = {0, 0}; // EfzInfo.input
    float damageScale[2] = {1, 1}; // efz_env_set_damage_scale: kept over its matches
    float recoilGuard[2] = {0, 0}; // efz_env_set_recoil_guard: the same
};

const uint32_t kStateMagic = 0x5a464545; // "EEFZ"

struct StateHeader {
    uint32_t magic;
    uint32_t version;
    uint64_t arenaSize;
    uint64_t base; // where the library is loaded (LibraryBase): what the state's pointers assume
    Episode ep;
};

// The game's objects in an arena hold the addresses of their C++ classes' tables, which
// are the library's: a state is only good where the library is loaded at the same address
// (in the process that saved it; in another only by chance, as address randomisation
// places it).
uint64_t LibraryBase()
{
    return (uint64_t)(uintptr_t)&efz_env_version;
}

} // namespace

struct EfzEnv {
    EfzEnvConfig cfg;
    std::string dataDir;
    int n = 0;
    std::vector<Slot> slots;
    // The buffers of efz_env_buffers.
    std::vector<float> obs, finalObs, reward;
    std::vector<uint8_t> terminated, truncated, actions;
    std::vector<EfzInfo> info;
    float* obsOut = nullptr;
    float* finalObsOut = nullptr;
    Snapshot init; // a game made as WinMain made it, before any match
    MatchCache cache;
    Job job; // its steps and resets, on the shared Pool
    std::atomic<uint64_t> ticks{0};
    std::mutex errorLock;
    std::string error;

    void SetError(const std::string& e)
    {
        Unbound unbound;
        std::lock_guard<std::mutex> lock(errorLock);
        error = e;
    }
};

namespace {

CScene3* Fight()
{
    return (CScene3*)Scene(3);
}

// The slot's advantages (damage scales, recoil guards) into its game, bound: the game's
// own (none) while a replay plays or is recorded, so that it stays the one EFZ plays.
void ApplyAdvantages(const Slot& s)
{
    bool faithful = s.playing || s.recording;
    for (int k = 0; k < 2; k++) {
        G()->damageTaken[k] = faithful ? 1.0f : s.damageScale[k];
        G()->recoilGuard[k] = faithful ? 0.0f : s.recoilGuard[k];
    }
}

// The controls do something: no intro, no KO waiting for the next round.
bool Actionable()
{
    CGame* game = Game();
    return SceneIndex() == 3 && game->m_intro == 0 && game->m_roundOver == 0 &&
           Fight()->m_enter == 0;
}

// How BuildMatch starts a match besides: recorded, or a replay played back.
struct Build {
    int recordPage = 0;          // 1-9, with recordSlot: as the replay menu's record item
    int recordSlot = 0;
    const char* play = nullptr;  // a replay file: as the replay menu's play item
    long trailer = 0;            // bytes at its end that aren't the game's
};

// Sets up the bound arena's game for `m` (a copy of env->init) and plays it through the
// loading and the intro (with first_intro: the loading and the fight scene's first frame,
// its fade-in, the intro just begun), as the menus would have started it: VS on the
// replay menu's footing (mode 5, no replay), which keeps records and replays unwritten.
// With a page and slot (1-9), as the replay menu's record item: the game writes the
// match's replay there from the loading on. With a replay file, as its play item: the
// loader reads the characters, stage and palettes from it (the same as m's), and the game
// its inputs.
bool BuildMatch(EfzEnv* env, const Match& m, const Build& how = Build(), unsigned seed = 1)
{
    env->init.Load();
    const EfzEnvConfig& cfg = env->cfg;
    CGame* game = Game();
    game->m_gameMode = 5;
    game->m_replayMode = 0;
    if (how.recordPage > 0) {
        game->m_replayMode = 2;
        game->m_replayPage = (char)(how.recordPage - 1);
        game->m_replaySlot = (char)(how.recordSlot - 1);
    } else if (how.play) {
        game->m_replayMode = 1;
        game->m_replayPage = 0;
        game->m_replaySlot = 0;
    }
    game->m_roundsToWin = (char)cfg.rounds_to_win;
    game->m_roundsSetting = (char)cfg.rounds_to_win;
    game->m_isCpu[0] = m.cpu[0];
    game->m_isCpu[1] = m.cpu[1];
    game->m_stage = m.stage;
    game->m_arcadeMatch = 1;
    game->m_beatenChars = 0;
    game->m_playedStages = 0;
    game->m_editColor[0] = 0;
    game->m_editColor[1] = 0;
    game->m_cpuLevel = (char)cfg.cpu_level;
    game->m_damageLevel = (char)cfg.damage_level;
    game->m_drawEveryFrame = 1;
    game->m_fullEffects = 1;
    if (!how.play) {
        CScene2* loader = (CScene2*)Scene(2);
        loader->CreateCharacter(loader->m_player1Ref, loader->m_player2Ref, 0, m.chars[0]);
        loader->CreateCharacter(loader->m_player2Ref, loader->m_player1Ref, 1, m.chars[1]);
        (*loader->m_player1Ref)->m_paletteIndex = m.palettes[0];
        (*loader->m_player2Ref)->m_paletteIndex = m.palettes[1];
    }
    G()->input[0] = G()->input[1] = 0;
    srand(seed);
    SceneIndex() = 2;
    SetReplayFile(how.play); // the loader opens it as replay slot 1-1's file
    bool opened = !how.play, ok = false;
    for (int frame = 0; frame < 2000; frame++) {
        RunFrame();
        if (!opened && game->m_replay.m_handle) {
            // What follows the game's part (EfzRevival's block) reads as the file's end.
            opened = true;
            SetReplayFile(nullptr);
            DWORD& left = game->m_replay.m_remaining;
            left = left > (DWORD)how.trailer ? left - (DWORD)how.trailer : 0;
        }
        if (QuitRequested() || (SceneIndex() != 2 && SceneIndex() != 3))
            break;
        // first_intro: the fight scene's first frame (CScene3::Update's m_enter, which
        // takes the players and fades in) is run, its intro just begun.
        bool fightStarted = SceneIndex() == 3 && Fight()->m_enter == 0;
        if (cfg.first_intro ? fightStarted : Actionable()) {
            ok = true;
            break;
        }
    }
    SetReplayFile(nullptr);
    if (ok && how.play) { // the replay the loader read is the one efz_env_play read
        CScene3* fight = (CScene3*)Scene(3);
        ok = game->m_replayMode == 1 && fight->m_players[0]->m_charId == m.chars[0] &&
             fight->m_players[1]->m_charId == m.chars[1];
    }
    return ok;
}

Match DrawMatch(const EfzMatch& spec, uint64_t& rng)
{
    Match m;
    for (int p = 0; p < 2; p++) {
        m.chars[p] = spec.chars[p];
        if (m.chars[p] < 0 || m.chars[p] >= EFZ_CHARACTERS) {
            uint32_t pool = spec.char_pool[p] & ((1u << EFZ_CHARACTERS) - 1);
            m.chars[p] = (int8_t)DrawFromPool(pool ? pool : kDefaultCharPool, rng);
        }
        m.cpu[p] = spec.cpu[p] ? 1 : 0;
    }
    m.stage = spec.stage;
    if (m.stage < 0 || m.stage >= EFZ_STAGES) {
        uint32_t pool = spec.stage_pool & kDefaultStagePool;
        m.stage = (int8_t)DrawFromPool(pool ? pool : kDefaultStagePool, rng);
    }
    m.palettes[0] = spec.palettes[0] >= 0 ? spec.palettes[0] : 0;
    m.palettes[1] = spec.palettes[1] >= 0 ? spec.palettes[1] : (m.chars[0] == m.chars[1]);
    return m;
}

bool LoadMatch(EfzEnv* env, Slot& s, const Match& m);

// Starts the replay efz_env_play gave the slot, in its (bound) arena: built from its
// start, the loader reading the replay.
bool StartPlayback(EfzEnv* env, Slot& s)
{
    std::string path;
    {
        Unbound unbound; // the slot's strings are the C library's
        path.swap(s.playNext);
    }
    Build how;
    how.play = path.c_str();
    how.trailer = s.playTrailer;
    bool ok = BuildMatch(env, s.playMatch, how);
    {
        Unbound unbound;
        std::string().swap(path);
    }
    if (!ok) {
        if (Game()->m_replayMode == 1) {
            Game()->m_replay.Close();
            Game()->m_replayMode = 0;
        }
        env->SetError("the replay could not be played back");
        s.broken = true;
        return false;
    }
    s.playing = true;
    return true;
}

// Starts the slot's next match in its (bound) arena.
bool StartMatch(EfzEnv* env, Slot& s)
{
    Match m;
    if (!s.playNext.empty()) {
        m = s.playMatch;
        if (!StartPlayback(env, s))
            return false;
    } else {
        m = DrawMatch(s.spec, s.ep.rng);
        int page = s.recordPage, slot = s.recordSlot;
        s.recordPage = s.recordSlot = 0;
        if (page > 0 && (m.cpu[0] || m.cpu[1])) {
            env->SetError("not recorded: a replay doesn't hold the CPU's decisions, so "
                          "both players must be the program's");
            page = 0;
        }
        if (page > 0) {
            // Recorded: built from its start with the game writing the replay, not copied.
            Build how;
            how.recordPage = page;
            how.recordSlot = slot;
            if (!BuildMatch(env, m, how, (unsigned)SplitMix(s.ep.rng))) {
                Game()->m_replay.Close();
                Game()->m_replayMode = 0;
                env->SetError("the recorded match could not be started");
                s.broken = true;
                return false;
            }
            s.recording = true;
        } else if (!LoadMatch(env, s, m)) {
            return false;
        }
    }
    s.ep.match = m;
    s.ep.frame = 0;
    s.ep.episode++;
    s.ep.prevHp[0] = s.ep.prevHp[1] = 9999;
    s.ep.prevRounds[0] = s.ep.prevRounds[1] = 0;
    s.ep.opening = !Actionable(); // first_intro
    s.ep.ret[0] = s.ep.ret[1] = 0;
    s.input[0] = s.input[1] = 0;
    s.started = true;
    s.broken = false;
    return true;
}

// Ends the slot's replay (its arena bound). One played back is closed. One recorded,
// after a match won, plays on as the game does after a match (the end fade) until it
// closes the replay; else it is closed now.
void EndReplay(Slot& s, bool playOut)
{
    if (s.playing) {
        s.playing = false;
        if (Game()->m_replayMode == 1) {
            Game()->m_replay.Close();
            Game()->m_replayMode = 0;
        }
    }
    if (!s.recording)
        return;
    s.recording = false;
    if (playOut) {
        G()->input[0] = G()->input[1] = 0;
        for (int frame = 0; frame < 2000 && SceneIndex() == 3 && Game()->m_replayMode == 2;
             frame++)
            RunFrame();
    }
    if (Game()->m_replayMode == 2) {
        Game()->m_replay.Close();
        Game()->m_replayMode = 0;
    }
}

// Starts match `m` in the slot's (bound) arena from its saved copy, made the first time
// it is asked for.
bool LoadMatch(EfzEnv* env, Slot& s, const Match& m)
{
    std::shared_ptr<CacheEntry> entry = env->cache.Get(m.Key());
    {
        std::lock_guard<std::mutex> lock(entry->lock);
        if (!entry->ready && !entry->failed) {
            if (BuildMatch(env, m) && entry->snapshot.Save())
                entry->ready = true;
            else
                entry->failed = true;
        }
    }
    if (!entry->ready) {
        char text[96];
        snprintf(text, sizeof(text), "the match %s vs %s on stage %d could not be started",
                 agent::CharacterName(m.chars[0]), agent::CharacterName(m.chars[1]), m.stage);
        env->SetError(text);
        s.broken = true;
        return false;
    }
    entry->snapshot.Load();
    {
        Unbound unbound;
        entry.reset();
    }
    // The CPU and the effects draw from rand: a seed of its own for each match.
    srand((unsigned)SplitMix(s.ep.rng));
    return true;
}

// Swaps forward and back for a player facing left (from controls relative to facing, or
// to them).
uint8_t Mirror(uint8_t bits, bool relative, int facing)
{
    if (relative && facing < 0)
        bits = (uint8_t)((bits & ~3) | (bits & 1) << 1 | (bits & 2) >> 1);
    return bits;
}

// The controls `p` played on the frame just run (the agent's view's, observe.h).
uint8_t ControlsRead(CPlayer* p)
{
    return agent::ControlsRead(p);
}

// One frame with the players' controls (relative to their facing, if so configured);
// adds to the rewards. Returns the match's winner once it is decided, else -1; -2 if
// the fight scene ended otherwise, -3 if the replay played back ran out.
int Frame(EfzEnv* env, Slot& s, const uint8_t* act, float* reward)
{
    const EfzEnvConfig& cfg = env->cfg;
    CScene3* fight = Fight();
    Globals* g = G();
    int facing[2];
    for (int p = 0; p < 2; p++) {
        facing[p] = fight->m_players[p]->facing;
        g->input[p] = Mirror(act ? act[p] : 0, cfg.relative_actions != 0, facing[p]);
    }
    RunFrame();
    env->ticks.fetch_add(fight->m_speed, std::memory_order_relaxed);
    if (!s.ep.opening)
        s.ep.frame++;
    if (SceneIndex() != 3)
        return -2;
    // The intro first_intro showed is over: the match's frame 0, where it would have
    // started without it.
    if (s.ep.opening && Actionable())
        s.ep.opening = 0;
    if (!s.inputTaken) {
        s.inputTaken = true;
        for (int p = 0; p < 2; p++)
            s.input[p] = Mirror(ControlsRead(fight->m_players[p]), cfg.relative_actions != 0,
                                facing[p]);
    }

    int taken[2];
    int8_t rounds[2];
    for (int p = 0; p < 2; p++) {
        CPlayer* player = fight->m_players[p];
        // HP only counts down to 0 (a KO's blow can take it below), and its refill for
        // the next round isn't damage.
        int hp = player->m_hp > 0 ? player->m_hp : 0;
        taken[p] = s.ep.prevHp[p] > hp ? s.ep.prevHp[p] - hp : 0;
        s.ep.prevHp[p] = hp;
        rounds[p] = (int8_t)(player->m_roundsWon - s.ep.prevRounds[p]);
        s.ep.prevRounds[p] = player->m_roundsWon;
    }
    int winner = fight->m_leave == 2 ? Game()->m_winner : -1;
    for (int p = 0; p < 2; p++) {
        float r = cfg.reward_damage * (float)(taken[1 - p] - taken[p]) / 9999.0f +
                  cfg.reward_round * (float)(rounds[p] - rounds[1 - p]);
        if (winner >= 0)
            r += winner == p ? cfg.reward_match : -cfg.reward_match;
        reward[p] += r;
        s.ep.ret[p] += r;
    }
    // The replay's end: the scene leaves the next frame (CScene3::HandleKeys).
    if (winner == -1 && s.playing && (Game()->m_replay.m_eof || fight->m_leave == 1))
        return -3;
    return winner;
}

void WriteObs(EfzEnv* env, const Slot& s, float* out)
{
    for (int v = 0; v < 2; v++)
        agent::WriteView(out + v * kObsDim, Fight(), Game(), v, s.ep.frame, env->cfg.max_frames);
}

void WriteInfo(const Slot& s, EfzInfo& info, int winner, bool ended)
{
    CScene3* fight = Fight();
    info.frame = s.ep.frame;
    info.episode = s.ep.episode;
    for (int p = 0; p < 2; p++) {
        CPlayer* player = fight->m_players[p];
        info.hp[p] = (int16_t)(player->m_hp < 0 ? 0 : player->m_hp);
        info.gauge[p] = player->m_gauge;
        info.rounds_won[p] = player->m_roundsWon;
        info.chars[p] = s.ep.match.chars[p];
        info.episode_return[p] = s.ep.ret[p];
    }
    info.round = Game()->m_round;
    info.winner = (int8_t)winner;
    info.stage = s.ep.match.stage;
    info.ended = ended;
    info.input[0] = s.input[0];
    info.input[1] = s.input[1];
    info.replay = s.playing;
    info.reserved = 0;
}

float* ObsOf(EfzEnv* env, float* base, int i)
{
    return base + (size_t)i * 2 * kObsDim;
}

// A reset of environment i, on the thread that binds it.
void ResetOne(EfzEnv* env, int i)
{
    Slot& s = env->slots[i];
    s.pending = s.finished = false;
    BindArena(s.arena);
    EndReplay(s, false); // a reset cuts a replay short
    env->reward[2 * i] = env->reward[2 * i + 1] = 0;
    env->terminated[i] = env->truncated[i] = 0;
    if (StartMatch(env, s)) {
        ApplyAdvantages(s);
        WriteObs(env, s, ObsOf(env, env->obsOut, i));
        WriteInfo(s, env->info[i], -1, false);
    } else {
        memset(ObsOf(env, env->obsOut, i), 0, 2 * kObsDim * sizeof(float));
        env->terminated[i] = 1;
    }
    BindArena(nullptr);
}

// A step of environment i, on the thread that binds it.
void StepOne(EfzEnv* env, int i)
{
    Slot& s = env->slots[i];
    const EfzEnvConfig& cfg = env->cfg;
    float* reward = &env->reward[2 * i];
    const uint8_t* act = &env->actions[2 * i];
    reward[0] = reward[1] = 0;
    if (s.finished) // DISABLED: as it ended, until efz_env_reset
        return;
    env->terminated[i] = env->truncated[i] = 0;
    if (!s.started || s.broken || s.pending) {
        ResetOne(env, i);
        return;
    }
    BindArena(s.arena);
    ApplyAdvantages(s);
    int winner = -1;
    s.inputTaken = false;
    for (int k = 0; k < cfg.frame_skip && winner == -1; k++)
        winner = Frame(env, s, act, reward);
    if (cfg.skip_noninteractive) {
        for (int guard = 0; winner == -1 && !Actionable() && guard < 4000; guard++)
            winner = Frame(env, s, nullptr, reward);
    }
    bool ranOut = winner == -3; // the replay played back ends here, the match unfinished
    if (ranOut)
        winner = -1;
    bool terminated = winner != -1;
    bool truncated = !terminated &&
                     (ranOut || (cfg.max_frames > 0 && s.ep.frame >= cfg.max_frames));
    if (winner == -2) { // the fight scene ended some other way: start over
        winner = -1;
        s.broken = true;
    }
    if (!terminated && !truncated) {
        WriteObs(env, s, ObsOf(env, env->obsOut, i));
        WriteInfo(s, env->info[i], -1, false);
        BindArena(nullptr);
        return;
    }
    env->terminated[i] = terminated;
    env->truncated[i] = truncated;
    if (!s.broken) {
        WriteObs(env, s, ObsOf(env, env->finalObsOut, i));
        WriteInfo(s, env->info[i], winner, true);
    } else {
        memset(ObsOf(env, env->finalObsOut, i), 0, 2 * kObsDim * sizeof(float));
    }
    EndReplay(s, terminated && !s.broken);
    if (cfg.autoreset != EFZ_AUTORESET_SAME_STEP) {
        // The step's observation is the match's last; the next match waits.
        memcpy(ObsOf(env, env->obsOut, i), ObsOf(env, env->finalObsOut, i),
               2 * kObsDim * sizeof(float));
        if (cfg.autoreset == EFZ_AUTORESET_NEXT_STEP)
            s.pending = true;
        else
            s.finished = true;
        BindArena(nullptr);
        return;
    }
    if (StartMatch(env, s)) {
        WriteObs(env, s, ObsOf(env, env->obsOut, i));
        if (!env->info[i].ended)
            WriteInfo(s, env->info[i], -1, false);
    }
    BindArena(nullptr);
}

void Finish(EfzEnv* env)
{
    if (env->job.running)
        Pool::Get().Wait(env->job);
}

} // namespace

// --- The C API.

extern "C" {

void efz_env_default_config(EfzEnvConfig* c)
{
    memset(c, 0, sizeof(*c));
    c->num_envs = 1;
    c->num_threads = 0;
    c->frame_skip = 1;
    c->max_frames = 0;
    c->rounds_to_win = 2;
    c->cpu_level = 2;
    c->damage_level = 2;
    c->skip_noninteractive = 1;
    c->relative_actions = 1;
    c->drawing = 0;
    c->cache_size = 64;
    c->reward_damage = 1.0f;
    c->reward_round = 0.0f;
    c->reward_match = 1.0f;
    c->seed = 0;
    c->autoreset = EFZ_AUTORESET_SAME_STEP;
}

int32_t efz_env_version(void)
{
    return EFZ_ENV_VERSION;
}

int32_t efz_env_obs_dim(void)
{
    return kObsDim;
}

const char* efz_env_obs_name(int32_t i)
{
    return agent::ObservationName(i);
}

const char* efz_env_character_name(int32_t c)
{
    return c >= 0 && c < EFZ_CHARACTERS ? agent::CharacterName(c) : nullptr;
}

EfzEnv* efz_env_create(const char* dataDir, const EfzEnvConfig* config, char* error,
                       size_t errorSize)
{
    auto fail = [&](const char* text) -> EfzEnv* {
        if (error && errorSize)
            snprintf(error, errorSize, "%s", text);
        return nullptr;
    };
    BindArena(nullptr);
    EfzEnvConfig cfg;
    efz_env_default_config(&cfg);
    if (config)
        cfg = *config;
    if (cfg.num_envs < 1)
        return fail("num_envs must be at least 1");
    if (cfg.num_threads <= 0)
        cfg.num_threads = (int)std::max(1u, std::thread::hardware_concurrency());
    cfg.num_threads = std::min(cfg.num_threads, cfg.num_envs);
    cfg.frame_skip = std::max(1, cfg.frame_skip);
    cfg.rounds_to_win = std::min(3, std::max(1, cfg.rounds_to_win));
    cfg.cpu_level = std::min(4, std::max(1, cfg.cpu_level));
    cfg.damage_level = std::min(3, std::max(1, cfg.damage_level));
    if (cfg.cache_size <= 0)
        cfg.cache_size = 64;
    if (cfg.autoreset < EFZ_AUTORESET_SAME_STEP || cfg.autoreset > EFZ_AUTORESET_DISABLED)
        return fail("autoreset must be EFZ_AUTORESET_SAME_STEP, _NEXT_STEP or _DISABLED");
    if (!dataDir || !*dataDir)
        return fail("no data_dir: the folder of an EFZ 4.02 install");
    std::string probe = std::string(dataDir) + "/system/effect/effect.dat";
    if (FILE* f = fopen(probe.c_str(), "rb"))
        fclose(f);
    else
        return fail("no game data in data_dir (expected system/effect/effect.dat there)");
    SetDataDir(dataDir, dataDir);
    SetMessages(false);

    std::unique_ptr<EfzEnv> env(new EfzEnv);
    env->cfg = cfg;
    env->dataDir = dataDir;
    env->n = cfg.num_envs;
    env->cache.SetCapacity((size_t)cfg.cache_size);
    size_t obsSize = (size_t)env->n * 2 * kObsDim;
    env->obs.assign(obsSize, 0.0f);
    env->finalObs.assign(obsSize, 0.0f);
    env->reward.assign((size_t)env->n * 2, 0.0f);
    env->terminated.assign(env->n, 0);
    env->truncated.assign(env->n, 0);
    env->actions.assign((size_t)env->n * 2, 0);
    env->info.assign(env->n, EfzInfo());
    env->obsOut = env->obs.data();
    env->finalObsOut = env->finalObs.data();
    env->slots.resize(env->n);

    // The first game, made as WinMain made it; every environment starts as a copy.
    {
        int stackMark;
        SetStack(&stackMark);
        char* arena = NewArena();
        BindArena(arena);
        CreateGame(cfg.drawing != 0, 0);
        srand(1);
        bool ok = !QuitRequested() && env->init.Save();
        BindArena(nullptr);
        FreeArena(arena);
        if (!ok)
            return fail("the game could not be set up from data_dir");
    }
    uint64_t seed = cfg.seed;
    for (int i = 0; i < env->n; i++) {
        Slot& s = env->slots[i];
        s.arena = NewArena();
        BindArena(s.arena);
        env->init.Load();
        BindArena(nullptr);
        memset(&s.spec, 0, sizeof(s.spec));
        s.spec.chars[0] = s.spec.chars[1] = -1;
        s.spec.stage = -1;
        s.spec.palettes[0] = s.spec.palettes[1] = -1;
        memset(&s.ep, 0, sizeof(s.ep));
        s.ep.rng = SplitMix(seed) ^ (uint64_t)i;
    }
    Pool::Get().Grow(cfg.num_threads);
    return env.release();
}

void efz_env_destroy(EfzEnv* env)
{
    if (!env)
        return;
    BindArena(nullptr);
    Finish(env);
    for (Slot& s : env->slots) {
        if (s.recording || s.playing) { // its replay ends where the match is
            BindArena(s.arena);
            EndReplay(s, false);
            BindArena(nullptr);
        }
        FreeArena(s.arena);
    }
    delete env;
}

int32_t efz_env_num_envs(const EfzEnv* env)
{
    return env ? env->n : 0;
}

void efz_env_buffers(EfzEnv* env, EfzBuffers* out)
{
    out->obs = env->obsOut;
    out->final_obs = env->finalObsOut;
    out->reward = env->reward.data();
    out->terminated = env->terminated.data();
    out->truncated = env->truncated.data();
    out->info = env->info.data();
}

void efz_env_set_obs_buffers(EfzEnv* env, float* obs, float* finalObs)
{
    Finish(env);
    env->obsOut = obs ? obs : env->obs.data();
    env->finalObsOut = finalObs ? finalObs : env->finalObs.data();
}

int efz_env_set_matches(EfzEnv* env, const EfzMatch* matches, int32_t count)
{
    if (!env || !matches || (count != 1 && count != env->n))
        return -1;
    Finish(env);
    for (int i = 0; i < env->n; i++)
        env->slots[i].spec = matches[count == 1 ? 0 : i];
    return 0;
}

int efz_env_reset(EfzEnv* env, const uint8_t* mask)
{
    if (!env)
        return -1;
    BindArena(nullptr);
    Finish(env);
    std::vector<int> which;
    for (int i = 0; i < env->n; i++) {
        if (!mask || mask[i])
            which.push_back(i);
    }
    Pool::Get().Launch(env->job, (int)which.size(), [env, &which](int k) { ResetOne(env, which[k]); });
    Pool::Get().Wait(env->job);
    return 0;
}

int efz_env_record(EfzEnv* env, int32_t index, int32_t page, int32_t slot)
{
    if (!env || index < 0 || index >= env->n)
        return -1;
    Finish(env);
    if (page < 1 || page > 9 || slot < 1 || slot > 9) {
        env->SetError("replay slots are page 1-9, slot 1-9");
        return -1;
    }
    Slot& s = env->slots[index];
    if (s.spec.cpu[0] || s.spec.cpu[1]) {
        env->SetError("a replay doesn't hold the CPU's decisions: both players must be the "
                      "program's (set_matches cpu=(False, False))");
        return -1;
    }
    s.recordPage = page;
    s.recordSlot = slot;
    return 0;
}

int efz_env_play(EfzEnv* env, int32_t index, const char* path)
{
    if (!env || index < 0 || index >= env->n || !path || !*path)
        return -1;
    Finish(env);
    Unbound unbound;
    std::vector<uint8_t> b;
    if (FILE* f = OpenPath(path, "rb")) {
        uint8_t buf[65536];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
            b.insert(b.end(), buf, buf + n);
        fclose(f);
    } else {
        env->SetError(std::string("cannot read ") + path);
        return -1;
    }
    auto word = [&](size_t at) { return (int)(int16_t)(b[at] | b[at + 1] << 8); };
    auto dword = [&](size_t at) {
        return (int32_t)(b[at] | b[at + 1] << 8 | b[at + 2] << 16 | (uint32_t)b[at + 3] << 24);
    };
    // The header CScene2 reads: P1, P2, [a version over 100,] stage, P1's palette, P2's.
    Match m;
    memset(&m, 0, sizeof(m));
    size_t at = 6;
    if (b.size() >= 12) {
        m.chars[0] = (int8_t)word(0);
        m.chars[1] = (int8_t)word(2);
        int stage = word(4);
        if (stage > 100) {
            stage = word(6);
            at = 8;
        }
        m.stage = (int8_t)stage;
        m.palettes[0] = (int8_t)word(at);
        m.palettes[1] = (int8_t)word(at + 2);
    }
    bool ok = b.size() >= 12 && word(0) >= 0 && word(0) < EFZ_CHARACTERS && word(2) >= 0 &&
              word(2) < EFZ_CHARACTERS && m.stage >= 0 && m.stage < EFZ_STAGES;
    if (!ok) {
        env->SetError(std::string("not a replay: ") + path);
        return -1;
    }
    // EfzRevival's block after the game's part ends with its offset and -1
    // (Game::readExtendedReplay): the game would read it as inputs.
    long game = (long)b.size();
    if (b.size() >= 28 && dword(b.size() - 4) == -1) {
        int32_t offset = dword(b.size() - 8);
        if (offset >= 12 && (size_t)offset + 16 <= b.size())
            game = offset;
    }
    game &= ~1L; // whole words
    Slot& s = env->slots[index];
    s.playNext = path;
    s.playMatch = m;
    s.playTrailer = (long)b.size() - game;
    return 0;
}

int efz_env_set_save_dir(EfzEnv* env, const char* dir)
{
    if (!env)
        return -1;
    Finish(env);
    SetDataDir(env->dataDir.c_str(), dir && *dir ? dir : env->dataDir.c_str());
    return 0;
}

int efz_env_set_gauges(EfzEnv* env, int32_t index, int32_t player, int32_t power, double rf,
                       int32_t blue)
{
    if (!env || index < 0 || index >= env->n || player < 0 || player > 1)
        return -1;
    Finish(env);
    Slot& s = env->slots[index];
    if (!s.started || s.broken)
        return -1;
    BindArena(s.arena);
    int ok = -1;
    if (SceneIndex() == 3) {
        CPlayer* p = Fight()->m_players[player];
        if (power >= 0)
            p->m_gauge = (short)std::min(power, 3000);
        if (rf >= 0)
            p->m_rfGauge = std::min(rf, 1000.0);
        if (blue >= 0)
            p->m_rfBlue = blue ? 1 : 0;
        WriteObs(env, s, ObsOf(env, env->obsOut, index));
        WriteInfo(s, env->info[index], -1, false);
        ok = 0;
    }
    BindArena(nullptr);
    return ok;
}

int efz_env_set_damage_scale(EfzEnv* env, int32_t index, int32_t player, float scale)
{
    if (!env || index < 0 || index >= env->n || player < 0 || player > 1 ||
        !(scale > 0 && scale <= 100))
        return -1;
    Finish(env);
    env->slots[index].damageScale[player] = scale; // written into the game each step
    return 0;
}

int efz_env_set_recoil_guard(EfzEnv* env, int32_t index, int32_t player, float chance)
{
    if (!env || index < 0 || index >= env->n || player < 0 || player > 1 ||
        !(chance >= 0 && chance <= 1))
        return -1;
    Finish(env);
    env->slots[index].recoilGuard[player] = chance;
    return 0;
}

int efz_env_set_cpu(EfzEnv* env, int32_t index, int32_t player, int32_t on)
{
    if (!env || index < 0 || index >= env->n || player < 0 || player > 1)
        return -1;
    Finish(env);
    Slot& s = env->slots[index];
    if (!s.started || s.broken || s.playing || s.recording)
        return -1;
    BindArena(s.arena);
    int ok = -1;
    if (SceneIndex() == 3) {
        Fight()->m_players[player]->m_cpu = on ? 1 : 0;
        WriteObs(env, s, ObsOf(env, env->obsOut, index));
        ok = 0;
    }
    BindArena(nullptr);
    return ok;
}

int efz_env_seed(EfzEnv* env, int32_t index, uint64_t seed)
{
    if (!env || index < 0 || index >= env->n)
        return -1;
    Finish(env);
    uint64_t state = seed;
    env->slots[index].ep.rng = SplitMix(state);
    return 0;
}

int efz_env_step_async(EfzEnv* env, const uint8_t* actions)
{
    if (!env)
        return -1;
    BindArena(nullptr);
    Finish(env);
    if (actions)
        memcpy(env->actions.data(), actions, env->actions.size());
    else
        memset(env->actions.data(), 0, env->actions.size());
    Pool::Get().Launch(env->job, env->n, [env](int i) { StepOne(env, i); });
    return 0;
}

int efz_env_step_wait(EfzEnv* env)
{
    if (!env)
        return -1;
    Finish(env);
    return 0;
}

int efz_env_step(EfzEnv* env, const uint8_t* actions)
{
    int r = efz_env_step_async(env, actions);
    if (r == 0)
        r = efz_env_step_wait(env);
    return r;
}

size_t efz_env_state_size(EfzEnv* env, int32_t index)
{
    if (!env || index < 0 || index >= env->n)
        return 0;
    Finish(env);
    BindArena(env->slots[index].arena);
    size_t size = sizeof(StateHeader) + ArenaUsed();
    BindArena(nullptr);
    return size;
}

size_t efz_env_save_state(EfzEnv* env, int32_t index, void* out, size_t size)
{
    size_t need = efz_env_state_size(env, index);
    if (!need || !out || size < need)
        return 0;
    Slot& s = env->slots[index];
    StateHeader h;
    memset(&h, 0, sizeof(h));
    h.magic = kStateMagic;
    h.version = EFZ_ENV_VERSION;
    h.arenaSize = need - sizeof(StateHeader);
    h.base = LibraryBase();
    h.ep = s.ep;
    memcpy(out, &h, sizeof(h));
    memcpy((char*)out + sizeof(h), s.arena, (size_t)h.arenaSize);
    return need;
}

int efz_env_load_state(EfzEnv* env, int32_t index, const void* state, size_t size)
{
    if (!env || index < 0 || index >= env->n || !state || size < sizeof(StateHeader))
        return -1;
    StateHeader h;
    memcpy(&h, state, sizeof(h));
    if (h.magic != kStateMagic || h.version != EFZ_ENV_VERSION ||
        h.arenaSize + sizeof(StateHeader) != size) {
        env->SetError("not a save state of this library");
        return -1;
    }
    if (h.base != LibraryBase()) {
        env->SetError("the state was saved where the library was loaded at another address "
                      "(another process): its objects' pointers would be wrong here");
        return -1;
    }
    Finish(env);
    int stackMark;
    SetStack(&stackMark);
    Slot& s = env->slots[index];
    BindArena(s.arena);
    EndReplay(s, false);
    LoadArena((const char*)state + sizeof(h), (uintptr_t)h.arenaSize);
    // Saved while recording or playing a replay back: a loaded game neither writes one
    // nor reads one (the file is the saving environment's), its players play on.
    if (Game()->m_replayMode == 1 || Game()->m_replayMode == 2) {
        Game()->m_replay.m_handle = NULL;
        Game()->m_replayMode = 0;
    }
    s.ep = h.ep;
    s.started = true;
    s.broken = false;
    s.pending = s.finished = false;
    env->reward[2 * index] = env->reward[2 * index + 1] = 0;
    env->terminated[index] = env->truncated[index] = 0;
    WriteObs(env, s, ObsOf(env, env->obsOut, index));
    WriteInfo(s, env->info[index], -1, false);
    BindArena(nullptr);
    return 0;
}

int efz_env_render(EfzEnv* env, int32_t index, uint8_t* rgb)
{
    if (!env || index < 0 || index >= env->n || !rgb || !env->cfg.drawing)
        return 0;
    BindArena(nullptr);
    Finish(env);
    std::vector<uint8_t> frame((size_t)640 * 480 * 3);
    BindArena(env->slots[index].arena);
    int w = 0, h = 0;
    bool ok = FrameRGB(frame.data(), &w, &h);
    BindArena(nullptr);
    if (!ok || w != EFZ_FRAME_WIDTH || h != EFZ_FRAME_HEIGHT)
        return 0;
    memcpy(rgb, frame.data(), (size_t)w * h * 3);
    return 1;
}

void efz_env_sound_log(int32_t on)
{
    SetSoundLog(on != 0);
}

int32_t efz_env_sound_events(EfzEnv* env, int32_t index, EfzSoundEvent* out, int32_t max)
{
    static_assert(sizeof(EfzSoundEvent) == sizeof(SoundEvent), "EfzSoundEvent");
    static_assert(EFZ_ENV_OBS_DIM == kObsDim, "EFZ_ENV_OBS_DIM");
    if (!env || index < 0 || index >= env->n || !out || max <= 0)
        return 0;
    BindArena(nullptr);
    Finish(env);
    BindArena(env->slots[index].arena);
    int n = TakeSoundEvents((SoundEvent*)out, max);
    BindArena(nullptr);
    return n;
}

uint64_t efz_env_ticks(const EfzEnv* env)
{
    return env ? env->ticks.load() : 0;
}

const char* efz_env_error(const EfzEnv* env)
{
    return env ? env->error.c_str() : "";
}

// --- Agents (port/agent/policy.h), outside any game: no arena is bound.

struct EfzAgent {
    agent::Policy policy;
    std::unique_ptr<agent::Player> player;
    agent::Counts counts; // efz_env_agent_counts's
    // efz_env_agent_attach's: the environment it plays in, and its planners there.
    EfzEnv* env = nullptr;
    std::unique_ptr<agent::World> world;
    std::unique_ptr<agent::Planner> planner;
    std::unique_ptr<agent::MixPlanner> mix;
    // efz_env_agent_plan_budget's: the work a plan may take (0: no limit), what one of
    // its own play's frames counts, and whether a plan not done is settled or dropped.
    int32_t planBudget = 0, planOwn = 15;
    bool planSettle = true;
};

namespace {

// A slot's game as the routes' planner sees it (agent/routes.h): its arena bound only
// inside each call, so that what the planner allocates is the C library's, not the
// game's (a game loaded back over its arena would take it).
class EnvWorld : public agent::World {
public:
    explicit EnvWorld(Slot& s) : s_(s) {}
    void Save(agent::Snapshot* out) override
    {
        BindArena(s_.arena);
        size_t n = ArenaUsed();
        BindArena(nullptr);
        out->bytes.resize(n);
        memcpy(out->bytes.data(), s_.arena, n);
        out->valid = true;
    }
    bool Load(const agent::Snapshot& in) override
    {
        if (!in.valid)
            return false;
        BindArena(s_.arena);
        LoadArena(in.bytes.data(), in.bytes.size());
        BindArena(nullptr);
        return true;
    }
    bool Step(const uint8_t input[2]) override
    {
        BindArena(s_.arena);
        G()->input[0] = input[0];
        G()->input[1] = input[1];
        // A plan plays both players: a side the game's CPU plays would ignore its inputs
        // here and show the plan the CPU's coming decisions (the copy's rand() is the
        // game's). Only for the frame: a view of the copy says who plays as the game does.
        int cpu[2];
        for (int p = 0; p < 2; p++) {
            cpu[p] = Fight()->m_players[p]->m_cpu;
            Fight()->m_players[p]->m_cpu = 0;
        }
        RunFrame();
        for (int p = 0; p < 2 && SceneIndex() == 3; p++)
            Fight()->m_players[p]->m_cpu = cpu[p];
        bool ok = SceneIndex() == 3 && !QuitRequested();
        BindArena(nullptr);
        return ok;
    }
    void View(int side, float* out) override
    {
        BindArena(s_.arena);
        agent::WriteView(out, Fight(), Game(), side, 0, 0);
        BindArena(nullptr);
    }
    int Facing(int p) override
    {
        BindArena(s_.arena);
        int f = Fight()->m_players[p]->facing;
        BindArena(nullptr);
        return f;
    }
    int Hp(int p) override
    {
        BindArena(s_.arena);
        int hp = Fight()->m_players[p]->m_hp;
        BindArena(nullptr);
        return hp > 0 ? hp : 0;
    }
    int ComboHits(int p) override
    {
        BindArena(s_.arena);
        int n = Fight()->m_players[p]->m_comboHits;
        BindArena(nullptr);
        return n;
    }
    int Jam(int p) override
    {
        BindArena(s_.arena);
        int level = agent::JamLevel(Fight()->m_players[p]);
        BindArena(nullptr);
        return level;
    }
    uint8_t Read(int p) override
    {
        BindArena(s_.arena);
        uint8_t c = agent::ControlsRead(Fight()->m_players[p]);
        BindArena(nullptr);
        return c;
    }
    bool Over() override
    {
        BindArena(s_.arena);
        bool over = Game()->m_roundOver != 0 || Fight()->m_leave == 2;
        BindArena(nullptr);
        return over;
    }

private:
    Slot& s_;
};

} // namespace

EfzAgent* efz_env_agent_load(const char* path, char* error, size_t errorSize)
{
    BindArena(nullptr);
    std::unique_ptr<EfzAgent> a(new EfzAgent);
    std::string why;
    if (!path || !a->policy.Load(path, &why)) {
        if (error && errorSize)
            snprintf(error, errorSize, "%s", path ? why.c_str() : "no path");
        return nullptr;
    }
    a->player.reset(new agent::Player(&a->policy, 1));
    return a.release();
}

void efz_env_agent_free(EfzAgent* a)
{
    BindArena(nullptr);
    delete a;
}

void efz_env_agent_info(const EfzAgent* a, EfzAgentInfo* info)
{
    if (!a || !info)
        return;
    memset(info, 0, sizeof(*info));
    info->width = a->policy.Width();
    info->actions = a->policy.Actions();
    info->frame_skip = a->policy.frameSkip;
    info->history = a->policy.history;
    info->delay = a->policy.delay;
    info->character = a->policy.character;
    info->routes = (int32_t)a->policy.routes.list.size();
    info->pool = (int32_t)a->policy.routes.pool.size();
    info->replan = a->policy.routes.replan;
    info->chooser = !a->policy.chooser.Empty();
    info->format = a->policy.format;
    snprintf(info->name, sizeof(info->name), "%s", a->policy.name.c_str());
    snprintf(info->version, sizeof(info->version), "%s", a->policy.version.c_str());
    snprintf(info->modules, sizeof(info->modules), "%s", a->policy.modules.c_str());
}

int32_t efz_env_agent_modules(const EfzAgent* a, char* out, size_t size)
{
    if (!a)
        return 0;
    if (out && size)
        snprintf(out, size, "%s", a->policy.modules.c_str());
    return (int32_t)a->policy.modules.size();
}

namespace {

// A network's input as the file has it (its view, then its input history), as the game's
// player keeps it: the history after the game's whole view, which a file made before the
// characters' gauges does not fill.
void AsPlayed(const agent::Policy& policy, const float* row, std::vector<float>* in)
{
    int w = policy.Width(), view = policy.View();
    in->assign((size_t)kObsDim + (size_t)(w - view), 0.0f);
    std::copy(row, row + view, in->begin());
    std::copy(row + view, row + w, in->begin() + kObsDim);
}

} // namespace

void efz_env_agent_log_probs(const EfzAgent* a, const float* views, int32_t n, float* out)
{
    if (!a || !views || !out)
        return;
    BindArena(nullptr);
    int w = a->policy.Width(), k = a->policy.Actions();
    std::vector<float> in;
    for (int32_t i = 0; i < n; i++) {
        AsPlayed(a->policy, views + (size_t)i * w, &in);
        a->policy.LogProbs(in.data(), out + (size_t)i * k);
    }
}

void efz_env_agent_reset(EfzAgent* a, uint64_t seed)
{
    if (!a)
        return;
    BindArena(nullptr);
    if (a->env) { // attached: the same player and planners, a new match
        a->player->Reset();
        return;
    }
    a->player.reset(new agent::Player(&a->policy, seed));
}

void efz_env_agent_next_match(EfzAgent* a)
{
    if (!a)
        return;
    BindArena(nullptr);
    a->player->Reset();
}

uint8_t efz_env_agent_step(EfzAgent* a, const float* view, int32_t actionable, int32_t deterministic)
{
    if (!a || !view)
        return 0;
    BindArena(nullptr);
    if (a->env) { // its plans are made on copies of the environment, inside this step
        Finish(a->env);
        int stackMark;
        SetStack(&stackMark);
        // (the view as the game's agent has it, and as the copies': no frame count)
        float own[kObsDim];
        memcpy(own, view, sizeof(own));
        own[0] = 0;
        return a->player->Step(own, actionable != 0, deterministic != 0);
    }
    return a->player->Step(view, actionable != 0, deterministic != 0);
}

void efz_env_agent_played(EfzAgent* a, uint8_t controls)
{
    if (a)
        a->player->Played(controls);
}

int32_t efz_env_agent_attach(EfzAgent* a, EfzEnv* env, int32_t index, int32_t side, uint64_t seed)
{
    if (!a)
        return -1;
    BindArena(nullptr);
    a->player.reset(new agent::Player(&a->policy, seed));
    a->planner.reset();
    a->mix.reset();
    a->world.reset();
    a->env = nullptr;
    if (!env)
        return 0;
    if (index < 0 || index >= env->n || side < 0 || side > 1) {
        env->SetError("efz_env_agent_attach: no such environment or side");
        return -1;
    }
    a->env = env;
    a->world.reset(new EnvWorld(env->slots[index]));
    if (!a->policy.routes.Empty()) {
        a->planner.reset(new agent::Planner(&a->policy, a->world.get(), seed + 1));
        a->planner->SetBudget(a->planBudget, a->planOwn);
        a->player->SetPlanner(a->planner.get(), side, -1);
        a->player->SetSettle(a->planSettle);
    }
    if (!a->policy.mix.Empty() || !a->policy.press.Empty() || a->policy.air.on) {
        a->mix.reset(new agent::MixPlanner(&a->policy, a->world.get(), seed + 2));
        if (a->planBudget > 0 && a->policy.delay > 0) // (a routes' plan has `delay` frames)
            a->mix->SetBudget((double)a->planBudget / a->policy.delay, a->planOwn);
        a->player->SetMix(a->mix.get(), side, -1);
    }
    if (a->policy.risk.on)
        a->player->SetRisk(a->world.get(), side);
    return 0;
}

void efz_env_agent_stats(const EfzAgent* a, int32_t* stats)
{
    if (!a || !stats)
        return;
    memset(stats, 0, 24 * sizeof(int32_t));
    const agent::RouteStats& r = a->player->Stats();
    const agent::OkiStats& o = a->player->Oki();
    const agent::OkiStats& q = a->player->Pressure();
    int32_t v[] = {r.plans, r.routes, o.asked, o.plans, o.played, o.late, o.elsewhere, o.nothing,
                   o.apart, (int32_t)o.frames, (int32_t)r.planMs, (int32_t)o.planMs,
                   r.dropped(), q.asked, q.plans, q.played, q.late, q.elsewhere, q.nothing,
                   q.apart, (int32_t)q.frames, (int32_t)q.planMs, r.late, r.settled};
    memcpy(stats, v, sizeof(v));
}

int32_t efz_env_agent_plan_budget(EfzAgent* a, int32_t cost, int32_t settle, int32_t own)
{
    if (!a || a->policy.routes.Empty() || cost < 0)
        return -1;
    a->planBudget = cost;
    a->planOwn = own;
    a->planSettle = settle != 0;
    if (a->planner)
        a->planner->SetBudget(cost, own);
    if (a->mix) // the okizeme's plans too, by the frames each has: cost / delay a frame
        a->mix->SetBudget(a->policy.delay > 0 ? (double)cost / a->policy.delay : 0, own);
    a->player->SetSettle(a->planSettle);
    return 0;
}

void efz_env_agent_react_stats(const EfzAgent* a, int32_t* stats)
{
    if (!a || !stats)
        return;
    const agent::ReactStats& r = a->player->Reacts();
    int32_t v[12] = {r.falls, r.fallsStopped, r.recoveries, r.recoveriesCaught, r.highSteps,
                     r.grabs, r.grabEscapes, r.grabB,
                     (int32_t)lround(a->player->RecoverStop() * 1000),
                     (int32_t)lround(a->player->RecoverWorth(0)), r.stops,
                     (int32_t)lround(a->player->RecoverWorth(1))};
    memcpy(stats, v, sizeof(v));
}

void efz_env_agent_approach_stats(const EfzAgent* a, int32_t* stats)
{
    if (!a || !stats)
        return;
    const agent::ApproachStats& w = a->player->Ways();
    int32_t v[5] = {w.begun, w.pressed, w.hit, w.steps, w.guarded};
    memcpy(stats, v, sizeof(v));
}

void efz_env_agent_air_stats(const EfzAgent* a, int32_t* stats)
{
    if (!a || !stats)
        return;
    const agent::OkiStats& o = a->player->Air();
    int32_t v[16] = {o.asked, o.plans, o.played, o.late, o.elsewhere, o.nothing, o.apart,
                     (int32_t)o.frames, (int32_t)o.planMs};
    memcpy(stats, v, sizeof(v));
}

void efz_env_agent_rise_stats(const EfzAgent* a, int32_t* stats)
{
    if (!a || !stats)
        return;
    const agent::RiseStats& r = a->player->Rising();
    int32_t v[16] = {r.knockdowns, r.met, r.guarded, r.steps, r.stood,
                      (int32_t)(a->player->RiseChance() * 1000 + 0.5),
                      (int32_t)lround(a->player->RiseSeen() * 100),
                      (int32_t)lround(a->player->RiseOn() * 100), r.landed, r.recoils,
                      r.recoilSteps, r.recoilCleared, r.recoilAnswered,
                      (int32_t)(a->player->RecoilChance() * 1000 + 0.5), r.recoilPunished, r.held};
    memcpy(stats, v, sizeof(v));
}

void efz_env_agent_press_stats(const EfzAgent* a, int32_t* stats)
{
    if (!a || !stats)
        return;
    const agent::RiseStats& r = a->player->Rising();
    int32_t v[8] = {r.strings, r.stringsHeld, r.pressSteps, r.exits, r.exitsCaught,
                    (int32_t)(a->player->PressChance() * 1000 + 0.5), r.exitsWon, r.holdsOpened};
    memcpy(stats, v, sizeof(v));
}

void efz_env_agent_risk_stats(const EfzAgent* a, int32_t* stats)
{
    if (!a || !stats)
        return;
    const agent::RiskStats& r = a->player->Risks();
    int32_t v[12] = {r.seen, r.stopped, r.let, r.came, r.jumps, r.jumpsStopped, r.jumpsLet,
                     r.jumpsCame, (int32_t)lround(a->player->JumpCount() * 100),
                     (int32_t)lround(a->player->JumpWorth()),
                     (int32_t)(a->player->JumpChance() * 1000 + 0.5)};
    memcpy(stats, v, sizeof(v));
}

int32_t efz_env_agent_risk_starts(EfzAgent* a, EfzEnv* env, int32_t index, int32_t side,
                                  int32_t action, double* chance)
{
    if (!a || !env || index < 0 || index >= env->n || side < 0 || side > 1 || !a->policy.risk.on ||
        action < 0 || action >= a->policy.Actions())
        return -1;
    BindArena(nullptr);
    Finish(env);
    int stackMark;
    SetStack(&stackMark);
    BindArena(env->slots[index].arena);
    bool fighting = SceneIndex() == 3 && Fight()->m_enter == 0;
    BindArena(nullptr);
    if (!fighting)
        return -1;
    EnvWorld world(env->slots[index]);
    agent::Player player(&a->policy, 0);
    player.SetRisk(&world, side);
    float view[kObsDim];
    world.View(side, view);
    int move = player.RiskStarts(view, action);
    if (chance)
        *chance = a->player->RiskChance(move);
    BindArena(nullptr);
    return move < 0 ? -1 : a->policy.risk.moves[move];
}

int32_t efz_env_agent_last_action(const EfzAgent* a)
{
    return a ? a->player->LastAction() : -1;
}

int32_t efz_env_agent_plan(EfzAgent* a, EfzEnv* env, int32_t index, int32_t side,
                           int32_t starter, const int32_t* actions, int32_t count,
                           const float* history, uint8_t prev, int32_t deterministic,
                           uint64_t seed, int32_t late, const int32_t* extra, int32_t extraCount,
                           EfzPlan* out)
{
    if (!a || !env || !out || index < 0 || index >= env->n || side < 0 || side > 1 ||
        count < 0 || (count && !actions) || (a->policy.history && !history) || late < 0 ||
        extraCount < 0 || (extraCount && !extra))
        return -1;
    BindArena(nullptr);
    memset(out, 0, sizeof(*out));
    if (a->policy.routes.Empty()) {
        env->SetError("the agent has no routes");
        return -1;
    }
    for (int32_t k = 0; k < count + extraCount; k++) {
        int32_t v = k < count ? actions[k] : extra[k - count];
        if (v < 0 || v >= a->policy.Actions()) {
            env->SetError("an action out of range");
            return -1;
        }
    }
    Finish(env);
    int stackMark;
    SetStack(&stackMark);
    Slot& s = env->slots[index];
    BindArena(s.arena);
    bool fighting = SceneIndex() == 3 && Fight()->m_enter == 0;
    BindArena(nullptr);
    if (!fighting) {
        env->SetError("the environment isn't in a fight");
        return -1;
    }
    EnvWorld world(s);
    agent::Planner planner(&a->policy, &world, seed);
    float view[kObsDim];
    world.View(side, view);
    planner.Begin(side, starter, std::vector<int>(actions, actions + count), history, prev,
                  deterministic != 0, view, late, std::vector<int>(extra, extra + extraCount));
    planner.SetBudget(a->planBudget, a->planOwn);
    if (!planner.Work(agent::Planner::Clock::time_point::max()) && a->planSettle)
        planner.Settle();
    // (4: chosen from the options played inside efz_env_agent_plan_budget's cost; 0: not
    // done inside it and dropped)
    out->outcome = planner.partial ? 4 : (int32_t)planner.outcome;
    out->chosen = planner.chosen < 64 ? planner.chosen : -1;
    out->frames = (int32_t)planner.frames;
    out->options = (int32_t)std::min<size_t>(planner.tried.size(), 64);
    const agent::Routes& routes = a->policy.routes;
    for (int32_t j = 0; j < out->options; j++) {
        int e = planner.tried[j];
        out->route[j] = e >= 0 ? routes.pool[e].route : e;
        out->at[j] = e >= 0 ? routes.pool[e].at : 0;
        out->dealt[j] = planner.dealt[j];
    }
    memcpy(out->expected, planner.expected, sizeof(out->expected));
    out->ms = planner.ms;
    return 0;
}

int32_t efz_env_agent_oki_entries(const EfzAgent* a)
{
    return a ? (int32_t)a->policy.mix.entries.size() : 0;
}

namespace {

// A plan of the okizeme's, the pressure's or the catch's (hold -1: the okizeme's; -2: the
// catch's, `seed` then the most pixels apart; else the pressure's), for the tests.
int32_t MixPlan(EfzAgent* a, EfzEnv* env, int32_t index, int32_t side, const int32_t* actions,
                int32_t count, const float* history, uint8_t prev, int32_t deterministic,
                uint64_t seed, const double* shares, const float* seen, int hold, EfzOkiPlan* out)
{
    if (!a || !env || !out || (!shares && hold != -2) || index < 0 || index >= env->n ||
        side < 0 || side > 1 || count < 0 || (count && !actions) ||
        (a->policy.history && !history))
        return -1;
    BindArena(nullptr);
    memset(out, 0, sizeof(*out));
    if (hold == -2 ? !a->policy.air.on : hold < 0 ? a->policy.mix.Empty()
                                                   : a->policy.press.Empty()) {
        env->SetError(hold == -2 ? "the agent has no air throw of a recovery"
                      : hold < 0 ? "the agent has no planned okizeme"
                                 : "the agent has no planned pressure");
        return -1;
    }
    for (int32_t k = 0; k < count; k++) {
        if (actions[k] < 0 || actions[k] >= a->policy.Actions()) {
            env->SetError("an action out of range");
            return -1;
        }
    }
    Finish(env);
    int stackMark;
    SetStack(&stackMark);
    Slot& s = env->slots[index];
    BindArena(s.arena);
    bool fighting = SceneIndex() == 3 && Fight()->m_enter == 0;
    BindArena(nullptr);
    if (!fighting) {
        env->SetError("the environment isn't in a fight");
        return -1;
    }
    EnvWorld world(s);
    agent::MixPlanner planner(&a->policy, &world, seed);
    std::vector<int> acts(actions, actions + count);
    if (hold == -2)
        planner.BeginThrow(side, acts, history, prev, deterministic != 0, (int)seed);
    else if (hold < 0)
        planner.Begin(side, acts, history, prev, deterministic != 0, shares, seen);
    else
        planner.BeginPress(side, acts, history, prev, deterministic != 0, shares, (uint8_t)hold);
    planner.Work(agent::MixPlanner::Clock::time_point::max());
    out->outcome = (int32_t)planner.outcome;
    out->lead = planner.lead;
    out->adv = planner.adv;
    out->waited = planner.waited;
    out->frames = (int32_t)planner.frames;
    out->ms = planner.ms;
    memcpy(out->view, planner.view, sizeof(out->view));
    size_t n = std::min<size_t>(planner.kinds.size(), 32);
    if (hold == -2) { // (the catch's: the frame it catches on, the throws looked at)
        out->adv = planner.caught;
        out->waited = planner.tried;
    }
    if (planner.outcome != agent::MixPlanner::kPlanned)
        return 0;
    out->options = (int32_t)n;
    out->chosen = planner.chosen < (int)n ? planner.chosen : -1;
    for (size_t j = 0; j < n; j++) {
        out->kind[j] = planner.kinds[j];
        out->entry[j] = j < planner.entries.size() ? planner.entries[j] : -1;
        out->expected[j] = planner.expected[j];
        out->mix[j] = planner.mix[j];
        for (int r = 0; r < agent::kAnswers; r++) {
            out->worth[j * 5 + r] = planner.worth[j * agent::kAnswers + r];
            out->first[j * 5 + r] = planner.first[j * agent::kAnswers + r];
        }
    }
    out->option_size = (int32_t)std::min<size_t>(planner.option.size(), 512);
    for (int32_t k = 0; k < out->option_size; k++)
        out->option[k] = planner.option[k];
    return 0;
}

} // namespace

int32_t efz_env_agent_oki_plan(EfzAgent* a, EfzEnv* env, int32_t index, int32_t side,
                               const int32_t* actions, int32_t count, const float* history,
                               uint8_t prev, int32_t deterministic, uint64_t seed,
                               const double* shares, const float* seen, EfzOkiPlan* out)
{
    return MixPlan(a, env, index, side, actions, count, history, prev, deterministic, seed,
                   shares, seen, -1, out);
}

int32_t efz_env_agent_press_entries(const EfzAgent* a)
{
    return a ? (int32_t)a->policy.press.entries.size() : 0;
}

int32_t efz_env_agent_press_plan(EfzAgent* a, EfzEnv* env, int32_t index, int32_t side,
                                 const int32_t* actions, int32_t count, const float* history,
                                 uint8_t prev, int32_t deterministic, uint64_t seed,
                                 const double* shares, uint8_t hold, EfzOkiPlan* out)
{
    return MixPlan(a, env, index, side, actions, count, history, prev, deterministic, seed,
                   shares, nullptr, hold, out);
}

int32_t efz_env_agent_throw_plan(EfzAgent* a, EfzEnv* env, int32_t index, int32_t side,
                                 const int32_t* actions, int32_t count, const float* history,
                                 uint8_t prev, int32_t near, EfzOkiPlan* out)
{
    return MixPlan(a, env, index, side, actions, count, history, prev, 1, (uint64_t)near,
                   nullptr, nullptr, -2, out);
}

void efz_env_agent_press_shares(const EfzAgent* a, double prior, double* shares)
{
    if (a && shares)
        a->counts.PressBelief(prior, shares, a->policy.press.sight > 0);
}

void efz_env_agent_counts(EfzAgent* a, const float* view, int32_t mode, double prior,
                          float* counts, double* shares)
{
    if (!a)
        return;
    BindArena(nullptr);
    if (mode == 1)
        a->counts.Clear();
    else if (mode == 2)
        a->counts.End(a->policy.mix.decay);
    else if (view)
        a->counts.Update(view, a->policy.mix.Empty() ? a->policy.press.invincible
                                                      : a->policy.mix.invincible);
    if (counts)
        memcpy(counts, a->counts.c, sizeof(a->counts.c));
    if (shares)
        a->counts.Belief(prior, shares, a->policy.mix.sight > 0);
}

int32_t efz_env_agent_choose(const EfzAgent* a, const float* input, int32_t starter,
                             int32_t offset, float* values)
{
    if (!a || !input || a->policy.chooser.Empty())
        return -2;
    BindArena(nullptr);
    std::vector<float> v, in;
    AsPlayed(a->policy, input, &in);
    int r = a->policy.Choose(in.data(), starter, offset, &v);
    if (values)
        memcpy(values, v.data(), v.size() * sizeof(float));
    return r;
}

} // extern "C"

// Private to the single-slot CPU match runner. Like efz_env_agent_attach,
// reuse the slot's live arena and the planner's snapshot implementation.
namespace efz::headless {
std::unique_ptr<agent::World> CpuMatchWorld(EfzEnv* env, char** arena)
{
    *arena = env->slots[0].arena;
    return std::make_unique<EnvWorld>(env->slots[0]);
}
} // namespace efz::headless
