// AI Girls Battle's spacing, defence and short input scripts adapted to EFZ.
// Distances are character origins in pixels. Times are 64 Hz frames.
#include <algorithm>
#include <cstdlib>
#include "agent/neutral.h"
#include "agent/observe.h"
#include "efz.h"

namespace efz::agent {
namespace {

enum Input { F = 1, Back = 2, Down = 4, Up = 8, A = 16, B = 32, C = 64 };
enum DashType { Run, Rise, Hop, StepDash };
enum Cost { Free, RF, Bar, TwoBars, ThreeBars };

struct Reversal {
    uint8_t command;
    Cost cost;
    int wake; // frame to arm a reversal during 0x60
};

struct Poke {
    int touch, reach;
};

struct Style {
    DashType dash;
    int antiAir;
    uint8_t shot;
    Reversal first, second;
    Poke pokes[7]; // 5A, 2A, close 5B, 2B, 2C, far 5B, 5C
    int farAt;
};

// CharacterName order. Contact against crouching Ayu and jump intercepts
// from motions.py, plus far 5B (0xca) and 5C (0xcb) probed separately.
// Only reversals that won both the RG pressure test and >= 80% of
// the wake-up tests. Costs checked separately against each StartCommand.
// Missing entries mean skip this option, including on resource depletion.
constexpr Style styles[] = {
    {Run, Down | B, 0, {kCmd623A, Free, 15}, {}, // nanase
     {{5, 86}, {7, 105}, {8, 63}, {14, 107}, {20, 147}, {13, 116}, {26, 160}}, 70},
    {Rise, Down | B, 0, {kCmd623C, RF, 20}, {CAyu::kCmd641236A, Bar, 20}, // ayu
     {{4, 56}, {4, 42}, {5, 68}, {}, {14, 95}, {7, 100}, {7, 83}}, 70},
    {Hop, C, kCmd236B, {CMai::kCmd412C, RF, 22}, {CMai::kCmd236236A, Bar, 21}, // mai
     {{4, 51}, {5, 56}, {5, 56}, {10, 108}, {13, 156}, {10, 88}, {12, 108}}, 70},
    {Run, C, kCmd214A, {kCmd623C, RF, 15}, {CMakoto::kCmd641236B, TwoBars, 15}, // makoto
     {{5, 44}, {4, 42}, {5, 57}, {6, 65}, {30, 147}, {10, 103}, {21, 160}}, 70},
    {Run, C, kCmd236B, {kCmd623C, RF, 16}, {}, // akane
     {{4, 40}, {5, 57}, {7, 69}, {16, 105}, {10, 118}, {7, 95}, {10, 118}}, 70},
    {Rise, C, 0, {kCmd623C, RF, 38}, {}, // mayu
     {{4, 49}, {4, 46}, {29, 92}, {20, 97}, {21, 133}, {14, 82}, {11, 98}}, 70},
    {Run, C, kCmd236A, {kCmd623C, RF, 12}, {CNagamori::kCmd236236B, TwoBars, 11}, // nagamori
     {{4, 49}, {4, 40}, {7, 60}, {8, 60}, {7, 75}, {10, 124}, {10, 91}}, 70},
    {Run, C, kCmd236A, {kCmd214C, RF, 19}, {}, // misaki
     {{6, 49}, {5, 61}, {7, 51}, {7, 75}, {23, 160}, {11, 107}, {12, 66}}, 70},
    {Run, C, kCmd214A, {kCmd623C, RF, 19}, {CShiori::kCmd641236A, Bar, 19}, // shiori
     {{6, 65}, {4, 46}, {5, 63}, {5, 52}, {11, 78}, {9, 95}, {12, 82}}, 70},
    {Rise, Down | C, kCmd236B, {kCmd623C, RF, 19}, {CSayuri::kCmd21436B, TwoBars, 18}, // sayuri
     {{4, 63}, {4, 55}, {6, 65}, {7, 101}, {9, 63}, {8, 86}, {16, 126}}, 70},
    {Rise, B, kCmd236B, {kCmd623C, RF, 16}, {}, // nayuki
     {{5, 53}, {4, 59}, {9, 78}, {10, 86}, {15, 64}, {34, 154}, {16, 160}}, 80},
    {Run, Down | B, 0, {kCmd623C, RF, 25}, {CMio::kCmd214214A, Bar, 24}, // mio
     {{6, 71}, {4, 55}, {5, 57}, {7, 82}, {22, 90}, {7, 86}, {14, 108}}, 70},
    {Run, Down | C, 0, {kCmd623C, RF, 15}, {CEXNanase::kCmd236236B, TwoBars, 14}, // exnanase
     {{4, 62}, {4, 65}, {6, 46}, {9, 108}, {10, 81}, {6, 82}, {16, 98}}, 50},
    {StepDash, Down | B, 0, {kCmd623C, RF, 19}, {CKaori::kCmd236236A, Bar, 18}, // kaori
     {{4, 51}, {4, 54}, {6, 47}, {7, 54}, {10, 77}, {7, 81}, {10, 97}}, 50},
    {Run, C, kCmd214B, {CIkumi::kCmd4123641236C, ThreeBars, 19}, {}, // ikumi
     {{4, 37}, {4, 56}, {6, 54}, {7, 92}, {25, 148}, {9, 83}, {16, 107}}, 70},
    {Run, C, 0, {kCmd623A, Free, 20}, {}, // mishio
     {{6, 91}, {4, 49}, {7, 89}, {12, 91}, {12, 111}, {7, 136}, {9, 76}}, 90},
    {Rise, B, kCmd236A, {kCmd623B, Free, 25}, {}, // akiko
     {{4, 49}, {4, 59}, {6, 66}, {8, 71}, {12, 85}, {9, 83}, {19, 66}}, 70},
    {Run, C, 0, {kCmd623C, RF, 26}, {CNayukiB::kCmd236236B, TwoBars, 25}, // nayukib
     {{7, 65}, {5, 55}, {36, 114}, {6, 78}, {26, 144}, {18, 99}, {8, 94}}, 70},
    {Run, Down | C, CMizukaB::kCmd41236A, {kCmd623C, RF, 15}, {kCmd623B, Free, 15}, // mizukab
     {{5, 56}, {4, 59}, {7, 59}, {7, 102}, {32, 150}, {8, 102}, {10, 90}}, 70},
    {Rise, C, kCmd214B, {kCmd623A, Free, 43}, {}, // kanna
     {{4, 68}, {4, 68}, {8, 109}, {9, 131}, {}, {11, 119}, {15, 148}}, 110},
    {Run, C, kCmd214B, {kCmd236D, RF, 27}, {}, // kano
     {{6, 53}, {5, 80}, {7, 70}, {8, 95}, {8, 60}, {9, 124}, {15, 115}}, 70},
    {Run, C, 0, {}, {}, // minagi
     {{5, 59}, {5, 57}, {6, 48}, {6, 46}, {8, 86}, {9, 124}, {10, 102}}, 50},
    {Rise, B, kCmd236B, {kCmd623C, RF, 16}, {}, // nayuki2
     {{5, 53}, {4, 59}, {9, 78}, {10, 86}, {15, 64}, {34, 154}, {16, 160}}, 80},
    {Rise, C, CMisuzu::kCmd421A, {kCmd623C, RF, 18}, {}, // misuzu
     {{4, 64}, {4, 51}, {8, 51}, {8, 73}, {10, 95}, {9, 126}, {12, 131}}, 70},
    {Run, B, CMizuka::kCmd41236A, {kCmd623A, Free, 15}, {}, // mizuka
     {{5, 71}, {4, 75}, {7, 64}, {8, 126}, {22, 160}, {9, 126}, {12, 90}}, 70},
};

static_assert(sizeof(styles) / sizeof(styles[0]) == kCharacters);

struct Skill {
    int think, jitter, reaction, guard, precise, punish, reversal;
};
constexpr Skill levels[] = {
    {18, 15, 8, 30, 0, 25, 0},
    {7, 6, 5, 78, 0, 75, 12},
    {4, 5, 3, 88, 0, 100, 30},
    {2, 3, 1, 97, 65, 100, 55},
};

const Reversal* Available(const Style& s, const Exchange& e)
{
    if (e.seal >= 2 || !e.specialReady)
        return nullptr;
    for (auto r : {&s.first, &s.second}) {
        if (r->command && (r->cost == Free || (r->cost == RF && e.rf) ||
                           (r->cost >= Bar && e.power >= (r->cost - Bar + 1) * 1000)))
            return r;
    }
    return nullptr;
}

bool RG(int action) { return action >= 0xa8 && action <= 0xaa; }
bool Guarding(int action) { return (action >= 0x96 && action <= 0x9c) || RG(action); }
bool Knockdown(int action) { return action >= 0x60 && action <= 0x63; }
bool Running(int action, int character)
{
    return action == 0xa3 || (styles[character].dash == StepDash && action == 0xfa);
}

// Pick an opener that can touch before recovery ends. Prefer a medium confirm
// over a light one when there is time. A sweep commits for much longer.
int Opener(const Style& s, int distance, int frames, bool low, int closing = 0)
{
    constexpr int inputs[] = {A, Down | A, B, Down | B, Down | C, B, C};
    int best = 0, score = -1000;
    for (int i = 0; i < 7; ++i) {
        if ((i == 2 && distance >= s.farAt) || (i == 5 && distance < s.farAt))
            continue;
        const Poke& p = s.pokes[i];
        int gap = distance - closing * std::min(p.touch, 5);
        if (!p.touch || p.reach < gap || p.touch > frames)
            continue;
        int value = (inputs[i] & B ? 6 : 0) + (low && (inputs[i] & Down) ? 5 : 0) - p.touch;
        if (value > score) {
            score = value;
            best = inputs[i];
        }
    }
    return best;
}

int Range(const Style& s)
{
    int reach = 0;
    for (auto p : s.pokes)
        if (p.touch <= 12)
            reach = std::max(reach, p.reach);
    return reach;
}

} // namespace

Neutral::Neutral(int character, int opponent, int level, uint32_t seed)
    : id(character), other(opponent), skill(std::clamp(level, 1, 4) - 1), rng(seed ? seed : 1)
{
}

void Neutral::Reset()
{
    last = previousFoe = -1;
    think = hold = dash = slip = guardPlan = shotWait = 0;
    reverse = punish = false;
    command = buffered = 0;
    lastGuard = Back | Down;
}

int Neutral::Roll(int n)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return int(rng % n);
}

