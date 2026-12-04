// The planned okizeme (mix.h): runs/human-ayu/okiplan.py's OkiPlanner.plan and its
// module's counts (python/efz_env/memory.py), the same steps in the same order.
#include <math.h>
#include <string.h>
#include <algorithm>
#include <chrono>
#include <initializer_list>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "agent/mix.h"
#include "agent/observe.h"
#include "agent/policy.h"
#include "agent/routes.h"

namespace efz {
namespace agent {

namespace {

// The view's columns (efz_env_obs_name).
const int kIntro = 2, kRoundOver = 3, kDx = 4, kSelfX = 13, kOppX = 45;
const int kOwnGauge = 9, kOwnRf = 10, kOwnBlue = 11;
const int kSelfAct = 18, kSelfFrame = 19, kSelfStun = 20, kSelfInv = 25, kSelfChar = 34, kSelfAir = 39;
const int kOppAct = 50, kOppFrame = 51, kOppStun = 52, kOppInv = 57, kOppChar = 66, kOppAir = 71;
const int kInputFeatures = 6;

// Control bytes, forward/back relative (efz_env.actions.encode).
const uint8_t kBack = 0x02;        // 4
const uint8_t kCrouchGuard = 0x06; // 1
const uint8_t kUpBack = 0x0a;      // 7
const uint8_t kUpForward = 0x09;   // 9
const uint8_t kForward = 0x01;     // 6
const uint8_t kNeutral = 0x00;     // 5
const int kOutAgain = 14;          // okiplan.OUT_AGAIN: the second jump's step
const uint8_t kDown = 0x04;        // 2
const uint8_t kDownA = 0x14;       // 2 + A

// efz_env.memory's windows.
const int kChoice = 16, kInv = 8, kWakeLife = 96, kPressLife = 64;
// okiplan.PRIOR: the community's players.
const double kPriorReversal = 0.10, kPriorMash = 0.19, kPriorJump = 0.04, kPriorCrouch = 0.8;
const double kSightStand = 0.08; // okiplan.SIGHT_STAND
const int kFirstOwn = 0xc8;      // a character's own moves from here

bool Down(int a) { return a >= 0x60 && a <= 0x63; }
bool Recovery(int a) { return a == 0x9d || a == 0x9e; } // recovering in the air from a hit
bool Thrown(int a) { return a >= 0x64 && a < 0x79; }
bool Guard(int a) { return (a >= 0x96 && a <= 0x9c) || (a >= 0xa8 && a <= 0xaa); }
bool GuardGround(int a) { return (a >= 0x96 && a <= 0x9b) || a == 0xa8 || a == 0xa9; }
bool GuardCrouch(int a) { return (a >= 0x99 && a <= 0x9b) || a == 0xa9; }

int Rint(float x) { return (int)nearbyintf(x); }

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

// --- Counts: efz_env.memory.Memory.update, the counts okiplan.belief reads ---

void Counts::Side::Step(const float* view, bool opponent, const std::vector<uint8_t>& invincible)
{
    int a = Rint(view[opponent ? kOppAct : kSelfAct]);
    a = std::min(std::max(a, 0), (int)Mix::kActs - 1);
    int f = Rint(view[opponent ? kOppFrame : kSelfFrame]);
    bool s = view[opponent ? kOppStun : kSelfStun] > 0;
    bool inAir = view[opponent ? kOppAir : kSelfAir] > 0;
    bool g = Guard(a), th = Thrown(a);
    isNew = a != act;
    hit = s && !stun;
    struck = hit || (th && !thrown);
    contact = g && (!guard || isNew || f < frame);
    move = isNew && ((a >= 0xc8 && a < 0x190) || a == 0xa2);
    backdash = isNew && a == 0xa4;
    jump = inAir && !air && !s && !th && !g;
    rose = (act == 0x60 && a != 0x60) || (isNew && a == 0xa2 && Down(std::max(act, 0)));
    int c = Rint(view[opponent ? kOppChar : kSelfChar]);
    c = std::min(std::max(c, 0), (int)Mix::kCharacters - 1);
    inv = view[opponent ? kOppInv : kSelfInv] > 0 ||
          (!invincible.empty() && invincible[(size_t)c * Mix::kActs + a] != 0);
    wasGuard = guard;
    act = a;
    frame = f;
    stun = s;
    guard = g;
    air = inAir;
    thrown = th;
}

void Counts::Window::Tick()
{
    if (age >= 0)
        age++;
    if (moved > 0)
        moved--;
    if (age >= life)
        age = -1;
}

void Counts::Clear()
{
    for (float& x : c)
        x = 0;
    me_.Clear();
    it_.Clear();
    wake_ = Window();
    press_ = Window();
    wake_.life = kWakeLife;
    press_.life = kPressLife;
}

void Counts::End(double decay)
{
    for (float& x : c)
        x = (float)(x * (float)decay);
    me_.Clear();
    it_.Clear();
    wake_.Close();
    press_.Close();
}

void Counts::Choice(Window& w, int base)
{
    bool choosing = w.age >= 0 && !w.chose && w.age < kChoice;
    bool move = choosing && it_.move, back = choosing && it_.backdash;
    bool jump = choosing && it_.jump && !it_.move;
    if (move)
        c[base] += 1; // (base: its move; + 1 invincible, + 2 a jump, + 3 a backdash)
    if (back)
        c[base + 3] += 1;
    if (jump)
        c[base + 2] += 1;
    if (move)
        w.moved = kInv;
    if (w.age >= 0 && w.moved > 0 && it_.inv) {
        c[base + 1] += 1;
        w.moved = 0;
    }
    w.chose = w.chose || move || back || jump || (choosing && (it_.contact || it_.struck));
}

void Counts::Update(const float* view, const std::vector<uint8_t>& invincible)
{
    me_.Step(view, false, invincible);
    it_.Step(view, true, invincible);
    bool live = view[kIntro] == 0 && view[kRoundOver] == 0;
    if (!live) {
        wake_.Close();
        press_.Close();
    }
    if (it_.rose && live) { // its wake-up
        wake_.Open();
        c[kWakes] += 1;
    }
    Choice(wake_, kWakeMove);
    if (it_.wasGuard && !it_.guard && live) { // after its guard
        press_.Open();
        c[kGuarded] += 1;
    }
    Choice(press_, kGuardedMove);
    if (it_.contact && live && GuardGround(it_.act)) { // its guard
        c[kGuards] += 1;
        if (GuardCrouch(it_.act))
            c[kGuardsCrouch] += 1;
    }
    wake_.Tick();
    press_.Tick();
}

void Counts::Belief(double prior, double shares[kAnswers], bool sight) const
{
    double n = c[kWakes], inv = c[kWakeInvincible];
    double move = std::max(0.0, (double)c[kWakeMove] - inv);
    double away = (double)(float)(c[kWakeJump] + c[kWakeBack]);
    double rev = (prior * kPriorReversal + inv) / (prior + n);
    double mash = (prior * kPriorMash + move) / (prior + n);
    double jump = (prior * kPriorJump + away) / (prior + n);
    double guard = std::max(0.0, 1.0 - rev - mash - jump);
    double g = c[kGuards];
    double crouch = (prior * kPriorCrouch + (double)c[kGuardsCrouch]) / (prior + g);
    if (sight)
        crouch = 1 - kSightStand;
    shares[0] = guard * crouch;
    shares[1] = guard * (1 - crouch);
    shares[2] = rev;
    shares[3] = jump;
    shares[4] = mash;
}

void Counts::PressBelief(double prior, double shares[kAnswers], bool sight) const
{
    // pressplan.PRIOR: what a guarding player does next, the community's.
    const double kReversal = 0.05, kMash = 0.22, kJump = 0.15, kCrouch = 0.8;
    double n = c[kGuarded], inv = c[kGuardedInvincible];
    double move = std::max(0.0, (double)c[kGuardedMove] - inv);
    double away = (double)(float)(c[kGuardedJump] + c[kGuardedBack]);
    double rev = (prior * kReversal + inv) / (prior + n);
    double mash = (prior * kMash + move) / (prior + n);
    double jump = (prior * kJump + away) / (prior + n);
    double guard = std::max(0.0, 1.0 - rev - mash - jump);
    double g = c[kGuards];
    double crouch = (prior * kCrouch + (double)c[kGuardsCrouch]) / (prior + g);
    if (sight)
        crouch = 1 - kSightStand;
    shares[0] = guard * crouch;
    shares[1] = guard * (1 - crouch);
    shares[2] = rev;
    shares[3] = jump;
    shares[4] = mash;
}

// --- MixPlanner ---

MixPlanner::MixPlanner(const Policy* policy, World* world, uint64_t seed)
    : policy_(policy), world_(world), rng_(seed)
{
    in_.assign((size_t)kObsDim + (size_t)policy->history * kInputFeatures, 0.0f);
    probs_.assign(policy->Actions(), 0.0f);
    for (int a = 0; a < policy->Actions(); a++) {
        if (policy->table[a] == kCrouchGuard)
            guard_ = a;
        // (efz_env.actions.encode: 5, 6, 9, 8, 6 + C)
        if (policy->table[a] == 0x00)
            neutral_ = a;
        if (policy->table[a] == 0x01)
            forward_ = a;
        if (policy->table[a] == 0x09)
            upForward_ = a;
        if (policy->table[a] == 0x08)
            up_ = a;
        if (policy->table[a] == 0x41)
            grab_ = a;
    }
    memset(view, 0, sizeof(view));
    for (double& s : shares_)
        s = 0;
}

void MixPlanner::Cancel()
{
    phase_ = kIdle;
    outcome = kNone;
    plays_.clear();
    options_.clear();
    throws_.clear();
    start_.valid = from_.valid = false;
}

void MixPlanner::Finish(Outcome why)
{
    outcome = why;
    phase_ = kDone;
    plays_.clear();
}

bool MixPlanner::Settle()
{
    const Mix& lib = policy_->mix;
    if (phase_ != kPlays || press_ || throw_ || !(lib.ready || lib.meaty > 0 || lib.lead))
        return false;
    int answers = 0;
    for (int r = 0; r < kAnswers; r++)
        answers += counted_[r];
    const size_t done = answers > 0 ? current_ / (size_t)answers : 0; // options played whole
    if (done == 0 || done >= options_.size())
        return false;
    options_.resize(done);
    kinds.resize(done);
    if (entries.size() > done)
        entries.resize(done);
    plays_.resize(done * (size_t)answers);
    partial = true;
    Choose();
    return true;
}

void MixPlanner::Begin(int side, const std::vector<int>& actions, const float* history,
                       uint8_t prev, bool deterministic, const double shares[kAnswers],
                       const float* seen, int think)
{
    Cancel();
    const Mix& lib = policy_->mix;
    press_ = throw_ = false;
    caught = -1;
    tried = 0;
    window_ = lib.window;
    skip_ = lib.skip;
    doubt_ = lib.doubt;
    temperature_ = lib.temperature;
    hitWorth_ = lib.hitWorth;
    hurtWorth_ = lib.hurtWorth;
    sight_ = lib.sight;
    bait_ = lib.bait;
    out_ = lib.out;
    meaty_ = lib.meaty;
    touch_ = lib.touch;
    aligned = 0;
    partial = false;
    from_at_.clear();
    side_ = side;
    actions_ = actions;
    history_.assign(history, history + (size_t)policy_->history * kInputFeatures);
    prev_ = prev;
    deterministic_ = deterministic;
    for (int r = 0; r < kAnswers; r++)
        shares_[r] = shares[r];
    seenGiven_ = seen != nullptr;
    if (seenGiven_)
        seen_.assign(seen, seen + (size_t)(policy_->delay + 1) * kObsDim);
    lead = adv = waited = 0;
    waits_.clear();
    entries.clear();
    kinds.clear();
    worth.clear();
    first.clear();
    expected.clear();
    mix.clear();
    chosen = -1;
    option.clear();
    ms = 0;
    frames = 0;
    cost = 0;
    budget_ = perFrame_ > 0 ? (long)(perFrame_ * (double)(actions.size() + (size_t)std::max(0, think))) : 0;
    world_->Now(&start_);
    prelude.clear();
    if (think > 0)
        Think(think);
    phase_ = kPrelude;
}

// The frames the planner works in, before the plan is played: a crouching guard; with
// oki_lead the inputs of the library's entry whose player was nearest to where the agent
// will be after `actions`, as long before the rising (its move's input not begun by their
// end, so that the entry is still one of the plan's options after them); else with
// oki_walk a walk in from further than that. Looked up on a copy, at once: the Player
// plays them from the next frame on.
void MixPlanner::Think(int think)
{
    const Mix& lib = policy_->mix;
    prelude.assign((size_t)think, guard_);
    if (lib.lead || lib.walk > 0) {
        world_->Enter();
        world_->Save(&real_);
        bool alive = world_->Load(start_);
        for (size_t k = 0; alive && k < actions_.size(); k++) {
            uint8_t input[2];
            input[side_] = ToScreen(policy_->table[actions_[k]], world_->Facing(side_));
            input[1 - side_] = ToScreen(kBack, world_->Facing(1 - side_));
            alive = world_->Step(input) && !world_->Over();
            frames++;
            cost++;
        }
        if (alive) {
            float at[kObsDim], now[kObsDim];
            world_->View(side_, at);
            const double distance = fabs((double)at[kDx]) * 640;
            const bool air = at[kSelfAir] > 0;
            bool found = false;
            if (lib.lead) {
                int rise = -1; // frames from here until the opponent is up
                for (int t = 0; t < kLook; t++) {
                    world_->View(side_, now);
                    if (now[kRoundOver] != 0)
                        break;
                    if (!Down(Rint(now[kOppAct]))) {
                        rise = t;
                        break;
                    }
                    uint8_t input[2];
                    input[side_] = ToScreen(kCrouchGuard, world_->Facing(side_));
                    input[1 - side_] = ToScreen(kCrouchGuard, world_->Facing(1 - side_));
                    if (!world_->Step(input))
                        break;
                    frames++;
                    cost++;
                }
                const int victim = Rint(at[kOppChar]);
                const bool corner = fabs((double)at[kOppX]) > 0.8;
                double best = 0;
                int pick = -1, from = 0;
                for (size_t k = 0; rise >= think + kMinLead && k < lib.entries.size(); k++) {
                    const Mix::Entry& e = lib.entries[k];
                    int j0 = e.rise - rise;
                    if (j0 < 0 || j0 + think > e.moveAt - kMotion || j0 + think >= (int)e.size)
                        continue;
                    double off = fabs((double)lib.dist[e.begin + j0] - distance);
                    if (off > lib.tolerance || (lib.air[e.begin + j0] != 0) != air)
                        continue;
                    off += 6.0 * (e.victim != victim) + 10.0 * (e.corner != corner);
                    if (pick < 0 || off < best) {
                        best = off;
                        pick = (int)k;
                        from = j0;
                    }
                }
                if (pick >= 0) {
                    const Mix::Entry& e = lib.entries[pick];
                    prelude.assign(lib.actions.begin() + e.begin + from,
                                   lib.actions.begin() + e.begin + from + think);
                    found = true;
                }
            }
            if (!found && lib.walk > 0 && !air && forward_ >= 0) {
                int steps = (int)ceil((distance - lib.walk) / Mix::kWalkPace);
                for (int k = 0; k < think && k < steps; k++)
                    prelude[(size_t)k] = forward_;
            }
        }
        world_->Load(real_);
        world_->Leave();
    }
    for (int a : prelude) { // its inputs go on with them
        actions_.push_back(a);
        Push(history_, prev_, policy_->table[a]);
    }
}

// okiplan.Entries.pick.
void MixPlanner::Candidates(const float* now)
{
    const Mix& lib = policy_->mix;
    double distance = fabs((double)now[kDx]) * 640;
    bool air = now[kSelfAir] > 0;
    int victim = Rint(now[kOppChar]);
    bool corner = fabs((double)now[kOppX]) > 0.8;
    std::vector<std::pair<double, int>> order;
    std::vector<int> from(lib.entries.size(), 0);
    for (size_t k = 0; k < lib.entries.size(); k++) {
        const Mix::Entry& e = lib.entries[k];
        int j0 = e.rise - lead; // the entry's step that is now
        if (j0 < 0 || j0 > e.moveAt - kMotion || j0 >= (int)e.size)
            continue;
        double off = fabs((double)lib.dist[e.begin + j0] - distance);
        if (off > lib.tolerance || (lib.air[e.begin + j0] != 0) != air)
            continue;
        from[k] = j0;
        order.push_back(std::make_pair(
            off + 6.0 * (e.victim != victim) + 10.0 * (e.corner != corner), (int)k));
    }
    std::stable_sort(order.begin(), order.end(),
                     [](const std::pair<double, int>& a, const std::pair<double, int>& b) {
                         return a.first < b.first;
                     });
    std::set<std::string> seen;
    std::vector<int> classes;                // in the order of their best
    std::vector<std::vector<int>> by;        // a class's entries, the closest first
    for (const auto& o : order) {
        const Mix::Entry& e = lib.entries[o.second];
        std::string key((const char*)&lib.actions[e.begin + from[o.second]],
                        e.size - from[o.second]);
        if (!seen.insert(key).second)
            continue; // the same inputs from here on
        size_t c = std::find(classes.begin(), classes.end(), e.kind) - classes.begin();
        if (c == classes.size()) {
            classes.push_back(e.kind);
            by.push_back(std::vector<int>());
        }
        if ((int)by[c].size() < lib.perClass)
            by[c].push_back(o.second);
    }
    entries.clear();
    kinds.clear();
    options_.clear();
    for (int rank = 0; rank < lib.perClass; rank++) {
        for (size_t c = 0; c < classes.size(); c++) {
            if (rank < (int)by[c].size() && (int)entries.size() < lib.perPlan) {
                int k = by[c][rank];
                const Mix::Entry& e = lib.entries[k];
                entries.push_back(k);
                kinds.push_back(e.kind);
                from_at_.push_back(from[k]);
                options_.push_back(std::vector<int>(lib.actions.begin() + e.begin + from[k],
                                                    lib.actions.begin() + e.begin + e.size));
            }
        }
    }
    kinds.push_back(kWait);
    options_.push_back(std::vector<int>((size_t)(lead + lib.wait), guard_));
    kinds.push_back(kOwnPlay);
    options_.push_back(std::vector<int>());
}

// The frames until the plan is played, the agent's inputs chosen already; the frames to
// the rising (okiplan's lead); the options and the riser's reversal.
bool MixPlanner::Prelude()
{
    const Mix& lib = policy_->mix;
    const int delay = policy_->delay;
    if (!world_->Load(start_))
        return false;
    float now[kObsDim];
    if (!seenGiven_) {
        world_->View(side_, now);
        seen_.assign((size_t)(delay + 1) * kObsDim, 0.0f);
        for (int k = 0; k <= delay; k++)
            std::copy(now, now + kObsDim, seen_.begin() + (size_t)k * kObsDim);
    }
    for (size_t k = 0; k < actions_.size(); k++) {
        uint8_t input[2];
        input[side_] = ToScreen(policy_->table[actions_[k]], world_->Facing(side_));
        input[1 - side_] = ToScreen(kBack, world_->Facing(1 - side_));
        if (!world_->Step(input) || world_->Over())
            return false;
        frames++;
        cost++;
        if (!seenGiven_) {
            world_->View(side_, now);
            std::copy_backward(seen_.begin(), seen_.end() - kObsDim, seen_.end());
            std::copy(now, now + kObsDim, seen_.begin());
        }
    }
    world_->Save(&from_);
    world_->View(side_, view);
    float theirs[kObsDim];
    world_->View(1 - side_, theirs);
    hp0_[0] = world_->Hp(side_);
    hp0_[1] = world_->Hp(1 - side_);
    stun0_[0] = view[kSelfStun] > 0;
    stun0_[1] = view[kOppStun] > 0;
    thrown0_[0] = Thrown(Rint(view[kSelfAct]));
    thrown0_[1] = Thrown(Rint(view[kOppAct]));
    // The frames until the opponent is up, both holding a crouching guard.
    lead = -1;
    for (int t = 0; t < kLook; t++) {
        world_->View(side_, now);
        if (now[kRoundOver] != 0)
            break;
        if (!Down(Rint(now[kOppAct]))) {
            lead = t;
            break;
        }
        uint8_t input[2];
        input[side_] = ToScreen(kCrouchGuard, world_->Facing(side_));
        input[1 - side_] = ToScreen(kCrouchGuard, world_->Facing(1 - side_));
        if (!world_->Step(input))
            break;
        frames++;
        cost++;
    }
    if (lead < kMinLead) {
        Finish(kNothing);
        return true;
    }
    Candidates(view);
    // A riser with its back to a wall, the agent on the open side: its jump is the way out.
    cornered_ = fabs((double)view[kOppX]) > 0.8 && fabs((double)view[kSelfX]) < fabs((double)view[kOppX]);
    // The riser's reversal: its first wake move its gauges allow.
    schedule_.clear();
    int victim = Rint(view[kOppChar]);
    for (const Mix::Reversal& m : lib.wake) {
        if (m.character != victim)
            continue;
        if (m.needs == 1 && (double)theirs[kOwnGauge] < 1.0 / 3)
            continue;
        if (m.needs == 2 && theirs[kOwnRf] < 0.5 && theirs[kOwnBlue] < 0.5)
            continue;
        schedule_.assign((size_t)std::max(0, lead - 2 - m.press), kCrouchGuard);
        schedule_.insert(schedule_.end(), m.bytes.begin(), m.bytes.end());
        break;
    }
    if (meaty_ > 0 && !entries.empty()) {
        alignAt_ = 0;
        phase_ = kAligns;
    } else {
        Plays();
    }
    return true;
}

// okiplan:4's oki_meaty, an option of the library at a time: played once against a riser
// that guards (by sight, as the 'crouch' answer does) until it first touches the riser;
// if that is more than `meaty` frames after the riser's first free one, the entry is taken
// from that many steps further in instead (the riser up that much sooner in it), where its
// player stood as the agent stands and had not begun its move's input: the same okizeme,
// touching as the riser gets up. False: the copies couldn't be played.
bool MixPlanner::Align()
{
    const Mix& lib = policy_->mix;
    if (alignAt_ >= entries.size()) {
        Plays();
        return true;
    }
    const size_t o = alignAt_++;
    if (!world_->Load(from_))
        return false;
    const std::vector<int>& acts = options_[o];
    float now[kObsDim];
    world_->View(side_, now);
    std::vector<uint8_t> air(1, now[kSelfAir] > 0);
    bool stun[2] = {stun0_[0], stun0_[1]}, thrown[2] = {thrown0_[0], thrown0_[1]};
    int touch = -1;
    for (int t = 0; t < lead + kAlignLook; t++) {
        uint8_t bits = t < (int)acts.size() ? policy_->table[acts[t]] : (uint8_t)kCrouchGuard;
        uint8_t theirs = sight_ > 0 && air[(size_t)std::max(0, t - sight_)] ? kBack : kCrouchGuard;
        int facing[2] = {world_->Facing(0), world_->Facing(1)};
        uint8_t input[2];
        input[side_] = ToScreen(bits, facing[side_]);
        input[1 - side_] = ToScreen(theirs, facing[1 - side_]);
        if (!world_->Step(input))
            return false;
        frames++;
        cost++;
        world_->View(side_, now);
        air.push_back(now[kSelfAir] > 0);
        bool s[2] = {now[kSelfStun] > 0, now[kOppStun] > 0};
        bool th[2] = {Thrown(Rint(now[kSelfAct])), Thrown(Rint(now[kOppAct]))};
        bool mine = (s[0] && !stun[0]) || (th[0] && !thrown[0]);
        bool its = (s[1] && !stun[1]) || (th[1] && !thrown[1]);
        for (int k = 0; k < 2; k++) {
            stun[k] = s[k];
            thrown[k] = th[k];
        }
        if (world_->Over() || (t >= lead - 2 && mine))
            break;
        if (t >= lead - 2 && (its || Guard(Rint(now[kOppAct])))) {
            touch = t - (lead - 1); // 0: on the riser's first free frame
            break;
        }
    }
    if (touch > meaty_) {
        const Mix::Entry& e = lib.entries[entries[o]];
        const int at = from_at_[o] + (touch - meaty_);
        const double distance = fabs((double)view[kDx]) * 640;
        if (at <= e.moveAt - kMotion && at < (int)e.size &&
            fabs((double)lib.dist[e.begin + at] - distance) <= lib.tolerance &&
            (lib.air[e.begin + at] != 0) == (view[kSelfAir] > 0)) {
            from_at_[o] = at;
            options_[o].assign(lib.actions.begin() + e.begin + at, lib.actions.begin() + e.begin + e.size);
            aligned++;
        }
    }
    return true;
}

// Each option against each answer counted (those with a share of skip or more).
void MixPlanner::Plays()
{
    plays_.clear();
    bool any = false;
    for (int r = 0; r < kAnswers; r++)
        any = (counted_[r] = shares_[r] >= skip_) || any;
    for (int r = 0; r < kAnswers && !any; r++)
        counted_[r] = true;
    for (size_t o = 0; o < options_.size(); o++) {
        for (int r = 0; r < kAnswers; r++) {
            if (!counted_[r])
                continue;
            Play p;
            p.option = (int)o;
            p.answer = r;
            plays_.push_back(std::move(p));
        }
    }
    current_ = 0;
    phase_ = kPlays;
}

void MixPlanner::BeginPress(int side, const std::vector<int>& actions, const float* history,
                            uint8_t prev, bool deterministic, const double shares[kAnswers],
                            uint8_t hold)
{
    Begin(side, actions, history, prev, deterministic, shares, nullptr);
    const Press& lib = policy_->press;
    press_ = true;
    hold_ = hold;
    window_ = lib.window;
    skip_ = lib.skip;
    doubt_ = lib.doubt;
    temperature_ = lib.temperature;
    hitWorth_ = lib.hitWorth;
    hurtWorth_ = lib.hurtWorth;
    sight_ = lib.sight;
    bait_ = 0;
    out_ = false;
}

// pressplan.Followups.pick.
void MixPlanner::PressCandidates(const float* now)
{
    const Press& lib = policy_->press;
    double distance = fabs((double)now[kDx]) * 640;
    int victim = Rint(now[kOppChar]);
    bool corner = fabs((double)now[kOppX]) > 0.8;
    std::vector<std::pair<double, int>> order;
    for (size_t k = 0; k < lib.entries.size(); k++) {
        const Press::Entry& e = lib.entries[k];
        double off = fabs((double)e.distance - distance);
        int late = abs(e.adv - adv);
        if (off > lib.tolerance || late > lib.slack)
            continue;
        order.push_back(std::make_pair(
            off + 4.0 * late + 6.0 * (e.victim != victim) + 10.0 * (e.corner != corner), (int)k));
    }
    std::stable_sort(order.begin(), order.end(),
                     [](const std::pair<double, int>& a, const std::pair<double, int>& b) {
                         return a.first < b.first;
                     });
    std::set<std::string> seen;
    std::vector<int> classes;
    std::vector<std::vector<int>> by;
    for (const auto& o : order) {
        const Press::Entry& e = lib.entries[o.second];
        std::string key((const char*)&lib.actions[e.begin], e.size);
        if (!seen.insert(key).second)
            continue;
        size_t c = std::find(classes.begin(), classes.end(), e.kind) - classes.begin();
        if (c == classes.size()) {
            classes.push_back(e.kind);
            by.push_back(std::vector<int>());
        }
        if ((int)by[c].size() < lib.perClass)
            by[c].push_back(o.second);
    }
    entries.clear();
    kinds.clear();
    options_.clear();
    for (int rank = 0; rank < lib.perClass; rank++) {
        for (size_t c = 0; c < classes.size(); c++) {
            if (rank < (int)by[c].size() && (int)entries.size() < lib.perPlan) {
                int k = by[c][rank];
                const Press::Entry& e = lib.entries[k];
                entries.push_back(k);
                kinds.push_back(e.kind);
                options_.push_back(std::vector<int>(lib.actions.begin() + e.begin,
                                                    lib.actions.begin() + e.begin + e.size));
            }
        }
    }
    kinds.push_back(kWait);
    options_.push_back(std::vector<int>((size_t)(lead + lib.wait), guard_));
    kinds.push_back(kOwnPlay);
    options_.push_back(std::vector<int>());
}

void MixPlanner::BeginThrow(int side, const std::vector<int>& actions, const float* history,
                            uint8_t prev, bool deterministic, int near)
{
    const double none[kAnswers] = {0, 0, 0, 0, 0};
    Begin(side, actions, history, prev, deterministic, none, nullptr);
    throw_ = true;
    near_ = near;
}

// airplan.live_throw up to its throws: the agent's inputs until it sees the recovery, the
// frames of the recovery left, and the throws to try (airplan.AirPlanner.throws).
bool MixPlanner::ThrowPrelude()
{
    if (!world_->Load(start_))
        return false;
    float now[kObsDim];
    uint8_t input[2];
    for (size_t k = 0; k < actions_.size(); k++) {
        input[side_] = ToScreen(policy_->table[actions_[k]], world_->Facing(side_));
        input[1 - side_] = 0;
        if (!world_->Step(input)) {
            Finish(kNothing);
            return true;
        }
        frames++;
        cost++;
        world_->View(side_, now);
        if (world_->Over() || now[kRoundOver] != 0 || now[kSelfStun] > 0) {
            Finish(kNothing);
            return true;
        }
    }
    world_->View(side_, now);
    memcpy(view, now, sizeof(view));
    if (neutral_ < 0 || forward_ < 0 || upForward_ < 0 || up_ < 0 || grab_ < 0 ||
        fabs((double)now[kDx]) * 640 > near_ || !(now[kOppAir] > 0) || now[kOppStun] > 0 ||
        Thrown(Rint(now[kOppAct]))) {
        Finish(kNothing);
        return true;
    }
    bool air = now[kSelfAir] > 0;
    world_->Save(&from_);
    // The frames until the opponent is out of its recovery, nobody pressing anything.
    lead = -1;
    for (int t = 0; t < kThrowLook; t++) {
        world_->View(side_, now);
        if (!Recovery(Rint(now[kOppAct]))) {
            lead = t;
            break;
        }
        input[0] = input[1] = 0;
        if (!world_->Step(input) || world_->Over())
            break;
        frames++;
        cost++;
    }
    if (lead < kThrowMinLead) {
        Finish(kNothing);
        return true;
    }
    throws_.clear();
    auto add = [&](std::initializer_list<int> head, int action, int count) {
        std::vector<int> q(head);
        q.insert(q.end(), (size_t)std::max(0, count), action);
        q.push_back(grab_);
        q.push_back(grab_);
        throws_.push_back(q);
    };
    for (int d = 0; d < std::min(lead, (int)kThrowSpan); d += 2) {
        if (air) {
            add({}, forward_, d);
            if (d >= 4) {
                add({neutral_, upForward_}, forward_, d - 2);
                add({forward_, neutral_, forward_}, forward_, d - 3);
            }
        } else if (d >= 4) {
            add({}, upForward_, d);
            add({}, up_, d);
        }
    }
    tried = (int)throws_.size();
    if (throws_.empty()) {
        Finish(kNothing);
        return true;
    }
    throwAt_ = 0;
    best_ = -1;
    caught = -1;
    phase_ = kThrows;
    return true;
}

// One of the throws on a copy, to the frame it catches or the recovery's end
// (airplan.sure_throw); after the last, the one that catches soonest (then the shortest,
// then the first) is the plan. False: the copy couldn't be played.
bool MixPlanner::ThrowRun()
{
    if (!world_->Load(from_))
        return false;
    const std::vector<int>& q = throws_[throwAt_];
    float now[kObsDim];
    for (int t = 0; t <= lead; t++) {
        if (best_ >= 0 && t > caught)
            break; // (it could not catch sooner than the one found)
        uint8_t input[2];
        int action = t < (int)q.size() ? q[t] : neutral_;
        input[side_] = ToScreen(policy_->table[action], world_->Facing(side_));
        input[1 - side_] = 0;
        if (!world_->Step(input))
            break;
        frames++;
        cost++;
        world_->View(side_, now);
        if (Thrown(Rint(now[kOppAct]))) {
            bool better = best_ < 0 || t < caught ||
                (t == caught && q.size() < throws_[(size_t)best_].size());
            if (better) {
                best_ = (int)throwAt_;
                caught = t;
            }
            break;
        }
    }
    if (++throwAt_ == throws_.size()) {
        if (best_ < 0) {
            Finish(kNothing);
        } else {
            option = throws_[(size_t)best_];
            chosen = best_;
            Finish(kPlanned);
        }
    }
    return true;
}

// pressplan.live_plan: the frames until the agent sees the guard, its inputs chosen
// already, the opponent holding its guard; a crouching guard until the agent is free; the
// frames of guard the opponent has left (pressplan's lead) and the options.
bool MixPlanner::PressPrelude()
{
    const Press& lib = policy_->press;
    const int delay = policy_->delay;
    if (!world_->Load(start_))
        return false;
    float now[kObsDim];
    world_->View(side_, now);
    seen_.assign((size_t)(delay + 1) * kObsDim, 0.0f);
    for (int k = 0; k <= delay; k++)
        std::copy(now, now + kObsDim, seen_.begin() + (size_t)k * kObsDim);
    int freeFor = 0;
    // A frame of the agent's `action`; false: the round over, or a hit either way.
    auto step = [&](int action) {
        uint8_t input[2];
        input[side_] = ToScreen(policy_->table[action], world_->Facing(side_));
        input[1 - side_] = ToScreen(hold_, world_->Facing(1 - side_));
        if (!world_->Step(input))
            return false;
        frames++;
        cost++;
        world_->View(side_, now);
        if (world_->Over() || now[kRoundOver] != 0 || now[kSelfStun] > 0 || now[kOppStun] > 0)
            return false;
        Push(history_, prev_, policy_->table[action]);
        std::copy_backward(seen_.begin(), seen_.end() - kObsDim, seen_.end());
        std::copy(now, now + kObsDim, seen_.begin());
        freeFor = Guard(Rint(now[kOppAct])) ? 0 : freeFor + 1;
        return true;
    };
    // (history_ and prev_: as they are before `actions`, each input pushed as it is played)
    for (size_t k = 0; k < actions_.size(); k++) {
        if (!step(actions_[k])) {
            Finish(kNothing);
            return true;
        }
    }
    memcpy(view, now, sizeof(view));
    waits_.clear();
    auto busy = [&]() {
        int a = Rint(now[kSelfAct]);
        bool free = (a >= 0 && a <= 9) || a == 0xe || a == 0xf || a == 0x10; // tactics.FREE
        return !free || now[kSelfAir] > 0;
    };
    while (busy()) {
        if ((int)waits_.size() >= lib.maxWait || !step(guard_)) {
            Finish(kNothing);
            return true;
        }
        waits_.push_back(guard_);
    }
    waited = (int)waits_.size();
    if (now[kOppAir] > 0 || fabs((double)now[kDx]) * 640 > lib.near || freeFor > kFreeLong ||
        Down(Rint(now[kOppAct]))) {
        Finish(kNothing);
        return true;
    }
    world_->Save(&from_);
    float mine[kObsDim], theirs[kObsDim];
    memcpy(mine, now, sizeof(mine));
    world_->View(1 - side_, theirs);
    hp0_[0] = world_->Hp(side_);
    hp0_[1] = world_->Hp(1 - side_);
    stun0_[0] = mine[kSelfStun] > 0;
    stun0_[1] = mine[kOppStun] > 0;
    thrown0_[0] = Thrown(Rint(mine[kSelfAct]));
    thrown0_[1] = Thrown(Rint(mine[kOppAct]));
    // The frames until the opponent's guard is over, both holding a crouching guard.
    lead = -1;
    for (int t = 0; t < kPressLook; t++) {
        world_->View(side_, now);
        if (!Guard(Rint(now[kOppAct]))) {
            lead = t;
            break;
        }
        uint8_t input[2];
        input[side_] = ToScreen(kCrouchGuard, world_->Facing(side_));
        input[1 - side_] = ToScreen(kCrouchGuard, world_->Facing(1 - side_));
        if (!world_->Step(input) || world_->Over())
            break;
        frames++;
        cost++;
    }
    if (lead < 0) {
        Finish(kNothing);
        return true;
    }
    adv = lead > 0 ? lead : 1 - std::max(1, freeFor);
    PressCandidates(mine);
    // The guarding player's reversal: its fastest invincible move its gauges allow, the
    // motion input so that its button lands on the first frame its guard is over.
    schedule_.clear();
    int victim = Rint(mine[kOppChar]);
    for (const Mix::Reversal& m : lib.reversals) {
        if (m.character != victim)
            continue;
        if (m.needs == 1 && (double)theirs[kOwnGauge] < 1.0 / 3)
            continue;
        if (m.needs == 2 && theirs[kOwnRf] < 0.5 && theirs[kOwnBlue] < 0.5)
            continue;
        schedule_.assign((size_t)std::max(0, lead - m.press), kCrouchGuard);
        schedule_.insert(schedule_.end(), m.bytes.begin(), m.bytes.end());
        break;
    }
    Plays();
    return true;
}

// An option against an answer, frame by frame (okiplan's tryout); true once it is over.
bool MixPlanner::Run(Play& p, Clock::time_point deadline)
{
    const int delay = policy_->delay;
    const std::vector<int>& acts = options_[p.option];
    const bool own = kinds[p.option] == kOwnPlay;
    if (!p.started) {
        p.started = true;
        for (int k = 0; k < 2; k++) {
            p.stun[k] = stun0_[k];
            p.thrown[k] = thrown0_[k];
            p.hp[k] = hp0_[k];
        }
        if (own) {
            p.delayed = seen_;
            p.history = history_;
            p.prev = prev_;
        }
        if (sight_ > 0) { // what the opponent has seen of the agent so far: as it is now
            float at[kObsDim];
            world_->View(side_, at);
            p.air.assign(1, at[kSelfAir] > 0);
        }
    }
    const int total = lead + window_;
    float now[kObsDim];
    while (p.t < total) {
        if (Clock::now() >= deadline || (!press_ && !throw_ && budget_ > 0 && cost >= budget_))
            return false;
        uint8_t bits = kCrouchGuard;
        if (p.t < (int)acts.size()) {
            bits = policy_->table[acts[p.t]];
        } else if (own) { // as late as the player sees the game
            std::copy(p.delayed.begin() + (size_t)delay * kObsDim,
                      p.delayed.begin() + (size_t)(delay + 1) * kObsDim, in_.begin());
            std::copy(p.history.begin(), p.history.end(), in_.begin() + kObsDim);
            policy_->LogProbs(in_.data(), probs_.data());
            cost += ownCost_ - 1; // (the network's decision, in frames' worth)
            int n = policy_->Actions(), action = n - 1;
            if (deterministic_) {
                action = (int)(std::max_element(probs_.begin(), probs_.begin() + n) - probs_.begin());
            } else {
                double u = std::uniform_real_distribution<double>(0.0, 1.0)(rng_), sum = 0;
                for (int a = 0; a < n; a++) {
                    sum += exp((double)probs_[a]);
                    if (u < sum) {
                        action = a;
                        break;
                    }
                }
            }
            bits = policy_->table[action];
        }
        uint8_t theirs = kCrouchGuard;
        if (p.answer == 1)
            theirs = kBack;
        else if (p.answer == 0 && sight_ > 0 && p.air[(size_t)std::max(0, p.t - sight_)])
            theirs = kBack; // the guard by sight, `sight` frames late
        else if (p.answer == 2 && p.t < (int)schedule_.size())
            theirs = schedule_[p.t];
        else if (p.answer == 3 && p.t >= lead - 2) {
            // Out of a corner: over the agent, a second jump at the top of the first, then
            // forward held (as people leave, and advantages.py's escape).
            int k = p.t - lead;
            theirs = !(out_ && cornered_) ? kUpBack
                     : k < kOutAgain ? kUpForward
                     : k == kOutAgain ? kNeutral
                     : k < kOutAgain + 4 ? kUpForward : kForward;
        }
        else if (p.answer == 4 && p.t >= lead - 1)
            theirs = p.t % 2 == 0 ? kDownA : kDown;
        int facing[2] = {world_->Facing(0), world_->Facing(1)};
        uint8_t input[2];
        input[side_] = ToScreen(bits, facing[side_]);
        input[1 - side_] = ToScreen(theirs, facing[1 - side_]);
        if (!world_->Step(input))
            return true;
        frames++;
        cost++;
        world_->View(side_, now);
        if (sight_ > 0)
            p.air.push_back(now[kSelfAir] > 0);
        if (p.t >= lead - 2 && Rint(now[kOppAct]) >= kFirstOwn)
            p.moved = true;
        if (p.t >= lead - 2 && GuardGround(Rint(now[kOppAct])))
            p.touched = true;
        if (own) {
            Push(p.history, p.prev, ToScreen(world_->Read(side_), facing[side_]));
            std::copy_backward(p.delayed.begin(), p.delayed.end() - kObsDim, p.delayed.end());
            std::copy(now, now + kObsDim, p.delayed.begin());
        }
        bool stun[2] = {now[kSelfStun] > 0, now[kOppStun] > 0};
        bool thrown[2] = {Thrown(Rint(now[kSelfAct])), Thrown(Rint(now[kOppAct]))};
        bool began[2];
        for (int k = 0; k < 2; k++) {
            began[k] = (stun[k] && !p.stun[k]) || (thrown[k] && !p.thrown[k]);
            p.stun[k] = stun[k];
            p.thrown[k] = thrown[k];
        }
        if (p.t >= lead - 2 && p.first == 0) // (before: the knockdown's own reactions)
            p.first = began[1] ? 1 : began[0] ? -1 : 0;
        p.hp[0] = world_->Hp(side_);
        p.hp[1] = world_->Hp(1 - side_);
        p.t++;
        if (world_->Over())
            return true;
    }
    return true;
}

std::vector<double> MixPlanner::Maximin(const std::vector<double>& worth, int options, int rounds)
{
    const int O = options, R = O > 0 ? (int)worth.size() / O : 0;
    std::vector<double> regretP(O, 0.0), regretQ(R, 0.0), total(O, 0.0), p(O), q(R), rows(O), cols(R);
    for (int it = 0; it < rounds; it++) {
        double sp = 0, sq = 0;
        for (int o = 0; o < O; o++)
            sp += p[o] = std::max(regretP[o], 0.0);
        for (int o = 0; o < O; o++)
            p[o] = sp > 0 ? p[o] / sp : 1.0 / O;
        for (int r = 0; r < R; r++)
            sq += q[r] = std::max(regretQ[r], 0.0);
        for (int r = 0; r < R; r++)
            q[r] = sq > 0 ? q[r] / sq : 1.0 / R;
        for (int o = 0; o < O; o++)
            total[o] += p[o];
        double pr = 0, qc = 0;
        for (int o = 0; o < O; o++) {
            rows[o] = 0;
            for (int r = 0; r < R; r++)
                rows[o] += worth[(size_t)o * R + r] * q[r];
            pr += p[o] * rows[o];
        }
        for (int r = 0; r < R; r++) {
            cols[r] = 0;
            for (int o = 0; o < O; o++)
                cols[r] += p[o] * worth[(size_t)o * R + r];
            qc += q[r] * cols[r];
        }
        for (int o = 0; o < O; o++)
            regretP[o] += rows[o] - pr;
        for (int r = 0; r < R; r++)
            regretQ[r] += qc - cols[r]; // (the column wants the row's gain small)
    }
    double sum = 0;
    for (double x : total)
        sum += x;
    for (double& x : total)
        x /= sum;
    return total;
}

void MixPlanner::Choose()
{
    const int O = (int)options_.size();
    worth.assign((size_t)O * kAnswers, 0.0);
    first.assign((size_t)O * kAnswers, 0);
    expected.assign(O, 0.0);
    for (const Play& p : plays_) {
        double dealt = std::max(hp0_[1] - p.hp[1], 0), taken = std::max(hp0_[0] - p.hp[0], 0);
        double w = (p.first > 0 ? std::max(dealt, hitWorth_) : dealt) -
                   (p.first < 0 ? std::max(taken, hurtWorth_) : taken);
        if (bait_ > 0 && p.answer == 2 && p.moved && p.first == 0)
            w += bait_; // its reversal came out and missed: the punish
        if (touch_ > 0 && !press_ && p.touched && p.first == 0)
            w += touch_; // guarded, and nobody hit: the turn is still the agent's
        worth[(size_t)p.option * kAnswers + p.answer] = w;
        first[(size_t)p.option * kAnswers + p.answer] = p.first;
    }
    double counted = 0;
    int R = 0;
    for (int r = 0; r < kAnswers; r++) {
        if (counted_[r]) {
            counted += shares_[r];
            R++;
        }
    }
    for (int o = 0; o < O; o++) {
        for (int r = 0; r < kAnswers; r++) {
            if (counted_[r])
                expected[o] += worth[(size_t)o * kAnswers + r] * (shares_[r] / counted);
        }
    }
    if (doubt_ > 0) { // the shares may be wrong by `doubt`, the worst way for the mix
        std::vector<double> game;
        game.reserve((size_t)O * R);
        for (int o = 0; o < O; o++) {
            for (int r = 0; r < kAnswers; r++) {
                if (counted_[r])
                    game.push_back((1 - doubt_) * expected[o] +
                                   doubt_ * worth[(size_t)o * kAnswers + r]);
            }
        }
        mix = Maximin(game, O);
    } else {
        double top = *std::max_element(expected.begin(), expected.end()), sum = 0;
        mix.assign(O, 0.0);
        for (int o = 0; o < O; o++)
            sum += mix[o] = exp((expected[o] - top) / temperature_);
        for (double& x : mix)
            x /= sum;
    }
    double sum = 0;
    for (double x : mix)
        sum += x;
    double u = std::uniform_real_distribution<double>(0.0, 1.0)(rng_) * sum, run = 0;
    chosen = O - 1;
    for (int o = 0; o < O; o++) {
        run += mix[o];
        if (u < run) {
            chosen = o;
            break;
        }
    }
    option = waits_; // (the pressure's guard until it is free; the okizeme's: none)
    if (kinds[chosen] != kOwnPlay)
        option.insert(option.end(), options_[chosen].begin(), options_[chosen].end());
    Finish(kPlanned);
}

bool MixPlanner::Work(Clock::time_point deadline)
{
    if (!Busy())
        return phase_ == kDone;
    Clock::time_point t0 = Clock::now();
    world_->Enter();
    world_->Save(&real_);
    bool apart = false;
    if (phase_ == kPrelude && !(throw_ ? ThrowPrelude() : press_ ? PressPrelude() : Prelude()))
        apart = true;
    while (!apart && phase_ == kThrows && Clock::now() < deadline) {
        if (!ThrowRun())
            apart = true;
    }
    const bool okizeme = !press_ && !throw_; // (the budget is the okizeme's plan's)
    while (!apart && phase_ == kAligns && Clock::now() < deadline &&
           !(okizeme && budget_ > 0 && cost >= budget_)) {
        if (!Align())
            apart = true;
    }
    while (!apart && phase_ == kPlays && Clock::now() < deadline &&
           !(okizeme && budget_ > 0 && cost >= budget_)) {
        Play& p = plays_[current_];
        bool loaded = p.started && p.state.valid ? world_->Load(p.state) : world_->Load(from_);
        if (!loaded) {
            apart = true;
            break;
        }
        if (!Run(p, deadline)) {
            world_->Save(&p.state);
            break;
        }
        p.state = Snapshot();
        if (++current_ == plays_.size())
            Choose();
    }
    world_->Load(real_);
    world_->Leave();
    if (apart)
        Finish(kApart);
    ms += std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    return phase_ == kDone;
}

} // namespace agent
} // namespace efz
