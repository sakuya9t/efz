// The game worker for tools/cpu_matrix.py. One environment per process, reused
// between matches. No window, Python decisions or wall-clock planning limits.
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <map>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>

#include "agent/policy.h"
#include "agent/routes.h"
#include "cpu_version.h"
#include "efz_env.h"
#include "headless.h"

namespace efz::headless {
std::unique_ptr<agent::World> CpuMatchWorld(EfzEnv* env, char** arena);
}

namespace {
using namespace efz;
using namespace efz::headless;

// Also declared by tools/cpu_matrix.py.
struct Entry {
    int32_t character, level; // level 0 selects the attached full agent
    const CpuVersion* rules; // null for stock
    const char* combos;      // null for the game's own combos
};

struct Result {
    int32_t winner, frames;
    int32_t rounds[2], hp[2], damage[2], openings[2], recoil[2], routes[2];
};

uint8_t Screen(uint8_t bits, int facing)
{
    if (facing < 0)
        return (bits & ~3) | (bits & 1) << 1 | (bits & 2) >> 1;
    return bits;
}

struct Driver {
    EfzAgent* trained = nullptr;
    const CpuVersion* rules = nullptr;
    void* brain = nullptr;
    std::unique_ptr<agent::Planner> planner;
    std::unique_ptr<agent::Player> player;
    agent::JamSetup jamSetup = agent::JamSetup::None;
    bool handed = false, seen = false, inCombo = false;
    uint8_t input = 0, played = 0, command = 0;
    float view[agent::kObsDim];
    int facing = 1, last = -1;

    ~Driver()
    {
        if (brain)
            rules->destroy(brain);
    }

    void Start(const Entry& e, int other, int side, uint32_t seed, agent::Policy* policy,
               agent::World* world)
    {
        rules = e.rules;
        if (rules) {
            // The two v1 layouts end before the Kaori observations or
            // before the v2 cancellation flag, respectively.
            bool compatible = rules->step
                ? rules->exchangeSize == offsetof(agent::Exchange, stepClear) ||
                  rules->exchangeSize == offsetof(agent::Exchange, cancellable)
                : rules->exchangeSize == offsetof(agent::Exchange, jabContact) ||
                  rules->exchangeSize == offsetof(agent::Exchange, comboHits) ||
                  rules->exchangeSize == offsetof(agent::Exchange, jam) ||
                  rules->exchangeSize == offsetof(agent::Exchange, foeHp) ||
                  rules->exchangeSize == offsetof(agent::Exchange, recoilCounter) ||
                  rules->exchangeSize == offsetof(agent::Exchange, closeBMiss) ||
                  rules->exchangeSize == offsetof(agent::Exchange, familiarGap) ||
                  rules->exchangeSize == offsetof(agent::Exchange, noteGap) ||
                  rules->exchangeSize == offsetof(agent::Exchange, leapTicks) ||
                  rules->exchangeSize == sizeof(agent::Exchange);
            if (!compatible)
                throw std::runtime_error("incompatible CPU version (Exchange layout)");
            brain = rules->create(e.character, other, e.level, seed);
        }
        if (policy) {
            planner = std::make_unique<agent::Planner>(policy, world, uint64_t(seed) + 1);
            planner->SetShare(e.level / 4.0f);
            planner->SetOwnLast(true);
            planner->SetExNanaseRules(rules && e.level == 4 && e.character == 12);
            planner->SetNagamoriRules(rules && e.level == 4 && e.character == 6);
            player = std::make_unique<agent::Player>(policy, seed);
            player->SetPlanner(planner.get(), side, -1, -1);
            if (!player->Planning())
                throw std::runtime_error("CPU combo file cannot plan every frame");
        }
    }