bool Neutral::Chance(int percent) { return Roll(100) < percent; }

int Neutral::Hold(int input, int frames)
{
    hold = input;
    think = frames - 1;
    return input;
}

int Neutral::Dash(const Exchange& e, int direction, int frames)
{
    ++stats.dashes;
    dashDir = direction;
    // The parser wants 5,6,5,6 even when we were already walking.
    dash = frames;
    taps = e.heldHorizontal ? 2 : 1;
    think = 0;
    return e.heldHorizontal ? 0 : direction;
}

int Neutral::Guard(const Exchange& e)
{
    const Skill& l = levels[skill];
    const int contact = std::min(e.shot, e.strike);
    bool projectile = e.shot < e.strike;
    if (contact > 14 || (!projectile && seen < l.reaction))
        return -1;
    if (!guardPlan)
        guardPlan = Chance(l.precise) ? 2 : Chance(l.guard) ? 1 : -1;
    if (guardPlan < 0)
        return -1;
    int mask = projectile ? e.shotMask : e.guardMask;
    if (!mask && !e.height && e.seal < 3)
        return Up | F;
    int guard = Back;
    if (!e.height && (mask & 2))
        guard |= Down;
    // A fresh horizontal edge arms RG. Keep an active window and never open
    // a gap at contact or in blockstun. Re-evaluate when a faster shot arrives.
    if (guardPlan == 2 && e.rgWindow <= 3 && !Guarding(e.self) && contact >= 2 &&
        (contact > 3 || e.heldHorizontal))
        return guard & Down;
    lastGuard = guard;
    return guard;
}

