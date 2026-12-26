// The routes' planner (routes.h): runs/human-ayu/combo_support.py's _live_worker and
// redteam.py's Planner.plan (round 15b's, with replan), the same steps in the same order.
#include <math.h>
#include <string.h>
#include <algorithm>
#include <chrono>
#include <random>
#include <vector>

#include "agent/observe.h"
#include "agent/policy.h"
#include "agent/routes.h"

namespace efz {
namespace agent {

namespace {

const uint8_t kBack = 0x02;     // efz_env.actions.BACK: back, relative to facing
const uint8_t kBackPress = 0x12; // redteam.BACK_PRESS: with A, the victim's air recovery
const int kEndingTail = 12;      // redteam.ENDING_TAIL
const int kSettledTail = 1;      // frames of a route kept after its last hit, in a plan chosen from some options
const int kOppAction = 50;       // the view's opp_action

// redteam.LYING and AIR_RECOVERY (src/efz.h: wake-up, the knockdowns, lying; the air
// recoveries forward and back).
bool Lying(int action) { return action >= 0x60 && action <= 0x63; }
bool Recovering(int action) { return action == 0x9d || action == 0x9e; }

// Recompute the wall behind the victim after a side switch. The 60 px
// band is the same one Nagamori uses for 214214A on wake-up.
bool AtWall(float dx, float opponentX)
{
    const float x = 320.0f * (1.0f + opponentX);
    return dx > 0 ? x >= 619 - 60 : x <= 20 + 60;
}

bool AtWall(const float* view) { return AtWall(view[4], view[45]); }

// Recorded features use the view at the end of the blind input prefix, as does the
// planner's copy. Match contact geometry, resources and animation, favoring a
// damaging continuation among comparably close examples.
float ContextDistance(const float* row, const float* v)
{
    const int cols[] = {4, 14, 46, 16, 48, 45, 10, 11, 9, 31, 18, 50, 19, 23};
    const float scale[] = {12, 3, 4, 1.4f, 1.8f, 3, 1, 1.2f, 1, 1, 1, 0.7f, 0.10f, 0.04f};
    float distance = -0.00016f * std::min(6500.f, row[14]);
    for (int i = 0; i < 14; ++i) {
        float x = v[cols[i]], y = row[i];
        if (i == 0 || i == 5) {
            x = fabsf(x);
            y = fabsf(y);
        }
        float diff = (i == 10 || i == 11) ? (x != y) : fabsf(x - y);
        distance += std::min(3.f, scale[i] * diff);
    }
    return distance;
}

// The CPU may only finish a small prefix of the pool before the deadline.
// Compare the wall behind the victim (mirrored for P2) and actual spend
// thresholds as well as the continuous gauges in ContextDistance.
float CpuDistance(const float* row, const float* v)
{
    auto bars = [](float power) { return floorf(power * 3 + 0.001f); };
    float d = ContextDistance(row, v);
    if (AtWall(row[0], row[5]) != AtWall(v))
        d += 2;
    if ((row[6] >= 0.5f || row[7] > 0) && v[10] < 0.5f && !v[11])
        d += 2;
    if (bars(row[8]) > bars(v[9]))
        d += 1;
    return d;
}

const int kOppCharacter = 66;   // opp_character
const int kInputFeatures = 6;
const int kShortest = 240;      // its own play's combo is played this long at least
const int kTail = 60;           // and the routes' longest this much more

// Forward and back as the screen's right and left.
uint8_t ToScreen(uint8_t bits, int facing)
{
    if (facing < 0)
        bits = (uint8_t)((bits & ~3) | (bits & 1) << 1 | (bits & 2) >> 1);
    return bits;
}

// efz_env.history.InputHistory.push, newest first.
void Push(std::vector<float>& h, uint8_t& prev, uint8_t c)
{
    if (h.empty())
        return;
    std::copy_backward(h.begin(), h.end() - kInputFeatures, h.end());
    float* f = h.data();
    f[0] = (float)((c & 0x01) != 0) - (float)((c & 0x02) != 0);
    f[1] = (float)((c & 0x08) != 0) - (float)((c & 0x04) != 0);
    unsigned pressed = (unsigned)(c & ~prev) >> 4;
    for (int b = 0; b < 4; b++)
        f[2 + b] = (float)((pressed >> b) & 1);
    prev = c;
}

} // namespace

Planner::Planner(const Policy* policy, World* world, uint64_t seed)
    : policy_(policy), world_(world), rng_(seed)
{
    in_.assign((size_t)kObsDim + (size_t)policy->history * kInputFeatures, 0.0f);
    probs_.assign(policy->Actions(), 0.0f);
}

void Planner::View(int side, float* out)
{
    world_->View(side, out);
}

void Planner::Cancel()
{
    phase_ = kIdle;
    outcome = kNone;
    options_.clear();
    start_.valid = afterDelay_.valid = false;
}

void Planner::Finish(Outcome why)
{
    outcome = why;
    phase_ = kDone;
    options_.clear();
}

void Planner::Begin(int side, int starter, const std::vector<int>& actions, const float* history,
                    uint8_t prev, bool deterministic, const float* view, int late,
                    const std::vector<int>& extra, bool again)
{
    Cancel();
    again_ = again;
    if (!again) {
        comboSet_ = false;
        carryToCorner_ = nagamoriRules_ && !AtWall(view);
    }
    target = -1;
    side_ = side;
    starter_ = starter;
    actions_ = actions;
    extra_ = extra;
    history_.assign(history, history + (size_t)policy_->history * kInputFeatures);
    prev_ = prev;
    deterministic_ = deterministic;
    chosen = -1;
    route.clear();
    offset = (int)actions.size() + std::max(0, late);
    tried.clear();
    dealt.clear();
    best = own = 0;
    ms = 0;
    frames = 0;
    cost = 0;
    played = 0;
    partial = false;
    memset(expected, 0, sizeof(expected));
    // Redteam's plans_against: only against the routes' victims, if it has any.
    const Routes& routes = policy_->routes;
    if (!routes.victims.empty()) {
        int c = (int)nearbyintf(view[kOppCharacter]);
        if (std::find(routes.victims.begin(), routes.victims.end(), c) == routes.victims.end()) {
            Finish(kOwn);
            return;
        }
    }
    world_->Now(&start_);
    phase_ = kPrelude;
}

// _live_worker: the frames until the player sees its hit, its inputs chosen already,
// the opponent holding back; then the routes that can be played from there.
bool Planner::Prelude()
{
    const int delay = (int)actions_.size();
    seen_.assign((size_t)(delay + 1) * kObsDim, 0.0f);
    if (!world_->Load(start_))
        return false;
    View(side_, &seen_[(size_t)delay * kObsDim]);
    for (int k = 0; k < delay; k++) {
        uint8_t input[2];
        input[side_] = ToScreen(policy_->table[actions_[k]], world_->Facing(side_));
        input[1 - side_] = ToScreen(kBack, world_->Facing(1 - side_));
        // (a KO in them: the agent won't see its hit in a fight going on; and a copy is
        // never played on toward the fight's end)
        if (!world_->Step(input) || world_->Over())
            return false;
        frames++;
        cost++;
        View(side_, &seen_[(size_t)(delay - 1 - k) * kObsDim]);
    }
    memcpy(expected, seen_.data(), sizeof(expected));
    world_->Save(&afterDelay_);
    hp0_ = world_->Hp(1 - side_);
    int jam = exNanaseRules_ ? world_->Jam(1 - side_) : 0;
    highJam_ = jam >= 4 ? jam : 0; // level four unlocks the fast roll

    // Redteam's route_pool: of the pool's entries with this starter (by damage), those
    // landed on this opponent first if the library was kept per victim; those long enough
    // to be played from `offset`; the first per_start. Then the extra option.
    const Routes& routes = policy_->routes;
    auto size = [&](int e) {
        return (int)routes.list[routes.pool[e].route].size - routes.pool[e].at;
    };
    std::vector<int> pool;
    auto it = routes.poolByStarter.find(starter_);
    if (it != routes.poolByStarter.end()) {
        std::vector<int> order = it->second;
        if (routes.byVictim) {
            int victim = (int)nearbyintf(seen_[kOppCharacter]);
            std::stable_partition(order.begin(), order.end(), [&](int e) {
                return routes.list[routes.pool[e].route].opponent == victim;
            });
        }
        order.erase(std::remove_if(order.begin(), order.end(),
                                   [&](int e) { return size(e) <= offset; }), order.end());
        const int limit = cpuLevel_ == 4 ? kCpuCandidates : routes.perStart;
        const int count = std::min(limit, (int)order.size());
        // Even a small pool needs ordering when the CPU may settle early.
        if (!routes.context.empty() && (cpuLevel_ == 4 || count < (int)order.size())) {
            int keep = std::min(count, routes.contextKeep);
            pool.assign(order.begin(), order.begin() + keep);
            std::vector<std::pair<float, int>> rank;
            rank.reserve(order.size() - keep);
            for (int i = keep; i < (int)order.size(); ++i) {
                const int e = order[i];
                const float* row = routes.context.data() + (size_t)e * Routes::kContextWidth;
                float dist = cpuLevel_ == 4 ? CpuDistance(row, expected)
                                             : ContextDistance(row, expected);
                if (routes.list[routes.pool[e].route].opponent != (int)expected[kOppCharacter])
                    dist += 0.65f;
                rank.emplace_back(dist, e);
            }
            std::partial_sort(rank.begin(), rank.begin() + count - keep, rank.end());
            for (int i = 0; i < count - keep; ++i)
                pool.push_back(rank[i].second);
        } else {
            pool.assign(order.begin(), order.begin() + count);
        }
    }
    // Legacy files lack positions. After the first few damage-ranked
    // choices, try different follow-ups before near-identical recordings.
    if (cpuLevel_ == 4 && routes.context.empty() && pool.size() > 6) {
        std::vector<int> distinct, repeats;
        auto prefix = [&](int j) {
            const auto& entry = routes.pool[j];
            return routes.actions.begin() + routes.list[entry.route].begin + entry.at + offset;
        };
        for (int e : pool) {
            auto same = [&](int j) {
                int len = std::min(18, size(e) - offset);
                return len == std::min(18, size(j) - offset) &&
                       std::equal(prefix(e), prefix(e) + len, prefix(j));
            };
            if (distinct.size() >= 6 && std::any_of(distinct.begin(), distinct.end(), same))
                repeats.push_back(e);
            else
                distinct.push_back(e);
        }
        distinct.insert(distinct.end(), repeats.begin(), repeats.end());
        pool.swap(distinct);
    }
    int longest = 0;
    for (int e : pool)
        longest = std::max(longest, size(e) - offset);
    longest = std::max(longest, (int)extra_.size());
    longest_ = std::max(std::min(routes.limit, longest + kTail), kShortest);
    options_.clear();
    if (exNanaseRules_ && !again_ && starter_ == 0xcf &&
        ExNanaseAirLink::Available(expected)) {
        // First B from j.A contact, second B from the forward double jump.
        // The later starts can keep j.C low enough to land before the victim.
        for (auto timing : {ExNanaseAirLink{8, 12}, {13, 14}, {17, 13}}) {
            Option o;
            o.entry = kAirLink;
            o.airLink = timing;
            options_.push_back(std::move(o));
        }
    }
    for (int e : pool) {
        Option o;
        o.entry = e;
        options_.push_back(std::move(o));
    }
    if (!extra_.empty()) {
        Option o;
        o.entry = kExtra;
        options_.push_back(std::move(o));
    }
    Option self;
    self.entry = kOwnPlay;
    options_.push_back(std::move(self));
    // Always try the current continuation first. CPUs play the network
    // last so slow rollouts cannot crowd out the recorded routes.
    const size_t n = options_.size();
    size_t first = extra_.empty() ? n - 1 : n - 2;
    if (cpuLevel_ && extra_.empty() && n > 1)
        first = 0;
    work_.assign(1, first);
    for (size_t j = 0; j < n; j++) {
        if (j != first && !(cpuLevel_ && j == n - 1))
            work_.push_back(j);
    }
    if (cpuLevel_ && first != n - 1)
        work_.push_back(n - 1);
    current_ = 0;
    return true;
}

// Planner.plan's loop, for one option: the route's actions (none once they run out) or
// its own play's, the defender holding back; the most it dealt, until its combo is over.
bool Planner::Play(Option& o, Clock::time_point deadline)
{
    if (highJam_ && o.over >= 0)
        return CheckJam(o, deadline);
    const Routes& routes = policy_->routes;
    const int delay = (int)actions_.size();
    if (!o.started) {
        o.started = true;
        if (o.entry == kOwnPlay) {
            o.delayed = seen_;
            o.history = history_;
            o.prev = prev_;
        }
    }
    float now[kObsDim];
    while (o.t < longest_) {
        if (Clock::now() >= deadline || (budget_ > 0 && cost >= budget_))
            return false;
        uint8_t bits = 0;
        if (o.entry >= 0) {
            const Routes::Entry& e = routes.pool[o.entry];
            const Routes::Route& r = routes.list[e.route];
            int at = e.at + offset + o.t;
            if (at < (int)r.size)
                bits = policy_->table[routes.actions[r.begin + at]];
        } else if (o.entry == kExtra) {
            if (o.t < (int)extra_.size())
                bits = policy_->table[extra_[o.t]];
        } else if (o.entry == kAirLink) {
            View(side_, now);
            bits = o.airLink.Input(offset + o.t, int(now[18]), world_->ComboHits(side_),
                                   now[33] != 0);
            const auto& table = policy_->table;
            auto it = std::find(table.begin(), table.end(), bits);
            if (it == table.end()) {
                o.dealt = 0;
                return true;
            }
            o.inputs.push_back(int(it - table.begin()));
        } else {
            // As late as the player sees the game: the view `delay` frames old (the first
            // frame's is the hit's, which `delayed` has already).
            if (o.t > 0) {
                View(side_, now);
                std::copy_backward(o.delayed.begin(), o.delayed.end() - kObsDim, o.delayed.end());
                std::copy(now, now + kObsDim, o.delayed.begin());
            }
            std::copy(o.delayed.begin() + (size_t)delay * kObsDim,
                      o.delayed.begin() + (size_t)(delay + 1) * kObsDim, in_.begin());
            std::copy(o.history.begin(), o.history.end(), in_.begin() + kObsDim);
            policy_->LogProbs(in_.data(), probs_.data());
            int n = policy_->Actions(), action = 0;
            if (deterministic_) {
                action = (int)(std::max_element(probs_.begin(), probs_.begin() + n) - probs_.begin());
            } else {
                double u = std::uniform_real_distribution<double>(0.0, 1.0)(rng_), sum = 0;
                action = n - 1;
                for (int a = 0; a < n; a++) {
                    sum += exp((double)probs_[a]);
                    if (u < sum) {
                        action = a;
                        break;
                    }
                }
            }
            // A winning sampled continuation must play the very inputs
            // scored on the copy. Sampling again can drop the link.
            if (cpuLevel_ == 4)
                o.inputs.push_back(action);
            bits = policy_->table[action];
        }
        int facing[2] = {world_->Facing(0), world_->Facing(1)};
        uint8_t input[2];
        const int ending = routes.ending;
        input[side_] = ToScreen(bits, facing[side_]);
        bool tech = ending > 0 || highJam_ || carryToCorner_ || o.entry == kAirLink;
        input[1 - side_] = ToScreen(tech && o.t % 2 ? kBackPress : kBack, facing[1 - side_]);
        if (!world_->Step(input))
            return true;
        frames++;
        cost += o.entry == kOwnPlay ? ownCost_ : 1;
        if (o.entry == kOwnPlay) // its history: the controls the game read (info['input'])
            Push(o.history, o.prev, ToScreen(world_->Read(side_), facing[side_]));
        if (o.over < 0) {
            float dealt = (float)(hp0_ - world_->Hp(1 - side_));
            // Score the link only once landing 5A actually connects.
            if (dealt > o.dealt && (o.entry != kAirLink || o.last >= 0 ||
                                    (now[18] == 0xc8 && world_->ComboHits(side_) == 5))) {
                o.dealt = dealt;
                o.last = o.t;
            }
            // Its combo over, or the round (a KO: what it dealt can't grow).
            if (world_->ComboHits(side_) == 0 || world_->Over())
                o.over = o.t;
        }
        if (highJam_ && o.over < 0) {
            // 41236 leads to an A/B escape guess. The defender's air
            // recovery input on the copy cannot predict that choice.
            View(side_, now);
            if (now[18] == 0xfe) // EX Nanase's kGrabHold
                return true;
        }
        if (highJam_ && (o.over >= 0 || o.t + 1 == longest_)) {
            o.over = o.t;
            return CheckJam(o, deadline);
        }
        if (carryToCorner_ && o.over == o.t && o.dealt > 0) {
            // Judge the actual end of the combo, not a wall touch on the
            // way up or unconfirmed movement in a route's trailing inputs.
            View(side_, now);
            o.cornered = AtWall(now) && !Recovering((int)now[kOppAction]);
        }
        if (ending > 0) { // how it leaves the victim, to a little after its combo's end
            View(side_, now);
            int action = (int)lround(now[kOppAction]);
            o.recovered = o.recovered || Recovering(action);
            o.down = o.down || Lying(action);
        }
        o.t++;
        if (o.over >= 0 && (ending <= 0 || o.t - 1 - o.over >= kEndingTail))
            return true;
    }
    return true;
}

// The hit counter clears on wake-up, but Nayuki loses a level on
// sprite 1. A long combo may also reach its simulation limit while
// she's still down. Finish only that knockdown, without attacking.
bool Planner::CheckJam(Option& o, Clock::time_point deadline)
{
    constexpr int maxWakeFrames = 72;
    while (!world_->Over()) {
        float view[kObsDim];
        View(side_, view);
        int action = (int)lround(view[kOppAction]);
        o.recovered = Recovering(action);
        o.down = Lying(action);
        if (!o.down)
            break;
        o.droppedJam = world_->Jam(1 - side_) < highJam_;
        if (o.droppedJam || o.t - o.over >= maxWakeFrames)
            break;
        if (Clock::now() >= deadline || (budget_ > 0 && cost >= budget_))
            return false;
        uint8_t idle[2] = {};
        if (!world_->Step(idle))
            break;
        ++o.t;
        ++frames;
        ++cost;
    }
    return true;
}

// The choice among the first `done` options of work_: all of them, the most any is worth
// if that is more than its own play's; some of them (Settle), the one it goes on with
// otherwise (the first played) unless another played is worth more.
void Planner::Choose(size_t done)
{
    tried.clear();
    dealt.clear();
    size_t n = options_.size();
    std::vector<char> have(n, 0);
    for (size_t k = 0; k < done && k < n; k++)
        have[work_[k]] = 1;
    partial = done < n;
    played = (int)std::min(done, n);
    size_t top = partial || cpuLevel_ == 4 ? work_[0] : 0;
    const float ending = (float)policy_->routes.ending;
    ends.clear();
    std::vector<float> worth(n);
    best = 0;
    for (size_t j = 0; j < n; j++) {
        const Option& o = options_[j];
        tried.push_back(o.entry);
        dealt.push_back(o.dealt);
        ends.push_back(o.recovered ? 2 : o.down ? 1 : 0);
        if (o.entry == kAirLink && o.last < 0)
            continue;
        if (highJam_) {
            // Prefer a level loss within roughly one heavy hit of the
            // best damage. A KO wins outright. Keep dealt[] in real HP.
            constexpr float jamValue = 600;
            worth[j] = o.dealt + (o.dealt >= hp0_ || o.droppedJam ? jamValue : 0);
        } else {
            worth[j] = o.dealt + (o.down && !o.recovered ? ending : 0.0f);
            if (carryToCorner_) {
                // KO first, then corner carry, then damage within each group.
                // Keep best and dealt in HP for the planner's callers.
                if (o.dealt >= hp0_)
                    worth[j] = o.dealt + hp0_ + ending;
                else if (o.cornered)
                    worth[j] += hp0_;
            }
        }
    }
    for (size_t j = 0; j < n; j++) {
        if (!have[j])
            continue;
        best = std::max(best, options_[j].dealt);
        if (worth[j] > worth[top])
            top = j;
    }
    own = options_[n - 1].dealt;
    if (share_ < 1.0f) {
        // A share of the most: the first plan's target, or what is left of it.
        float most = 0;
        for (size_t j = 0; j < n; j++) {
            if (have[j])
                most = std::max(most, worth[j]);
        }
        if (again_ && comboSet_) {
            target = std::max(0.0f, comboTarget_ - (float)(comboHp0_ - hp0_));
        } else {
            target = share_ * most;
            comboTarget_ = target;
            comboHp0_ = hp0_;
            comboSet_ = true;
        }
        // The nearest, in the order played (ties: what it would go on with).
        size_t pick = work_[0];
        for (size_t k = 0; k < done && k < n; k++) {
            size_t j = work_[k];
            if (fabsf(worth[j] - target) < fabsf(worth[pick] - target))
                pick = j;
        }
        top = pick;
        chosen = top + 1 < n ? (int)top : -1;
    } else if (cpuLevel_ == 4) {
        // Keep the current continuation on a tie, then a library route,
        // then the sampled play. Never lock in a zero-damage tail.
        chosen = options_[top].last >= 0 ? (int)top : -1;
    } else if (partial) {
        chosen = top + 1 < n ? (int)top : -1;
    } else {
        chosen = top + 1 < n && worth[top] > worth[n - 1] ? (int)top : -1;
    }
    // A plan chosen from some of its options takes a route as a whole plan does: only one
    // worth more than its own play, or, its own play not played by then, one that still
    // deals something. At a combo's last hit the rest of the route it is on deals nothing;
    // held on to, its leftover inputs kept the agent from its own play and from planning
    // its okizeme until the combo counter cleared, 54 frames into the knockdown (the
    // tester's sessions of 28 and 29 November: three plans in four chosen so, and the
    // okizeme not planned at a knockdown in four for "the opponent up too soon").
    // (A share of the most, the game's CPU with combos, aims under its own play on purpose.)
    if (partial && cpuLevel_ != 4 && chosen >= 0 &&
        (have[n - 1] ? share_ >= 1.0f && worth[top] <= worth[n - 1] : worth[top] <= 0))
        chosen = -1;
    route.clear();
    if (chosen >= 0 && options_[top].entry == kExtra) {
        route = extra_;
    } else if (chosen >= 0 && (options_[top].entry == kAirLink || options_[top].entry == kOwnPlay)) {
        route = std::move(options_[top].inputs);
        route.resize(options_[top].last + 1);
    } else if (chosen >= 0) {
        const Routes& routes = policy_->routes;
        const Routes::Entry& e = routes.pool[options_[top].entry];
        const Routes::Route& r = routes.list[e.route];
        route.assign(routes.actions.begin() + r.begin + e.at + offset,
                     routes.actions.begin() + r.begin + r.size);
    }
    // A plan chosen from some of its options is often the combo's last (no later plan
    // comes to take the route away): the route is cut after the frame it last dealt
    // something on the copy. What a recording goes on to press after its last hit is not
    // the combo's, and it kept the okizeme from being planned as above.
    if (partial && chosen >= 0 && policy_->routes.ending <= 0 && options_[top].last >= 0 &&
        route.size() > (size_t)options_[top].last + 1 + kSettledTail)
        route.resize((size_t)options_[top].last + 1 + kSettledTail);
    Finish(kPlanned);
}

bool Planner::Work(Clock::time_point deadline)
{
    if (!Busy())
        return phase_ == kDone;
    Clock::time_point t0 = Clock::now();
    if (cpuLevel_ == 4 && t0 >= deadline)
        return false;
    world_->Enter();
    world_->Save(&real_);
    bool apart = false;
    if (phase_ == kPrelude) {
        if (!Prelude())
            apart = true;
        else if (options_.size() == 1) // no route to try: its own play, unplayed
            Choose(1);
        else
            phase_ = kOptions;
    }
    while (!apart && phase_ == kOptions && Clock::now() < deadline &&
           !(budget_ > 0 && cost >= budget_)) {
        Option& o = options_[work_[current_]];
        bool loaded = o.started && o.state.valid ? world_->Load(o.state) : world_->Load(afterDelay_);
        if (!loaded) {
            apart = true;
            break;
        }
        if (!Play(o, deadline)) {
            world_->Save(&o.state);
            break;
        }
        o.state = Snapshot();
        if (++current_ == options_.size())
            Choose(current_);
    }
    world_->Load(real_);
    world_->Leave();
    if (apart)
        Finish(kApart);
    ms += std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    return phase_ == kDone;
}

bool Planner::Settle()
{
    if (phase_ != kOptions || current_ == 0)
        return false;
    Choose(current_);
    return true;
}

} // namespace agent
} // namespace efz