    // Prepare both sides before either planner sees the game. As in CpuFrame
    // the game handles hit reactions without a file, even for a rules player.
    void Prepare(CScene3* fight, int side, bool live, Result& out)
    {
        CPlayer* p = fight->m_players[side];
        CPlayer* q = fight->m_players[1 - side];
        facing = p->facing;
        played = Screen(agent::ControlsRead(p), facing);
        bool hit = live && agent::ComboWindow(p, q, command);
        if (hit && !inCombo)
            ++out.openings[side];
        inCombo = hit;
        jamSetup = live && rules ? agent::TrackJamSetup(p, q, jamSetup) : agent::JamSetup::None;
        bool offer = hit && rules && agent::CanConfirm(p, handed, jamSetup) &&
                     (rules->exchangeSize >= offsetof(agent::Exchange, foeHp) ||
                      (p->m_charId == 12 && rules->exchangeSize == offsetof(agent::Exchange, jam)));
        if (p->pattern != last && p->pattern >= kRecoilGuardStand && p->pattern <= kRecoilGuardAir)
            ++out.recoil[side];
        last = p->pattern;
        bool neutral = live && (!hit || offer) && rules;
        input = command = 0;
        if (neutral) {
            auto e = agent::SeeExchange(p, q, offer, jamSetup);
            uint8_t bits = rules->step ? rules->step(brain, &e)
                : static_cast<const CpuVersionV2*>(rules)->decide(brain, &e, &command);
            input = Screen(bits, q->x > p->x ? 1 : -1);
            if (offer && !command)
                neutral = false;
        }
        handed = hit && !neutral;
        p->m_cpu = trained || neutral || (handed && player) ? 0 : 1;
        if (!neutral && brain)
            rules->reset(brain);
    }

    uint8_t Choose(bool live, bool previousHit)
    {
        if (trained)
            return Screen(efz_env_agent_step(trained, view, live, 0), facing);
        if (player) {
            if (seen && !previousHit)
                player->Played(played);
            seen = true;
            uint8_t combo = player->Step(view, live);
            if (handed)
                return Screen(combo, facing);
        }
        return input;
    }
};

// Only the live simulation sees direct commands. Planner rollouts run
// before this scope and use their own controls. One worker owns the game.
struct LiveCommands {
    static thread_local const Driver* sides;

    explicit LiveCommands(const Driver* drivers) { sides = drivers; }
    ~LiveCommands() { sides = nullptr; }

    static void Apply(CScene3* fight)
    {
        if (sides)
            for (int i = 0; i < 2; ++i)
                agent::ApplyCpuCommand(fight->m_players[i], sides[i].command);
    }
};
thread_local const Driver* LiveCommands::sides = nullptr;

struct Matrix {
    std::unique_ptr<EfzEnv, decltype(&efz_env_destroy)> env{nullptr, efz_env_destroy};
    char* arena = nullptr;
    std::unique_ptr<agent::World> world;
    EfzBuffers buffers{};
    std::map<std::string, agent::Policy> policies;
    std::unique_ptr<EfzAgent, decltype(&efz_env_agent_free)> trained{nullptr, efz_env_agent_free};

    agent::Policy* Combos(const Entry& e)
    {
        if (!e.combos)
            return nullptr;
        auto it = policies.find(e.combos);
        if (it == policies.end()) {
            agent::Policy policy;
            std::string why;
            if (!policy.Load(e.combos, &why) || policy.routes.Empty())
                throw std::runtime_error(std::string(e.combos) + ": " +
                                         (why.empty() ? "no combo routes" : why));
            policy.routes.confirm = std::max(agent::kCpuLead, policy.routes.confirm);
            it = policies.emplace(e.combos, std::move(policy)).first;
        }
        if (it->second.character != e.character)
            throw std::runtime_error(std::string(e.combos) + ": wrong character");
        return &it->second;
    }