int Neutral::KaoriStep(const Exchange& e)
{
    const int contact = std::min(e.strike, e.shot);
    if (e.self == 0xfa || e.self == 0xfb) {
        dash = think = slip = 0;
        // kDashStep and kBackdashStep lower the hurtbox to 20 px on
        // animation frames 2..5. Starting a follow-up raises it again.
        if (e.stepFrame < 5)
            return 0;
        if (e.stepFrame > 6)
            return -1;
        if (e.stepFrame == 5 && e.stepClear && contact <= 3)
            return 0;
        if (e.invulnerable || e.otherHeight > 80)
            return 0;
        // A converts more reliably. Give the step time to close before
        // reaching with B at the end of the follow-up window.
        if (e.distance <= 64)
            return A;
        return e.stepFrame == 6 && e.distance <= 88 ? B : 0;
    }
    // The second forward press starts a four-frame vulnerable startup.
    // Count both taps and a potential initial release against the deadline.
    int lead = slip ? slip - 1 : 2 + int(e.heldHorizontal);
    if (e.seal || e.height || e.self > 3 || !e.stepClear || contact < lead + 4 ||
        contact > lead + 12 || e.distance > 165) {
        slip = 0;
        return -1;
    }
    if (!slip) {
        if (skill < 2 || (e.strike <= e.shot && seen < levels[skill].reaction))
            return -1;
        ++stats.dashes;
        dash = think = 0;
        slip = lead + 1;
    }
    return --slip % 2 ? 0 : F;
}

int Neutral::Air(const Exchange& e)
{
    if (e.otherHeight && std::abs(e.height - e.otherHeight) < 42 && e.distance < 58 &&
        !e.protectedThrow && !Guarding(e.foe) && !e.invulnerable)
        return F | C;
    int dx = e.distance - 4 * e.closing;
    int dy = e.height - e.otherHeight - 4 * (e.fall - e.otherFall);
    if (!e.invulnerable && dx < 79 && dy < 77 && dy > -48 &&
        (e.otherHeight || e.fall >= 0 || Running(e.self, id)))
        return dx < 42 ? A : (e.otherHeight ? B : C);
    if (e.airDash && e.height > 42 && e.self < 0x32 && e.fall >= 0 && e.distance > 110 &&
        !e.invulnerable && Chance(45))
        return Dash(e, F, 3);
    return Hold(e.distance < 105 ? Back : 0, 3);
}

int Neutral::Ground(const Exchange& e)
{
    const auto& s = styles[id];
    const auto& l = levels[skill];
    int d = e.distance, reach = Range(s);
    int next = l.think + Roll(l.jitter);
    bool corner = e.room < 58;
    bool advance = e.hpLead < -900 || e.cover || corner;
    bool canDash = !e.seal && !Running(e.self, id);
    if (e.otherHeight) {
        // A rising 66 has a ground startup. Intercept its flight, and avoid
        // committing to a low check against it even before it leaves the floor.
        int landing = d - e.closing * 6;
        int height = e.otherHeight - e.otherFall * 6;
        if (!e.invulnerable && landing < 88 && landing > -14 && height < 135 &&
            (e.otherFall >= 0 || Running(e.foe, other)) && seen >= l.reaction) {
            ++stats.antiAir;
            return height < 45 && landing < 42 ? A : s.antiAir;
        }
        if (d < 60 && e.otherHeight > 120 && e.otherFall <= 0)
            return Hold(F, 5); // walk under
        return Hold(d < 125 ? Back : F, next);
    }
    if (Knockdown(e.foe)) {
        if (d > reach + 58 && canDash && s.dash == Run && !e.wakeIn)
            return Dash(e, F, 9);
        if (d > reach - 10)
            return Hold(F, 3);
        if (e.wakeIn && e.wakeIn <= 6) {
            int poke = Opener(s, d, e.wakeIn + 2, true);
            if (poke && Chance(60))
                return poke;
            return Hold(Back | Down, 9);
        }
        return Hold(Down, 2);
    }
    if (e.invulnerable || RG(e.foe))
        return Hold(Back | Down, 3);

    bool rising = Running(e.foe, other) && styles[other].dash == Rise;
    if (rising && d < 124) {
        ++stats.antiAir;
        return s.antiAir;
    }
    if (d < 29 && !e.protectedThrow && !Guarding(e.foe) && e.foe < 0x32 &&
        Chance(28 + guardHabit * 6))
        return F | C;
    if (d < 51 && guardHabit >= 4 && e.foe < 4 && e.closing >= 0 && Chance(42))
        return Hold(F, 4);
    int budget = e.foe >= 0xc8 || e.closing >= 4 ? 6 : e.cover ? 18 : 12;
    int poke = Opener(s, d, budget, Chance(45), std::clamp(e.closing, -3, 6));
    if (poke && (advance || e.closing > 0 || d < 49 || Chance(72)))
        return poke;

    // A short retreat just outside their fast normals invites a whiff. Don't
    // back into the corner or give up space when behind on life.
    if (!advance && d < Range(styles[other]) + 18 && e.room > 85 &&
        Chance(28 + rushHabit * 3 + (e.hpLead > 900 ? 15 : 0))) {
        if (canDash && d < 60 && Chance(32))
            return Dash(e, Back, 2);
        return Hold(Back, next + 2);
    }
    if (!e.cover && d > 148 && s.shot && e.shotReady && e.cancellable && e.seal < 2 &&
        !shotWait && e.closing < 4 && Chance(advance ? 18 : 46)) {
        shotWait = 84;
        command = s.shot;
        return 0;
    }
    if (d > reach + 28 && canDash && Chance(advance ? 80 : 52)) {
        if (s.dash == Run)
            return Dash(e, F, std::clamp((d - reach) / 6, 4, 16));
        if (s.dash == StepDash || s.dash == Hop)
            return Dash(e, F, 3);
        // Diagonal 66 commits to an airborne approach. Walk if the opponent
        // is rushing, or wait for cover / a clear runway.
        if (e.cover || (d > 148 && e.closing <= 1 && e.foe < 0x32))
            return Dash(e, F, std::clamp((d - 70) / 6, 10, 22));
    }
    if (e.seal < 3 && ((corner && d < 64 && Chance(36)) ||
                       (d > 115 && !e.cover && Chance(12))))
        return Hold(Up | F, 3);
    if (d > 40 || advance)
        return Hold(F, next);
    return Hold(Back | Down, next);
}