    void Play(const Entry entry[2], uint32_t seed, int stage, Result& out)
    {
        EfzMatch m{};
        m.stage = stage;
        Driver side[2];
        for (int i = 0; i < 2; ++i) {
            const Entry& e = entry[i];
            m.chars[i] = e.character;
            m.palettes[i] = -1;
            uint32_t stream = i ? seed * 13 + 5 : seed * 7 + 3;
            if (e.level == 0) {
                // Attach afresh for independent matches, including the planner and reactions.
                if (!trained || entry[1 - i].level == 0 ||
                    efz_env_agent_attach(trained.get(), env.get(), 0, i, stream))
                    throw std::runtime_error("expected one trained agent and one CPU");
                side[i].trained = trained.get();
            } else {
                side[i].Start(e, entry[1 - i].character, i, stream, Combos(e), world.get());
            }
        }
        // Identical post-intro starts for all pilots. Only the seats determine
        // the streams, so changing versions or worker count never redraws them.
        efz_env_set_matches(env.get(), &m, 1);
        efz_env_seed(env.get(), 0, seed);
        if (efz_env_reset(env.get(), nullptr) || *buffers.terminated)
            throw std::runtime_error(efz_env_error(env.get()));
        const EfzInfo& info = *buffers.info;
        out = {};
        out.hp[0] = out.hp[1] = 9999;
        do {
            int stackMark;
            SetStack(&stackMark);
            bool previous[2] = {side[0].handed, side[1].handed};
            // Only the simulation's objects belong in the arena. Planner
            // allocations must survive restoring snapshots in EnvWorld.
            BindArena(arena);
            auto* fight = static_cast<CScene3*>(Scene(3));
            bool live = !Game()->m_intro && !Game()->m_roundOver;
            for (int i = 0; i < 2; ++i) {
                if (!side[i].trained)
                    fight->m_players[i]->m_cpuSkill = entry[i].level;
                side[i].Prepare(fight, i, live, out);
            }
            for (int i = 0; i < 2; ++i)
                if (side[i].player || side[i].trained)
                    agent::WriteView(side[i].view, fight, Game(), i, 0, 0);
            BindArena(nullptr);
            uint8_t controls[] = {side[0].Choose(live, previous[0]), side[1].Choose(live, previous[1])};
            LiveCommands commands(side);
            if (efz_env_step(env.get(), controls))
                throw std::runtime_error(efz_env_error(env.get()));
            for (int i = 0; i < 2; ++i) {
                out.damage[1 - i] += std::max(0, out.hp[i] - info.hp[i]);
                out.hp[i] = info.hp[i];
                out.rounds[i] = info.rounds_won[i];
            }
        } while (!*buffers.terminated && !*buffers.truncated);
        if (!info.ended || (*buffers.terminated && info.winner < 0))
            throw std::runtime_error("fight ended without a result");
        out.frames = info.frame;
        out.winner = info.winner;
        for (int i = 0; i < 2; ++i) {
            if (side[i].trained) {
                int32_t stats[24];
                efz_env_agent_stats(side[i].trained, stats);
                out.routes[i] = stats[1];
            } else if (side[i].player) {
                out.routes[i] = side[i].player->Stats().routes;
            }
        }
    }
};
} // namespace

EFZ_MATRIX_EXPORT Matrix* efz_cpu_create(const char* data, int rounds, int limit, char* error, size_t n)
{
    g_traceHooks.inputsRead = LiveCommands::Apply;
    EfzEnvConfig cfg;
    efz_env_default_config(&cfg);
    cfg.autoreset = EFZ_AUTORESET_DISABLED;
    cfg.skip_noninteractive = cfg.relative_actions = 0;
    cfg.rounds_to_win = rounds;
    cfg.max_frames = limit;
    cfg.cache_size = 4;
    auto m = std::make_unique<Matrix>();
    m->env.reset(efz_env_create(data, &cfg, error, n));
    if (!m->env)
        return nullptr;
    efz_env_buffers(m->env.get(), &m->buffers);
    m->world = efz::headless::CpuMatchWorld(m->env.get(), &m->arena);
    return m.release();
}

EFZ_MATRIX_EXPORT void efz_cpu_destroy(Matrix* m) { delete m; }

EFZ_MATRIX_EXPORT int efz_cpu_agent(Matrix* m, const char* path, int character, char* error, size_t n)
{
    m->trained.reset(efz_env_agent_load(path, error, n));
    if (!m->trained)
        return -1;
    EfzAgentInfo info{};
    efz_env_agent_info(m->trained.get(), &info);
    if (info.character != character) {
        std::snprintf(error, n, "agent character does not match schedule");
        return -1;
    }
    return 0;
}

EFZ_MATRIX_EXPORT int efz_cpu_play(Matrix* m, const Entry* entries, uint32_t seed, int stage,
                                   Result* result, char* error, size_t n)
{
    try {
        m->Play(entries, seed, stage, *result);
        return 0;
    } catch (const std::exception& ex) {
        efz::BindArena(nullptr);
        std::snprintf(error, n, "%s", ex.what());
        return -1;
    }
}