int Neutral::Decide(const Exchange& e)
{
    const Skill& l = levels[skill];
    if (slip && (e.frozen || e.self > 3))
        slip = 0;
    bool rising = e.self == 0x60;
    bool recoil = RG(e.self);
    bool hit = e.self >= 0x32 && e.self <= 0x95;
    if (hit && !rising) {
        buffered = 0;
        dash = think = 0;
        if (e.tech && age % 2 == 0 && Chance(l.guard))
            return (e.room < 55 ? F : Back) | A;
        return 0;
    }
    // Wake-up can end on the last tick of a displayed frame. Keep the
    // command through the first free frame, never through a hit or a move.
    if (buffered) {
        bool free = e.self <= kCrouch || e.self == kStandUp || e.self == kCrouchDown;
        const auto* r = Available(styles[id], e);
        if ((rising || recoil || free) && !e.height && r && r->command == buffered) {
            command = buffered;
            if (free)
                buffered = 0;
            return 0;
        }
        buffered = 0;
    }
    if (recoil || rising) {
        // RG can still be frozen when the command is first submitted.
        const auto* r = Available(styles[id], e);
        if (reverse && r && !e.height && age == (rising ? r->wake : 16) &&
            e.distance < 82 && !e.invulnerable && (recoil || e.foe >= 0xc8 ||
                                                   e.closing > 0 || e.distance < 43)) {
            ++stats.reversals;
            command = buffered = r->command;
            return 0;
        }
        if (recoil && age >= 16 && age % 2 == 0 && !e.invulnerable && e.shot > 5) {
            if (e.height && e.distance < 60)
                return A;
            if (!e.height) {
                int reply = Opener(styles[id], e.distance, 12, false);
                if (reply)
                    return reply;
            }
        }
        if (recoil && age >= 18 && age <= 20 && !e.seal && !e.height &&
            styles[id].dash == Run && e.distance > Range(styles[id]) && e.shot > 5)
            return age == 19 ? 0 : F;
        int guard = Guard(e);
        return guard >= 0 ? guard : lastGuard;
    }
    if (Guarding(e.self)) {
        int guard = Guard(e);
        return guard >= 0 ? guard : lastGuard;
    }
    if (e.frozen)
        return 0;
    if (styles[id].dash == StepDash) {
        int step = KaoriStep(e);
        if (step >= 0)
            return step;
    }
    if (e.self >= 0xc8 && !Running(e.self, id))
        return 0;
    // A threat can interrupt movement, even in the middle of 66.
    int guard = Guard(e);
    if (guard >= 0) {
        think = dash = 0;
        return guard;
    }
    if (!e.height && !e.otherHeight && punish && e.recovery && !e.invulnerable &&
        seen >= l.reaction && e.shot > 10) {
        int opener = Opener(styles[id], e.distance, e.recovery, false);
        if (opener) {
            ++stats.punishes;
            punish = false;
            think = dash = 0;
            return opener;
        }
        if (e.recovery > 10 && e.distance < Range(styles[id]) + 32)
            return F;
    }
    if (dash && taps > 0)
        return --taps ? dashDir : 0;
    int stop = e.height ? 78 : Range(styles[id]) + 5;
    if (dash && (dashDir == Back || e.distance > stop)) {
        --dash;
        return dashDir;
    }
    dash = 0;
    if (think > 0) {
        --think;
        return hold;
    }
    return e.height ? Air(e) : Ground(e);
}

uint8_t Neutral::Step(const Exchange& e)
{
    command = kCmdNone;
    ++stats.frames;
    if (shotWait)
        --shotWait;
    if (e.self != last) {
        age = 0;
        if (Guarding(e.self) || Knockdown(e.self)) {
            dash = think = 0;
            buffered = 0;
            reverse = Chance(levels[skill].reversal + (e.guard > 260 ? 20 : 0));
            stats.recoil += RG(e.self);
        }
        if (e.self >= 0xc8 && !Running(e.self, id))
            think = dash = 0;
        last = e.self;
    } else {
        ++age;
    }
    if (e.foe != previousFoe) {
        seen = 0;
        guardPlan = 0;
        punish = e.foe >= 0xc8 && Chance(levels[skill].punish);
        if (Guarding(e.foe))
            guardHabit = std::min(8, guardHabit + 2);
        if (Running(e.foe, other) || e.foe == 0xa5)
            rushHabit = std::min(8, rushHabit + 2);
        if (e.foe >= 0xc8) {
            guardHabit = std::max(0, guardHabit - 1);
            rushHabit = std::max(0, rushHabit - 1);
        }
        previousFoe = e.foe;
    } else {
        ++seen;
    }
    if (std::min(e.strike, e.shot) > 14)
        guardPlan = 0;
    return uint8_t(Decide(e));
}

} // namespace efz::agent
