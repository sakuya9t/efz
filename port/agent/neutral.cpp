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

// Maximum reliable 2B contact distance for 5C into 214A, in CharacterName
// order. Each pair is standing/crouching. Awakening shortens 5C's travel
// before the active frames end. Empty rows leave untested foes to the planner.
constexpr int exRouteReach[][2][2] = {
    {{93, 86}, {85, 79}}, {{83, 81}, {79, 74}}, {{85, 91}, {78, 78}},
    {{91, 83}, {86, 75}}, {{86, 86}, {82, 80}}, {{81, 88}, {75, 80}},
    {{79, 84}, {74, 82}}, {{87, 86}, {74, 76}}, {{92, 88}, {78, 77}},
    {{99, 87}, {94, 82}}, {{92, 99}, {88, 86}}, {{83, 89}, {74, 86}},
    {{93, 86}, {85, 79}}, {{84, 89}, {79, 86}}, {{84, 75}, {79, 63}},
    {{88, 85}, {86, 79}}, {{84, 84}, {78, 79}}, {{82, 89}, {73, 84}},
    {{83, 91}, {80, 86}}, {}, {{83, 83}, {78, 78}}, {{86, 84}, {82, 79}},
    {}, {{89, 88}, {86, 83}}, {},
};
static_assert(sizeof(exRouteReach) / sizeof(exRouteReach[0]) == kCharacters);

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

bool Knockdown(int action) { return action >= 0x60 && action <= 0x63; }

// 5D adds a level on tick 82 but cannot guard until all 138 ticks finish.
constexpr int jamFrames = 46;

bool JamWindow(int wakeIn, int distance)
{
    // Reserve a frame for wake-up cancels, a 120 px poke and eight
    // pixels of approach per frame of exposure.
    int exposed = jamFrames + 1 - wakeIn;
    return exposed <= 0 || distance >= 120 + 8 * exposed;
}

bool TradeDamageForJam(const Exchange& e)
{
    // No follow-up to give up after a tech or a distant send-off.
    if (!e.comboHits || (e.jamSetup != JamSetup::None && e.distance >= 190))
        return true;

    // Reserve likely finishes for the planner. Early hits and an unused
    // super or IC leave more damage available than a long juggle does.
    int finish = (e.comboHits <= 4 ? 1800 : 900) + (e.power >= 1000 ? 600 : 0) +
                 (e.rf ? 300 : 0);
    if (e.foeHp <= finish || e.foeHp + e.hpLead <= 1200)
        return false;

    // How many levels are worth building at the cost of this extension?
    // A life lead buys time to invest. Prefer cashing out our own meter,
    // especially when we have a resource advantage.
    int stock = e.power / 1000 + int(e.rf);
    int theirs = e.foePower / 1000 + int(e.foeRF);
    int limit = 4 + std::clamp(e.hpLead / 1200, -2, 2) + (e.comboHits >= 8);
    limit -= std::min(2, stock);
    limit += std::clamp(theirs - stock, -1, 1);
    return e.jam <= std::min(6, limit);
}

bool CanEatJam(const Exchange& e, int seen)
{
    // A delayed object can be outside the 20-frame shot forecast.
    if (e.jam < 0 || e.jam >= 9 || e.seal >= 2 || !e.cancellable || e.frozen ||
        e.height || e.foeObject || std::min(e.strike, e.shot) <= jamFrames)
        return false;
    if (e.self > kCrouch && e.self != kLand && e.self != kStandUp && e.self != kCrouchDown)
        return false;
    if (e.jamSetup == JamSetup::Super && e.foe == kHitAirHigh)
        return TradeDamageForJam(e);
    // Mayu briefly leaves the floor during wake-up.
    if (Knockdown(e.foe))
        return JamWindow(e.wakeIn, e.distance);
    // Confirm a pause or retreat, ignoring single idle frames on the
    // way into a dash. The camera caps separation at about 280 px.
    return !e.otherHeight && e.distance >= 250 && e.closing <= 0 && seen >= 4 &&
           (e.foe == kStand || e.foe == kWalkBack || e.foe == kCrouch);
}

bool RollForJam(const Exchange& e)
{
    if (e.jam < 1 || e.jam >= 9 || e.seal >= 2 || e.height || !e.cancellable ||
        e.foeObject || e.room < 190 || std::min(e.shot, e.strike) <= jamFrames)
        return false;
    // A high j.C ender gives time to leave instead of trapping the
    // recovery. Keep low relaunches and guard a forward tech past us.
    if (e.jamSetup == JamSetup::JumpC && !e.frozen &&
        (e.self == kLand || e.self == kStandUp || e.self <= kCrouch)) {
        if (e.foe == kAirRecoveryBack)
            return e.otherHeight >= 150 && e.distance >= 135;
        if (e.foe != kHitAir || !TradeDamageForJam(e))
            return false;
        // At close range the slow roll is still recovering if they
        // delay their tech until we land.
        if (e.distance < 100)
            return e.jam >= 4 && e.otherHeight >= 180;
        return e.otherHeight >= (e.jam >= 4 ? 120 : 165);
    }
    if (e.self != CNayuki::k5C)
        return false;
    if (e.blocked5C)
        return e.jam >= 4 && e.foe >= kFirstGuard && e.foe < kGuardAir;
    if (!e.connected || !e.comboHits || !TradeDamageForJam(e))
        return false;
    if (e.foe == kHitStandLowHeavy || e.foe == kHitCrouchHeavy)
        return e.jam >= 4 && e.comboHits == 1;
    if (e.foe != kHitAirLaunch)
        return false;
    // Estimate the best gap after rolling 185 px. Check again before 5D.
    int roll = e.jam >= 4 ? 56 : 74 - e.jam;
    return JamWindow(e.wakeIn - roll, std::min(280, 599 - e.room + 185));
}

// A low air dash can lock out RG against Mishio's 5C or Sayuri's
// and Ayu's 2B. Keep EX Nanase free to block Ayu's 623 as well.
bool SafeAirApproach(int skill, int id, int other, const Exchange& e)
{
    bool needsRG = other == 15 || other == 9 || (id == 12 && other == 1);
    return skill < 3 || !needsRG || e.cover || e.otherHeight || e.recovery > 12 || Knockdown(e.foe);
}

bool SayuriShot(int action)
{
    return (action >= CSayuri::k236A && action <= CSayuri::k236C) ||
           (action >= CSayuri::kAir236A && action <= CSayuri::kAir236C);
}

bool ShioriBeam(int action)
{
    return (action >= CShiori::k236A && action <= CShiori::k236C) ||
           (action >= CShiori::kAir236A && action <= CShiori::kAir236C);
}

bool RG(int action) { return action >= 0xa8 && action <= 0xaa; }
bool Guarding(int action) { return (action >= 0x96 && action <= 0x9c) || RG(action); }

// Each of these states reads the captive's first press independently.
// A branch can be inferred only after the animation changes.
using Ex = CEXNanase;
constexpr struct { int state, a, b; } grabBranches[] = {
    {Ex::kGrabHold, Ex::kGrabFollowA, Ex::kGrabFollowB},
    {Ex::kGrabFollowA, Ex::kGrabFollowAA, Ex::kGrabFollowAB},
    {Ex::kGrabFollowAA, Ex::kGrabFollowAAA, Ex::kGrabFollowAAB},
    {Ex::kGrabFollowAB, Ex::kGrabFollowABA, Ex::kGrabFollowABB},
};

int GrabStage(int action)
{
    if (action == Ex::kGrabFollowA) return 0;
    if (action == Ex::kGrabFollowAA) return 1;
    if (action == Ex::kGrabFollowAB) return 2;
    return -1;
}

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

// Defensive RG gets the fastest jab that reaches before the next hit.
// Keep the medium confirm preference in Opener for our own pressure.
int RecoilJab(const Style& s, const Exchange& e)
{
    if (!e.cancellable || e.frozen || e.invulnerable || RG(e.foe))
        return 0;
    int contact = std::min(e.shot, e.strike);
    if (e.height)
        return e.distance < 60 && contact > 6 ? A : 0;

    int jab = 0;
    for (int i = 0; i < 2; ++i) {
        const Poke& p = s.pokes[i];
        int touch = e.jabContact[i];
        if (!touch && e.distance <= p.reach)
            touch = p.touch;
        if (touch <= 0 || touch >= contact)
            continue;
        jab = i ? Down | A : A;
        contact = touch;
    }
    return jab;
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
    counterPlan = Counter::Undecided;
    recoilReply = false;
    think = hold = dash = slip = guardPlan = specialWait = walk = grabButton = 0;
    reverse = punish = false;
    reply2A = -1;
    wakeWatch = 0;
    shotHit = 0;
    maiPressure = 0;
    maiMix = Mix::None;
    noteLinks = 0;
    leapThrow = false;
    akaneJump = JumpMix::None;
    command = buffered = grabFollow = 0;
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

int Neutral::RecoilGuard(const Exchange& e)
{
    int mask = e.shot < e.strike ? e.shotMask : e.guardMask;
    if (std::min(e.strike, e.shot) <= 14)
        lastGuard = Back | (!e.height && (mask & kAttackGuardCrouch) ? Down : 0);
    return e.height ? Back : lastGuard;
}

int Neutral::RecoilCounter(const Exchange& e)
{
    const auto& l = levels[skill];
    bool shot = e.shot < e.strike;
    int contact = std::min(e.shot, e.strike);
    if (contact > 6 || (!shot && seen < l.reaction)) {
        counterPlan = Counter::Undecided;
        return 0;
    }
    // ReadInput needs a fresh back edge. A previous RG may still be
    // active, or in its 29-tick lockout when the reply is due.
    int mask = shot ? e.shotMask : e.guardMask;
    bool blockable = e.height ? mask != 0 : (mask & 3) != 0;
    bool active = e.rgWindow >= 30 + 3 * contact;
    bool rearm = e.rgWindow <= 3 * contact && (!e.heldHorizontal || contact >= 1);
    bool rc = blockable && !e.guardLocked && (active || rearm);
    const auto* r = e.recoilCancel && e.cancellable && !e.height && !shot &&
                    e.distance < 82 && !e.invulnerable ? Available(styles[id], e) : nullptr;
    if (counterPlan == Counter::Undecided) {
        if (r && Chance(rc ? l.reversal / 2 : l.guard)) {
            counterPlan = Counter::Reverse;
            ++stats.reversals;
        } else {
            counterPlan = Chance(l.guard) ? Counter::Guard : Counter::Pass;
        }
    }
    if (counterPlan == Counter::Pass)
        return 0;
    // StartCommand checks the actual cancel level. Keep the RC input
    // underneath in case the move can't cancel into this reversal.
    if (counterPlan == Counter::Reverse && r)
        command = r->command;
    if (!blockable || e.guardLocked)
        return 0;
    // Keep holding an expiring window. A sped-up attack may arrive early.
    if (e.rgWindow < 30 && contact >= 1 && (e.heldHorizontal || e.rgWindow > 0))
        return 0;
    return RecoilGuard(e);
}

int Neutral::Guard(const Exchange& e)
{
    const Skill& l = levels[skill];
    const int contact = std::min(e.shot, e.strike);
    bool projectile = e.shot < e.strike;
    if (contact > 14 || (!projectile && seen < l.reaction))
        return -1;
    int mask = projectile ? e.shotMask : e.guardMask;
    if (skill == 3 && e.height && mask && !(mask & kAttackGuardAir)) {
        // Air block alone loses here. Rearm on a fresh back edge inside
        // the 30-tick RG window, unless that would drop an existing guard.
        if (!Guarding(e.self) && contact >= 2 &&
            (contact > 8 || (e.heldHorizontal && e.rgWindow <= 3)))
            return 0;
        return Back;
    }
    if (!guardPlan)
        guardPlan = Chance(l.precise) ? 2 : Chance(l.guard) ? 1 : -1;
    if (guardPlan < 0)
        return -1;
    if (!(mask & 3) && !e.height && e.seal < 3)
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
        if (skill == 3 && !e.otherHeight && e.distance >= 100 && e.distance <= 155 &&
            e.stepFrame == 5 && contact > 5)
            return C;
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

int Neutral::Pressure(const Exchange& e)
{
    if (!walk)
        return -1;
    if (e.self > kCrouchDown || e.height || e.otherHeight || e.distance > 74 ||
        e.invulnerable || RG(e.foe) || e.shot <= 8 || e.strike <= 6) {
        walk = 0;
        return -1;
    }
    // A throw needs the end of blockstun AND the end of throw protection.
    // Check the gap each frame rather than walking through a jump or jab.
    --walk;
    if (walkThrow && e.distance < 29 && !e.protectedThrow && e.foe <= kCrouch) {
        walk = 0;
        return F | C;
    }
    if (e.foe >= kFirstCharacterAction || !walk || (!walkThrow && walk <= 7)) {
        walk = 0;
        return e.distance <= styles[id].pokes[0].reach ? A : -1;
    }
    return F;
}

int Neutral::AkaneJump(const Exchange& e)
{
    // A forward jump covers about 88 px in 46 frames. The descent
    // reaches j.236 height just before the landing low would start.
    bool grounded = e.self <= kCrouch || e.self == kStandUp || e.self == kCrouchDown;
    if (grounded && Knockdown(e.foe) && e.cancellable && !e.otherHeight &&
        e.seal < 2 && e.shot > 14 && (e.wakeIn == 59 || e.wakeIn == 54 || e.wakeIn == 49) &&
        ((e.distance >= 23 && e.distance <= 43) || (e.distance >= 73 && e.distance <= 118)) &&
        Chance(40)) {
        dash = think = walk = 0;
        akaneJump = Chance(e.rf ? 60 : 30) ? JumpMix::Dive : JumpMix::Low;
        return e.distance <= 43 ? Up : Up | F;
    }
    bool jump = e.self == kJump || e.self == kJumpForward || e.self == kFall;
    bool landing = e.self == kLand || e.self == kCrouch || e.self == kCrouchDown;
    if (e.self == kAirInstantCharge)
        return -1;
    if (akaneJump != JumpMix::None && landing) {
        if (e.distance <= 55 && !e.otherHeight && !RG(e.foe) &&
            std::min(e.shot, e.strike) > 5) {
            if (e.wakeIn > 5 || !e.cancellable)
                return Down;
            akaneJump = JumpMix::None;
            return Down | A;
        }
        akaneJump = JumpMix::None;
    }
    if (jump && !e.otherHeight && e.strike > 12 && e.shot > 14 && !RG(e.foe)) {
        // Also mix on an ordinary jump-in. Commit once, even if several
        // successive decisions are at the right height for the dive.
        if (akaneJump == JumpMix::None && e.fall > 0 && e.height > 0 && e.height <= 66 &&
            e.distance <= 50 && e.cancellable && (e.wakeIn || !e.invulnerable) &&
            (e.wakeIn || e.foe <= kCrouch || Guarding(e.foe)))
            akaneJump = Chance(e.rf ? 60 : 30) ? JumpMix::Dive : JumpMix::Low;
        if (akaneJump != JumpMix::None) {
            if (akaneJump == JumpMix::Dive && e.height > 0 && e.height <= 48 &&
                e.fall > 0 && e.distance <= 40 && e.cancellable && e.seal < 2 &&
                e.wakeIn <= 17 && (e.wakeIn || !e.invulnerable) &&
                (!e.crossed || e.distance <= 22)) {
                // A stops in place. B pulls back before diving, useful
                // when the jump carried us just past the defender.
                command = e.crossed || e.distance < 16 ? kCmd236B : kCmd236A;
                akaneJump = JumpMix::None;
            }
            return 0;
        }
    }
    akaneJump = JumpMix::None;
    return -1;
}

// 214 turns toward the opponent on a neutral C. 412 keeps its takeoff
// facing, but its 2C drops straight down and hits on either side.
int Neutral::AkanePressure(const Exchange& e)
{
    using K = CAkane;
    if (e.foe == kKnockdownHittable && e.floorJab && !e.invulnerable) {
        dash = think = walk = 0;
        return Down | A;
    }
    int input = AkaneJump(e);
    if (input >= 0)
        return input;
    if (e.self >= K::k214A && e.self <= K::k412C) {
        if (e.leapTicks < 52)
            return 0;
        if (e.self >= K::k412A) {
            // The drill needs ten frames to start falling. On wake-up
            // let the first part pass through invulnerability so the last
            // hit is low enough to pick up with 2A.
            if (e.distance <= 36 && e.wakeIn <= 18)
                return Down | C;
            return !e.crossed && e.distance > 36 && e.distance <= 86 ? C : 0;
        }
        if (leapThrow && !e.crossed && !e.otherHeight && e.height >= 43 &&
            e.strike > 5 && (e.self == K::k214C || e.distance <= 53)) {
            // 4C keeps moving for four frames before the grab. Once
            // across, relative back would give the old-facing dive.
            if (e.fall > 0 && e.height <= 80 && e.distance <= 49 &&
                !e.protectedThrow && !e.invulnerable && !Guarding(e.foe))
                return Back | C;
            return 0;
        }
        // Cross the target by a body width before turning. A point-blank
        // C would travel past the opponent's hurtbox on the way down.
        bool corner = 599 - e.room - e.distance < 30;
        if (e.wakeIn > 10 || (!corner && e.distance < 24 && e.height > 62) ||
            (!corner && !e.crossed && e.self == K::k214C && e.distance < 56 &&
             e.fall < 4 && e.strike > 6 && !e.otherHeight))
            return 0;
        return e.distance <= 88 ? C : 0;
    }

    if (e.height || e.otherHeight || !e.cancellable || e.seal >= 2 || e.shot <= 14)
        return -1;
    bool blocked = e.akaneBlocked && e.self <= K::k2C && e.blockLeft >= 12 && !RG(e.foe);
    bool free = e.self <= kCrouch || e.self == kStandUp || e.self == kCrouchDown ||
                e.self == kDashForward;
    bool wake = free && Knockdown(e.foe) && e.wakeIn >= 27 && e.wakeIn <= 44;
    if (!blocked && !wake)
        return -1;
    // Pushback continues through takeoff. 412A/B/C cover 53/112/160 px.
    int gap = e.distance + (blocked ? std::clamp(-e.closing * 6, 0, 32) : 0);
    if (gap > 215)
        return -1;
    dash = think = walk = 0;
    // Time the grab after wake-up protection. Start at the same
    // spacing for either choice so backing away does not signal 4C.
    if (wake && e.wakeIn > 30 && gap <= 100)
        return gap < 65 && e.room > 8 ? Back : 0;
    if (wake && e.wakeIn > 34 && gap > 145)
        return 0;
    bool close = gap >= 52 && gap <= 98;
    bool chase = blocked && gap >= 126 && 599 - e.room >= 180;
    leapThrow = (close || chase || gap >= 175) && Chance(36 + guardHabit * 4);
    if (leapThrow || (close && Chance(45)))
        command = close ? kCmd214A : kCmd214C;
    else if (gap <= 78)
        command = K::kCmd412A;
    else if (gap <= 135 && Chance(55))
        command = K::kCmd412B;
    else if (gap >= 136 && gap <= 182 && Chance(60))
        command = K::kCmd412C;
    else
        command = kCmd214C;
    return 0;
}

// The familiar reads its own command while Mai moves, attacks or RCs.
// Never replace a body special or turn a summon/recall into an order.
void Neutral::DirectFamiliar(const Exchange& e, int input)
{
    int gap = e.familiarGap;
    if (command != kCmdNone || (input & kInputD) || gap < 0 || e.seal >= 2 ||
        e.self == CMai::kSummonFamiliar || e.self == CMai::kRecallFamiliar ||
        Guarding(e.self) || (e.self >= kFirstHitReaction && e.self <= kLastHitReaction))
        return;
    uint8_t cover = gap <= 82 ? int(CMai::kCmd412D) : int(kCmd214D);
    if (Knockdown(e.foe)) {
        // 412D strikes about 20 frames after the order. Give the
        // travelling attack more time when the familiar is farther out.
        int lead = gap <= 82 ? 20 : 8 + gap / 12;
        if (maiMix != Mix::Moon && e.self != CMai::kAir623A &&
            e.wakeIn && e.wakeIn <= lead && e.wakeIn >= lead - 6)
            command = cover;
    } else if (!e.invulnerable && e.otherHeight < 55) {
        if (e.recoilCounter || RG(e.foe)) {
            // Let the RG freeze run down. Catch the first counterpoke
            // without taking the back input away from RecoilCounter.
            if (!RG(e.foe) || seen >= (gap <= 58 ? 27 : 21))
                command = gap <= 58 ? kCmd22D : kCmd214D;
        } else if (e.self == CMai::kAir623A && Guarding(e.foe)) {
            // A low j.623A touches around frame 15. Aim just past
            // medium blockstun (~40F), while Mai is still in the air.
            if (age >= (gap <= 48 ? 37 : 32))
                command = gap <= 48 ? kCmd22D : kCmd214D;
        } else if (e.maiBlocked && !e.frozen &&
                   (e.self == CMai::k2B || e.self == CMai::k5BFar || e.self == CMai::k5C ||
                    e.self == CMai::k2C || e.self == CMai::k6C || e.self == CMai::k4C)) {
            // Stagger fast orders so they don't overlap the body hit.
            if (gap <= 82)
                command = CMai::kCmd412D;
            else if (age >= 30)
                command = kCmd214D;
        } else if (last == CMai::kSummonFamiliar && e.distance <= 155) {
            command = cover;
        } else if (e.foe >= kFirstCharacterAction && seen >= levels[skill].reaction &&
                   !e.recovery && gap < 145 && e.distance < 160) {
            command = gap <= 58 ? kCmd22D : kCmd214D;
        } else if (e.distance >= 155 && !e.height && e.foe <= kCrouch && e.shot > 15) {
            command = gap >= 150 ? kCmd236D : kCmd214D;
        }
    }
}

int Neutral::MaiPressure(const Exchange& e)
{
    using M = CMai;
    int d = e.distance;
    bool corner = 599 - e.room - d <= 65;
    if (e.otherHeight || e.seal >= 2 || e.shot <= 10 || e.strike <= 7 ||
        (!Knockdown(e.foe) && e.invulnerable) || d > 190)
        return -1;
    if (maiMix == Mix::Moon && e.self == kJumpForward) {
        // Release up during prejump. Ground 623A would summon instead.
        if (e.height && e.cancellable && e.height <= 35 && d <= 90)
            command = kCmd623A;
        return e.height > 35 ? -1 : 0;
    }
    if (e.self == kDashForward && maiPressure)
        return 0; // finish the hop before pressing 2A or throwing
    if (e.height)
        return -1;
    if (e.maiBlocked && e.cancellable && !RG(e.foe)) {
        walk = 0;
        // D cancels the recovery of a normal. Place the familiar
        // forward for the next approach or recall one left behind.
        if (e.familiarGap > 160 && (e.self == M::k5C || e.self == M::k2C || e.self == M::k6C))
            return kInputD;
        if (e.shotReady && (e.self == M::k2C ||
            (!corner && (e.self == M::k5C || e.self == M::k2B || e.self == M::k6C))))
            return F | kInputD;
        if (!corner && !maiPressure)
            return -1;
        if (e.self == M::k2A || e.self == M::k5A)
            return d < 56 ? B : Down | B;
        if (e.self == M::k5BClose) {
            if (maiMix == Mix::None) {
                if (d <= 69 && e.familiarGap >= 0 && Chance(65))
                    maiMix = Mix::Moon;
                else
                    maiMix = d <= 53 && Chance(35) ? Mix::Throw : Mix::Low;
            }
            if (maiMix == Mix::Moon)
                return Up | F;
            if (maiMix == Mix::Throw)
                return 0;
            return Down | B;
        }
        if (e.self == M::k2B || e.self == M::k5BFar)
            return d <= 80 ? C : F | C;
        if (e.shotReady && (e.self == M::k5C || e.self == M::k6C || e.self == M::k4C)) {
            if (d <= 105 && Chance(30))
                return F | kInputD;
            if (e.self == M::k6C || d > 104)
                command = d > 120 ? kCmd623B : kCmd623A;
            else
                command = kCmd236B;
            return 0;
        }
    }
    if (e.self > kCrouch && e.self != kStandUp && e.self != kCrouchDown &&
        e.self != kLand)
        return -1;
    // Low moon arrives in about 19 frames. Reserve the idle familiar
    // for the landing instead of spending both attacks on wake-up.
    if (e.wakeIn == 20 && d <= 65 && e.familiarGap >= 0 && e.cancellable &&
        maiPressure && Chance(40)) {
        maiMix = Mix::Moon;
        return Up | F;
    }
    if (Knockdown(e.foe) && e.wakeIn && e.shotReady && e.cancellable) {
        if (e.wakeIn >= 40 && d <= 115)
            return kInputD | (d > 58 ? F : 0);
        int arrival = 21 + std::max(0, d - 50) / 5;
        if (e.wakeIn >= arrival && e.wakeIn <= arrival + 2) {
            command = kCmd236B;
            return 0;
        }
    }
    if (!maiPressure || !e.cancellable || RG(e.foe) || e.foe >= kFirstCharacterAction)
        return -1;
    think = walk = 0;
    if (dash && taps)
        return --taps ? dashDir : 0;
    if (d >= 73 && !e.seal && !dash && (e.familiarAttack || Guarding(e.foe)))
        return Dash(e, F, 1);
    if (dash) {
        dash = 0;
        return F;
    }
    if ((d >= 55 && maiMix != Mix::Throw) || e.wakeIn > 5)
        return F;
    if (maiMix == Mix::None)
        maiMix = d <= 45 && Chance(30) ? Mix::Throw : Mix::Low;
    if (maiMix == Mix::Throw) {
        if (e.foe <= kCrouch && d < 30 && !e.protectedThrow)
            return F | C;
        return F;
    }
    return Down | A;
}

// 214214A stays on screen after detonation. A short note placed
// between blasts can keep the string going during its 40F cooldown.
int Neutral::NagamoriPressure(const Exchange& e)
{
    using N = CNagamori;
    int d = e.distance;
    int wall = 599 - e.room - d;
    bool persistent = e.noteGap <= 60;
    bool fuse = e.explosionIn <= 17;
    bool down = Knockdown(e.foe) && e.wakeIn;
    if (e.height || e.otherHeight || e.seal >= 2 || d > 180 ||
        RG(e.foe) || e.shot <= 10 || e.strike <= 7 || (!down && e.invulnerable))
        return -1;
    bool canPlace = !e.shotOut && e.power > 50;
    bool meter = !e.shotOut && e.power >= 1000 && !persistent && wall <= 60;
    // Without the persistent note, cancel the sweep into a drifting
    // 214B. Recheck the gap before chasing the note with 236A.
    if (!persistent && !fuse && !e.shotOut && e.cancellable) {
        if (e.nagamoriBlocked && e.blockLeft) {
            if ((e.self == N::k2B || e.self == N::k5BClose) && d <= 63)
                return Down | C;
            if (e.self == N::k2C && canPlace && (!meter || d > 65) && d <= 98) {
                command = kCmd214B;
                return 0;
            }
        }
        if (last == N::k214B && e.self == kStand && d >= 72 && d <= 165 &&
            (e.blockLeft || e.foe <= kCrouch)) {
            command = kCmd236A;
            return 0;
        }
    }
    if (wall > 60)
        return -1;
    bool trigger = e.shortNote || (persistent && e.lowNote && e.noteCooldown <= 6);
    // The blast inflicts 22F of heavy blockstun. Start the 19F
    // overhead under the next blast, or just after a fresh one.
    bool overhead = d <= 82 && e.rf && (e.blockLeft >= 20 ||
                    (fuse && e.explosionIn <= e.blockLeft && e.explosionIn >= 2));
    if (e.nagamoriBlocked && e.cancellable && e.blockLeft &&
        (persistent || fuse || e.shortNote || (meter && d <= 65))) {
        if (e.self == N::k2C) {
            if (canPlace && fuse && e.explosionIn >= 8 && d <= 92)
                command = kCmd214A;
            else if (meter && d <= 66)
                command = N::kCmd214214A;
            else if (!e.shotOut && !fuse && persistent)
                command = kCmd236A;
            return 0;
        }
        if (e.self == N::k5C || e.self == N::k5BFar) {
            if (!e.shotOut)
                command = kCmd236A;
            return 0;
        }
        if (e.self == N::k5A || e.self == N::k2A || e.self == N::k5BClose || e.self == N::k2B) {
            if (persistent && overhead && fuse)
                return F | B;
            if (!e.shotOut && d <= 80 && (trigger || meter || e.self == N::k2B))
                return Down | C;
            // A second light delays the sweep until the note descends.
            // 2B here pushes the next short note out of blast range.
            if (persistent && e.self == N::k2A && d <= 30 && !e.shotOut)
                return Down | A;
            if (d <= 48 && (e.self == N::k5A || e.self == N::k2A))
                return Down | B;
            if (!e.shotOut)
                command = kCmd236A;
            return 0;
        }
    }
    bool run = e.self == kDashForward;
    if (!e.cancellable || (e.self > kCrouch && e.self != kStandUp && e.self != kCrouchDown &&
        e.self != kLand && !run && e.self != kDashStop))
        return -1;
    if (down && meter && e.wakeIn >= 33 && d <= 65) {
        // 65 frames of animation, 40 of which freeze the opponent.
        command = N::kCmd214214A;
        return 0;
    }
    auto closeGap = [&]() -> int {
        if (dash && taps)
            return --taps ? dashDir : 0;
        if (dash)
            return F;
        return Dash(e, F, 1);
    };
    if (down && d > 65 && e.wakeIn >= 36 + (d - 65) / 4 && meter)
        return run || d <= 87 || e.seal ? F : closeGap();
    if (!persistent && !fuse && !e.shortNote)
        return -1;
    if (down) {
        if (canPlace && !e.shortNote && e.wakeIn >= 31 && d <= 60) {
            command = kCmd214A;
            return 0;
        }
        if (e.wakeIn > 7 && d <= 70)
            return 0;
        if (d <= 78 && !e.shotOut && trigger)
            return Down | C;
        return d > 43 ? F : Down | A;
    }
    if (e.foe >= kFirstCharacterAction)
        return -1;
    if (run)
        return d > 97 ? F : Down | A;
    // 214A takes 24F, but the blasts are only 17F apart. A new note
    // needs 7F to appear. Even on the detonation tick we can place it
    // for the following blast if this one retriggers the long note.
    bool covered = fuse && e.blockLeft && e.explosionIn <= e.blockLeft;
    bool relay = persistent && e.noteCooldown <= e.explosionIn;
    if (covered && canPlace && noteLinks < 6 && d <= 100 &&
        (e.explosionIn >= 7 || relay)) {
        command = kCmd214A;
        return 0;
    }
    // A few steps under the delayed blast put 6B back in range.
    if (e.rf && covered && relay && d > 82 && d <= 95 && e.explosionIn >= 3)
        return F;
    if (overhead && (fuse || noteLinks))
        return F | B;
    // Rep 12732 uses 662A under the last two blasts to start over.
    if (d > 70 && !e.seal && !e.shotOut && (covered || e.blockLeft >= 15))
        return closeGap();
    // Walk back into 2C range during the last explosion. Each
    // blocked sweep pushes Nagamori about 43 px away from the wall.
    if (!e.rf && persistent && d > 24 && e.blockLeft >= 8 && e.noteCooldown >= 8 &&
        e.noteCooldown <= 14 && !fuse && !e.shotOut)
        return F;
    if (d > 40 && e.blockLeft > 10 && persistent && !e.shotOut)
        return F;
    if (d <= 78 && trigger && !e.shotOut && !fuse)
        return Down | C;
    if (d <= 40)
        return Down | A;
    if (d <= 90 && (fuse || e.blockLeft >= 6))
        return F;
    if (!e.shotOut && d <= 145 && !fuse) {
        command = kCmd236A;
        return 0;
    }
    return -1;
}

int Neutral::Air(const Exchange& e)
{
    int dx = e.distance - 4 * e.closing;
    int dy = e.height - e.otherHeight - 4 * (e.fall - e.otherFall);
    if (skill == 3 && id == 9 && !specialWait && e.shotReady && e.cancellable &&
        e.self <= kAirJumpBack && e.seal < 2 && e.shot > 18 && e.strike > 18 &&
        !Knockdown(e.foe) && dx >= 135 && dx <= 300 && e.height >= 35 && e.fall >= 0) {
        // A travels level, B curves down towards a grounded opponent.
        specialWait = 84;
        command = e.otherHeight > e.height + 15 ? kCmd236A : kCmd236B;
        return 0;
    }
    if (skill == 3 && id == 5 && !specialWait && e.cancellable && e.seal < 2 &&
        (e.self <= kFall || e.self == kAirJumpBack) && e.height >= 75 &&
        !e.otherHeight && !e.invulnerable && e.shot > 18 && e.strike > 18) {
        // A goes to the wall behind Mayu. RF C goes to the opposite
        // wall, useful when the opponent is already in that corner.
        if (e.room <= 135 && e.distance >= 84 && e.distance + e.room <= 270) {
            specialWait = 180;
            command = kCmd214A;
            return 0;
        }
        if (e.rf && e.room >= 470 && e.distance <= 90 && e.fall >= 0) {
            specialWait = 180;
            command = kCmd214C;
            return 0;
        }
    }
    if (skill == 3 && id == 12 && !e.invulnerable) {
        if (!e.cancellable)
            return 0;
        // EX j.B reaches 68–98 px above her feet. Reserve it for
        // targets high enough at 9F. A covers level flight, C a descent.
        int high = e.otherHeight - e.height + 9 * (e.fall - e.otherFall);
        int gap = e.distance - 9 * e.closing;
        if (e.otherHeight && high >= 32 && high <= 86 && gap >= 14 && gap <= 58 &&
            e.strike > 9 && e.shot > 9)
            return B;
        if (dx >= 0 && dx < 58 && dy < 54 && dy > -35 &&
            (e.otherHeight || e.fall >= 0))
            return A;
        if (dy >= 35 && dy < 80 && e.fall >= 0 && dx >= 0 && dx < 60)
            return C;
        if (dx < 85)
            return 0;
    } else {
        // Some characters leave 66 for kFall between the last locked frame
        // and the first frame that accepts j.A.
        if (skill == 3 && (e.self == kAirDashForward || (e.self == kFall && age <= 1)) &&
            !e.otherHeight && e.height <= 68 && !e.invulnerable && e.distance <= 90) {
            if (!e.cancellable && age < 14)
                return 0;
            return dx < 48 ? A : B;
        }
        if (!e.invulnerable && dx < 79 && dy < 77 && dy > -48 &&
            (e.otherHeight || e.fall >= 0 || Running(e.self, id)))
            return dx < 42 ? A : (e.otherHeight ? B : C);
    }
    if (e.airDash && SafeAirApproach(skill, id, other, e) && e.height > 42 && e.self < 0x32 &&
        e.fall >= 0 && e.distance > 110 && !e.invulnerable && Chance(45))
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
    const bool vsMishio = skill == 3 && id == 12 && other == 15;
    const bool vsSayuri = skill == 3 && id == 12 && other == 9;
    const bool vsAyu = skill == 3 && id == 12 && other == 1;
    if (e.otherHeight) {
        // A rising 66 has a ground startup. Intercept its flight, and avoid
        // committing to a low check against it even before it leaves the floor.
        int landing = d - e.closing * 6;
        int height = e.otherHeight - e.otherFall * 6;
        // At 10F, 2C can miss a descending Ayu or give her an air RG
        // into j.A after tech. Air throws and dash intercepts stay available.
        if (vsAyu && d < 125 && (e.foe == kFall || e.foe == CAyu::kJumpA ||
                                 e.foe == kAirRecoveryForward || e.foe == kAirRecoveryBack))
            return Back;
        // 2B reaches out on a diagonal. Keep the higher 2C for steep
        // approaches and let the earlier air-throw check handle close 66.
        if (skill == 3 && id == 9 && !e.invulnerable && seen >= l.reaction &&
            landing >= 58 && landing <= 106 && height >= 0 && height <= 57 &&
            (e.otherFall > 0 || Running(e.foe, other))) {
            ++stats.antiAir;
            return Down | B;
        }
        if (!e.invulnerable && landing < 88 && landing > -14 && height < 135 &&
            (e.otherFall >= 0 || Running(e.foe, other)) && seen >= l.reaction) {
            ++stats.antiAir;
            bool lowDash = skill == 3 && e.foe == kDashForward && height < 45 &&
                           landing < s.pokes[0].reach;
            return lowDash || (height < 45 && landing < 42) ? A : s.antiAir;
        }
        if (d < 60 && e.otherHeight > 120 && e.otherFall <= 0)
            return Hold(F, 5); // walk under
        return Hold(d < 125 ? Back : F, next);
    }
    if (Knockdown(e.foe)) {
        if (skill == 3 && id == 12 && e.foe == kLyingDown && e.wakeIn >= 36 &&
            e.self <= kCrouch && e.cancellable && e.seal < 3 && e.shot > 20 && d <= 145) {
            // A normal forward jump travels about 100 px in 45F. Take
            // off early to land on either side with time for a 4F low.
            // Awake Nayuki often RGs the overhead into a landing punish.
            if (e.wakeIn == 48 && !e.awakened && d >= 36 && d <= 136 &&
                (other == 17 || Chance(50)))
                return Up | F;
            // Later takeoff keeps the community j.C overhead timing.
            if (e.wakeIn <= 38 && d >= 68 && d <= 112)
                return Up | F;
            if (d > 104)
                return F;
            if (d < 76 && e.room >= 12)
                return Back;
            return 0;
        }
        // After an air throw, stay upright on landing so a crouch
        // transition cannot eat the takeoff window.
        if (skill == 3 && id == 9 && e.foe == kLyingDown &&
            (e.self == kLand || e.self == kStandUp || e.self == kCrouchDown))
            return d > 46 ? F : 0;
        if (skill == 3 && id == 9 && e.self <= kCrouch && e.cancellable && e.shot > 18) {
            if (e.foe == kKnockdown)
                return d > 85 ? F : 0;
            // 236A spawns 35 px ahead at 10F. At 97 px the accelerating
            // star reaches their origin about 30F later. IC freezes both
            // the opponent and the star while Sayuri recovers.
            int arrival = 40 + (d - 97) / 4;
            bool star = e.rf && e.shotReady && e.seal < 2 && !specialWait && d >= 75 && d <= 145;
            if (star && e.wakeIn >= arrival - 3 && e.wakeIn <= arrival + 2) {
                specialWait = 84;
                command = kCmd236A;
                return 0;
            }
            // A full jump travels about 82 px. With less time, walk
            // closer for the short 66, which travels about 55 px.
            if (!star && e.wakeIn >= 40 && e.wakeIn <= 42 && d >= 66 && d <= 117 && e.seal < 3)
                return Up | F;
            if (e.wakeIn >= 20 && e.wakeIn <= 26 && d >= 36 && d <= (e.cover ? 133 : 110) && canDash)
                return Dash(e, F, 3);
            if (e.wakeIn > 26) {
                if (d < 40 && e.room >= 30)
                    return Back;
                return d > 46 ? F : 0;
            }
        }
        if (!vsMishio && !vsSayuri && !vsAyu && d > reach + 58 && canDash && s.dash == Run &&
            e.foe != kWakeUp)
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
        // Ayu, Sayuri and Misuzu rise into throw range quickly. Leave
        // the buttons free until we see their first airborne frame.
        if ((other == 1 || other == 9 || other == 23) && d >= 65 && d < 110 &&
            skill >= 2 && e.seal < 3 && HasAirThrow(id) && e.shot > 10)
            return 0;
        ++stats.antiAir;
        return s.antiAir;
    }
    if (d < 29 && !e.protectedThrow && !Guarding(e.foe) && e.foe < 0x32 &&
        Chance(28 + guardHabit * 6))
        return F | C;
    if (d < 51 && guardHabit >= 4 && e.foe < 4 && e.closing >= 0 && Chance(42))
        return Hold(F, 4);
    // Probe with 5C at long range when the fast roll is available.
    if (skill == 3 && (id == 10 || id == 22) && e.jam >= 4 && e.jam < 9 &&
        e.self <= kCrouch && e.foe <= kCrouch && e.cancellable && e.seal < 2 &&
        e.room >= 190 && !e.foeObject && d >= 115 && d <= 160 &&
        e.closing >= 0 && e.closing <= 3 && e.shot > jamFrames)
        return C;
    if (skill == 3 && id == 12 && e.foe <= kCrouch && e.shot > 14) {
        if (e.self == kDashForward && d <= 145) {
            // Dash 2B is a check with a costly recovery. Run closer for
            // dash 2A when we cannot cancel a blocked 2B.
            if (d < 90)
                return Down | A;
            return e.rf ? Down | B : F;
        }
        // Maximum starting distance of 6C against stationary opponents
        // in CharacterName order. Walking stops at startup, so project
        // only the opponent's movement.
        static constexpr int tip[][2] = {
            {175, 188}, {183, 170}, {171, 178}, {177, 178}, {172, 186},
            {182, 190}, {175, 172}, {175, 180}, {173, 176}, {174, 177},
            {173, 186}, {171, 170}, {175, 188}, {175, 182}, {175, 183},
            {174, 181}, {175, 175}, {174, 180}, {172, 182}, {175, 183},
            {174, 174}, {175, 175}, {173, 186}, {179, 179}, {172, 182},
        };
        static_assert(sizeof(tip) / sizeof(tip[0]) == kCharacters);
        int limit = tip[other][e.foe == kCrouch];
        if (e.self <= kCrouch && e.cancellable && e.foe != kWalkBack) {
            int gap = d - e.approach * 6;
            bool edge = e.foe != kWalkForward && gap >= limit - 9;
            if (gap <= limit && (edge || (e.rf && gap >= 115)) && Chance(edge ? 65 : 35))
                return F | C;
            // 214A's stationary hitbox appears at 20F. Catch a walk-in,
            // leaving jump startup, airborne dashes and retreat alone.
            if (e.foe == kWalkForward && e.approach > 0 && d >= 145 && d <= 195 &&
                d - e.approach * 20 <= 138 && !specialWait && e.seal < 2 &&
                e.shot > 25 && !e.cover && Chance(28)) {
                specialWait = 120;
                command = kCmd214A;
                return 0;
            }
        }
    }
    int budget = e.foe >= 0xc8 || e.closing >= 4 ? 6 : e.cover ? 18 : 12;
    int poke = Opener(s, d, budget, Chance(45), std::clamp(e.closing, -3, 6));
    // Mai can stop walking before far 5B reaches her and punish its
    // recovery with 2B. Don't count on her closing the remaining gap.
    if (skill == 3 && id == 12 && other == 2 && !e.cover && poke == B && d > s.pokes[5].reach)
        return F;
    // Mishio's far 5B beats a simultaneous 2B. Take a short step and
    // recheck. Punishes and RG replies are handled before this choice.
    if (vsMishio && d >= styles[other].farAt && poke == (Down | B) && !e.cover)
        return Hold(F, 2);
    // Sayuri's 7F 2B outranges far B and beats a simultaneous 9F 2B.
    // Walk into jab range with the option to guard on the next frame.
    if (vsSayuri && !e.cover && d >= 65 && d <= 125 && (poke == B || poke == (Down | B)))
        return F;
    // Ayu's near B starts in 5F out to 69 px. Farther out her 5B
    // reaches into both the startup of 2B and the recovery of a missed
    // far B. Walk to 2A range without committing to a run.
    if (vsAyu && !e.cover && (poke == B || poke == (Down | B)))
        return d < 60 ? Down | A : F;
    // A missed far B leaves the bat in range of Shiori's slower far B.
    // Walk through the gap without committing to a dash or another poke.
    if (skill == 3 && id == 12 && other == 8 && !e.cover &&
        d > 65 && (poke == B || poke == (Down | B)))
        return F;
    if (poke && (advance || e.closing > 0 || d < 49 || Chance(72)))
        return poke;

    // Mayu needs some runway to gain height before clinging to the wall.
    // A running opponent can close the gap before she clears the ground.
    if (id == 5 && e.foe == kWalkForward && e.room >= 20 && e.room < 80 &&
        d >= 110 && d + e.room <= 250 &&
        d - e.closing * 10 > 65 && !specialWait && e.seal < 2 && e.cancellable &&
        e.shot > 18 && e.strike > 18 && Chance(40)) {
        specialWait = 180;
        command = kCmd214A;
        return 0;
    }

    // A short retreat just outside their fast normals invites a whiff. Don't
    // back into the corner or give up space when behind on life.
    if (!advance && d < Range(styles[other]) + 18 && e.room > 85 &&
        Chance(28 + rushHabit * 3 + (e.hpLead > 900 ? 15 : 0))) {
        if (canDash && d < 60 && Chance(32))
            return Dash(e, Back, 2);
        return Hold(Back, next + 2);
    }
    if (!e.cover && d > 148 && s.shot && e.shotReady && e.cancellable && e.seal < 2 &&
        !specialWait && e.closing < 4 && Chance(advance ? 18 : 46)) {
        specialWait = 84;
        command = skill == 3 && id == 9 && e.foe == kCrouch ? kCmd236A : s.shot;
        return 0;
    }
    if (skill == 3 && e.self <= kCrouch && e.foe <= kCrouch && e.shot > 20) {
        if (id == 5 && !specialWait && e.room < 95 && d >= 100 && d <= 175 &&
            e.seal < 2 && Chance(35))
            return Hold(Up | Back, 3);
        if (canDash && e.airDash && SafeAirApproach(skill, id, other, e) && d >= 115 &&
            d <= 170 && e.closing < 4 && Chance(e.cover ? 42 : 14))
            return Hold(Up | F, 3);
    }
    // EX Nanase cannot brake for 60 ticks. Leave room for that travel
    // plus Mishio's poke, even when behind on life. Walking keeps RG available.
    if ((e.cover || (!vsSayuri && !vsAyu && (!vsMishio || d > 225))) && d > reach + 28 && canDash &&
        Chance(advance ? 80 : 52)) {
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
                       (d > 115 && !e.cover && SafeAirApproach(skill, id, other, e) && Chance(12))))
        return Hold(Up | F, 3);
    if (d > 40 || advance)
        return Hold(F, next);
    return Hold(Back | Down, next);
}

void Neutral::ContinueGrab(const Exchange& e)
{
    // The planner owns the initial hold. The A slam knocks the victim
    // down and returns control before the next guess on sprite frame 10.
    if (last != e.self) {
        int prior = GrabStage(last);
        if (e.self == Ex::kGrabEscaped && prior >= 0 && grabFollow)
            escapedFollow[prior] = grabFollow;
        grabFollow = 0;
    }
    int stage = GrabStage(e.self);
    if (stage < 0 || (e.foe != kKnockdown && e.foe != kLyingDown) ||
        e.power < 1000 || e.seal >= 2)
        return;
    // AA and AB debit the first bar on frame 1. Wait for the new balance.
    if ((stage == 0 && e.stepFrame > 10) ||
        (stage != 0 && (e.stepFrame < 2 || e.stepFrame > (stage == 1 ? 7 : 8))))
        return;
    if (!grabFollow) {
        // Prefer AB for one bar, AAB or ABA for two. A successful escape
        // shifts the next guess at that stage towards the other branch.
        int a = stage == 0 ? int(kCmd236A) : int(Ex::kCmd236236A);
        int b = stage == 0 ? int(kCmd236B) : int(Ex::kCmd236236B);
        int oddsB = stage == 0 ? (e.power < 2000 ? 80 : 55) : (stage == 1 ? 65 : 25);
        if (escapedFollow[stage])
            oddsB = escapedFollow[stage] == a ? 80 : 20;
        grabFollow = Chance(oddsB) ? b : a;
    }
    command = grabFollow;
}

// Claim selected hits. A negative reply yields this very frame to
// the combo player, which has continued watching throughout the sequence.
int Neutral::ConfirmExNanase(const Exchange& e)
{
    if (id != 12 || skill != 3)
        return -1;
    // Crouching hitstun and pushback can take the opponent below
    // close 5B even when it would hit their idle crouch. Use 2B for
    // that cancel and hand either medium back to the combo player.
    if (reply2A >= 0 && e.self == Ex::k2A && e.comboHits == 1 && e.connected) {
        if (reply2A++ != kCpuLead)
            return 0;
        return e.foe == kHitCrouchLight && e.distance < styles[id].farAt ? Down | B : B;
    }
    if (e.self == Ex::k2B && e.comboHits == 1 && e.connected) {
        if (e.foe != kHitStandLowMedium && e.foe != kHitCrouchMedium)
            return -1;
        int reach = exRouteReach[other][e.awakened][e.foe == kHitCrouchMedium];
        if (!reach)
            return -1;
        if (e.distance > reach)
            return F | C;
        if (e.seal >= 2)
            return -1;
        shotHit = 3;
        return C;
    }
    if (other == 1 && e.self == Ex::k214A && e.comboHits == 1 && e.foe == kHitBurn)
        shotHit = 1;
    if (!shotHit || e.seal >= 2)
        return -1;
    switch (e.self) {
    case Ex::k5C:
        if (e.connected && e.comboHits == 2)
            command = kCmd214A;
        return 0;
    case Ex::k214A:
        // The animation enables IC independently of its object's hit.
        // The 2B route needs meter for the finisher. A raw hit leaves
        // enough time to chase with dash B even without a super.
        if (!e.rf || (shotHit == 3 && e.power < 1000) || e.seal)
            return -1;
        if (e.comboHits == shotHit && e.connected && e.foe == kHitBurn)
            command = kCmd22C;
        return 0;
    case kInstantCharge:
        // First forward tap, release, then tap again on leaving IC.
        return e.freezeTicks > 3 && e.freezeTicks <= 6 ? F : 0;
    case kStand:
        return e.foe == kHitBurn ? F : -1;
    case kDashForward:
        // Hand off as soon as dash B starts so the combo player can
        // link dash 2A. Starting it too close can miss the pickup.
        if (shotHit == 1 && e.power < 1000)
            return e.distance <= 94 ? B : F;
        // A premature 662C can connect yet leave the super out of range.
        return e.distance <= (e.awakened ? 74 : 81) ? Down | C : F;
    case Ex::kDash2C:
        if (e.connected && e.comboHits == shotHit + 1 && e.power >= 1000)
            command = Ex::kCmd214214A;
        return 0;
    default:
        return -1;
    }
}

int Neutral::BaitNayuki(const Exchange& e)
{
    bool free = e.self <= kCrouch || e.self == kCrouchDown || e.self == kStandUp ||
                e.self == kLand;
    if (e.height || (!free && !Guarding(e.self)))
        return -1;
    // The super's object can hit several times after the body passes.
    if (e.foe == CNayukiB::k236236B && e.distance <= 140 &&
        (!e.recovery || e.foeObject))
        return Back | Down;
    if (e.shot <= 10)
        return -1;
    if (e.foe == CNayukiB::k623C || e.foe == CNayukiB::k412C ||
        e.foe == CNayukiB::k214C) {
        // 623C rearms high above us. 412C ends overhead and 214C
        // loops until landing. Don't jab out of RG between swings.
        dash = think = walk = 0;
        // Crouch after blocking the middle swing to let her cross
        // over in open space. Stand for the overhead if it reaches.
        if (e.foe == CNayukiB::k412C && Guarding(e.self) && !RG(e.self))
            return RecoilGuard(e);
        if (!e.recovery || e.invulnerable || !free || e.frozen)
            return e.foe == CNayukiB::k623C ? Back | Down : Back;
        if (e.otherHeight)
            return e.distance > 40 ? F : Down;
        int poke = Opener(styles[id], e.distance, e.recovery, false);
        if (poke)
            ++stats.punishes;
        return poke;
    }
    if (!free || e.frozen)
        return -1;
    // Keep the guard through the first sight of a wake-up button.
    // Otherwise the one-frame reaction delay can start a losing 5B.
    if (wakeWatch && e.strike <= 14)
        return RecoilGuard(e);
    if (!e.foeRF && e.foePower < 2000 && wakeHabit < 2)
        return -1;
    // The 48F jump still leaves time to guard on landing. Skip the
    // late overhead and stand just outside her 30 px throw range.
    if ((e.foe == kWakeUp || e.foe == kLyingDown) && e.wakeIn && e.wakeIn <= 38 &&
        e.distance <= 145) {
        dash = think = walk = 0;
        if (e.wakeIn > 6 && e.distance < 32 && e.room > 4)
            return Back;
        if (e.wakeIn > 5 && e.distance > 36)
            return F;
        return e.wakeIn <= 2 ? Back | Down : Down;
    }
    if (wakeWatch && e.foe <= kCrouch)
        return Back | Down;
    return -1;
}

int Neutral::Decide(const Exchange& e)
{
    const Skill& l = levels[skill];
    if (skill == 3 && id == 6 && e.self == CNagamori::k6B && e.rf &&
        e.nagamoriBlocked && e.blockLeft && !e.recoilCounter) {
        command = kCmd22C;
        return 0;
    }
    if (slip && (e.frozen || e.self > 3))
        slip = 0;
    if (skill == 3 && id == 12) {
        // On block both pokes need IC. On hit only 6C launches, and
        // another 6C reaches before knockdown near the far wall.
        int wall = 599 - e.room - e.distance;
        bool protect = (e.self == Ex::k6C || e.self == Ex::kDash2B) && Guarding(e.foe);
        bool launch = e.self == Ex::k6C && wall <= 55;
        if ((e.rf && (protect || launch)) ||
            (e.foe == kHitAirLaunch && e.self == kInstantCharge)) {
            command = kCmd22C;
            return 0;
        }
        if (e.foe == kHitAirLaunch && e.self == kStand)
            return F | C;
    }
    bool rising = e.self == 0x60;
    bool recoil = RG(e.self);
    // An RG can expire between decisions without an attack or block.
    bool released = RG(last) && (e.self <= kCrouch || e.self == kStandUp ||
                                e.self == kCrouchDown || e.self == kFall);
    bool hit = e.self >= 0x32 && e.self <= 0x95;
    if (hit && !rising) {
        buffered = 0;
        dash = think = walk = 0;
        // Ice can end and a meaty can connect in the same simulation
        // tick. Start guarding on the last two grounded sprites.
        if (skill == 3 && (e.self == kEncased || e.self == kEncased2) &&
            !e.height && e.stepFrame >= 3 && std::min(e.strike, e.shot) <= 4)
            return RecoilGuard(e);
        // Hold reads only on sprite frame 2. FollowA resets its latch
        // on frame 1. Release between presses to cover either startup.
        if (grabButton)
            return seen % 2 ? 0 : grabButton;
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
    // If our RG reply was itself countered, take the RC and disengage.
    // Repeating the jab here lets two rules CPUs trade RC indefinitely.
    if ((recoil || released) && recoilReply)
        return RecoilGuard(e);
    if (skill == 3 && id == 12 && other == 17) {
        int bait = BaitNayuki(e);
        if (bait >= 0)
            return bait;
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
    }
    if (recoil || released) {
        if (released || age >= 16) {
            int jab = RecoilJab(styles[id], e);
            // These single-hit pokes stay extended through 2B startup.
            bool extended = (other == 15 && e.foe == CMishio::k5BFar) ||
                            (other == 9 && e.foe == CSayuri::k2B);
            if (skill == 3 && id == 12 && extended &&
                e.spentStrike && jab && !e.height && !e.otherHeight &&
                e.distance > 65 && e.distance <= 118 && e.strike > 9 && e.shot > 9)
                return Down | B;
            if (jab)
                return jab;
        }
        return RecoilGuard(e);
    }
    if (rising || Guarding(e.self)) {
        int guard = Guard(e);
        return guard >= 0 ? guard : lastGuard;
    }
    if (e.recoilCounter && !Running(e.self, id)) {
        dash = think = walk = slip = 0;
        return RecoilCounter(e);
    }
    if (e.frozen)
        return 0;
    if (skill == 3 && id == 4) {
        int input = AkanePressure(e);
        if (input >= 0)
            return input;
    }
    if (skill == 3 && id == 2) {
        int input = MaiPressure(e);
        if (input >= 0)
            return input;
    }
    if (skill == 3 && id == 6) {
        int input = NagamoriPressure(e);
        if (input >= 0)
            return input;
    }
    // Landing cuts off the whiffed j.C. Check the actual gap after
    // pushback and use a direction-neutral low even if we crossed over.
    if (skill == 3 && id == 12 && e.self == kLand && last == Ex::kJumpC &&
        e.foe == kWakeUp && e.wakeIn > 0 && e.wakeIn <= 4 && e.cancellable &&
        e.distance <= styles[id].pokes[1].reach && std::min(e.shot, e.strike) > 5)
        return Down | A;
    if (skill == 3 && id == 12 && e.self == kJumpForward && Knockdown(e.foe) &&
        e.shot > 14) {
        // Same button timing for both jumps. The early one lands
        // during wake-up and the late one keeps j.C active through it.
        think = dash = 0;
        return e.wakeIn && e.wakeIn <= 14 && e.height && e.fall >= 0 &&
               e.distance <= 66 && e.cancellable ? C : 0;
    }
    if (skill == 3 && id == 9) {
        if (e.self == CSayuri::k236A && e.stepFrame == 5 && e.cancellable &&
            e.rf && !e.shotReady && Knockdown(e.foe)) {
            command = kCmd22C;
            return 0;
        }
        // j.B starts in 8F and stays active 8F. Let the jump or the
        // short rising dash carry us across before the first active frame.
        if (Knockdown(e.foe) && e.shot > 10 &&
            (e.self == kJumpForward || e.self == kFall || e.self == kDashForward)) {
            dash = think = 0;
            // With a live star, a second 66 can switch sides before it
            // arrives. The first tap is still in the 45-tick input history.
            if (e.self == kDashForward && age == 10 && e.cover && e.airDash &&
                e.room + e.distance < 569 &&
                e.distance >= 40 && e.distance <= 95 && (e.distance > 77 || Chance(50)))
                return F;
            return e.foe == kWakeUp && e.wakeIn <= 10 && e.distance <= 78 &&
                   e.cancellable && e.height ? B : 0;
        }
    }
    if (skill == 3 && other == 9 && e.foe == CSayuri::k214Parry &&
        seen >= l.reaction && e.shot > 10) {
        dash = think = walk = 0;
        if (e.height)
            return Back;
        if (e.self > kCrouch && e.self != kStandUp && e.self != kCrouchDown)
            return 0;
        // Walk into confirm range during the stance. Only press once
        // the last parry frame has actually passed.
        if (e.recovery && e.cancellable && !e.invulnerable) {
            int poke = Opener(styles[id], e.distance, e.recovery - 1, false);
            if (id == 12 && e.distance >= 50 && e.distance <= 99 && e.recovery > 9)
                poke = Down | B;
            if (poke) {
                ++stats.punishes;
                return poke;
            }
        }
        return e.distance > 43 ? F : 0;
    }
    if (styles[id].dash == StepDash) {
        int step = KaoriStep(e);
        if (step >= 0)
            return step;
    }
    if (id == 5 && (e.self == CMayu::k214A || e.self == CMayu::k214C)) {
        // Only the rebound takes follow-ups. Both dives stop the jump
        // first. A falls almost vertically, B travels one pixel per pixel
        // dropped. Aim at a grounded opponent's torso after the startup.
        if (e.stepFrame < 16 || e.stepFrame > 19 || e.otherHeight || e.invulnerable ||
            e.height < 65 || Guarding(e.foe) || Knockdown(e.foe))
            return 0;
        int gap = e.distance - e.approach * 10;
        // Holding toward the opponent also reverses the dive after a cross-up.
        if (gap >= 0 && gap <= 36)
            return F | A;
        if (skill == 3 && e.self == CMayu::k214A && e.height >= 130 &&
            gap > 36 && gap <= 160)
            return F | C;
        return gap >= e.height - 52 && gap <= e.height + 10 ? F | B : 0;
    }
    if (skill == 3 && e.self == 0xcf && (id != 12 || e.otherHeight > e.height + 30) &&
        e.height && e.cancellable &&
        Guarding(e.foe) && !RG(e.foe) && e.distance <= 64)
        return B;
    if (e.self >= 0xc8 && !Running(e.self, id))
        return 0;
    // Release the buttons during jump startup. Holding C from a ground
    // anti-air would consume the press needed by air 6C on takeoff.
    bool recovering = e.foe == kAirRecoveryForward || e.foe == kAirRecoveryBack;
    if (!e.height && e.self >= kJump && e.self <= kJumpBack &&
        (e.foe == kDashForward || recovering))
        return 0;
    // Ayu's 2B requires air RG. Let Guard time the back edge even
    // when we're close enough to attempt a throw. All three versions
    // of her rising 623 and their projectiles permit ordinary air guard.
    if (skill == 3 && id == 12 && other == 1 && e.height && !e.recovery &&
        (e.foe == CAyu::k2B || e.foe == CAyu::k623A || e.foe == CAyu::k623B ||
         e.foe == CAyu::k623C || e.foe == CAyu::kAir623C)) {
        dash = think = 0;
        if (e.foe != CAyu::k2B)
            return Back;
        int guard = Guard(e);
        return guard >= 0 ? guard : 0;
    }
    // Take a clean throw before starting a normal or committing to guard.
    // If the gap is still closing, recheck next frame instead of pressing C early.
    if (e.airThrow == AirThrow::Press && e.strike > 2 && e.shot > 2) {
        dash = think = 0;
        return F | C;
    }
    if (e.airThrow == AirThrow::Wait && e.strike > 5 && e.shot > 5) {
        dash = think = 0;
        return 0;
    }
    // EX Nanase's running 2A starts in four frames. Catch the extended
    // hurtbox on the first sight of 5A or far 5B. Mishio's 66A beats it.
    if (skill == 3 && id == 12 && other == 15 && e.self == kDashForward &&
        !seen && e.cancellable && !e.invulnerable && e.shot > 4 &&
        ((e.foe == CMishio::k5A && e.strike == 5 && e.distance <= 116) ||
         (e.foe == CMishio::k5BFar && e.strike == 6 && e.distance <= 133))) {
        dash = think = 0;
        return Down | A;
    }
    // Use the pushback of a blocked far B to catch Ayu's next check.
    // At 105 px or closer the next B can interrupt 214A before it spawns.
    if (skill == 3 && id == 12 && other == 1 && e.self <= kCrouch && e.cancellable &&
        e.foe == CAyu::k5BFar && e.spentStrike && e.distance >= 112 && e.distance <= 132 &&
        !e.height && !e.otherHeight && !e.invulnerable && e.shot > 25 && !e.cover &&
        !specialWait && e.seal < 2) {
        specialWait = 120;
        command = kCmd214A;
        return 0;
    }
    // Shiori's beam has no active box for its first nine ticks. Stop
    // advancing during startup, then guard from spawn through the gaps.
    if (ShioriBeam(e.foe) && skill == 3 && id == 12 && other == 8 &&
        seen >= l.reaction && e.distance <= 380 && (e.foeObject || seen < 15)) {
        dash = think = walk = 0;
        if (!e.foeObject)
            return e.height ? 0 : Down;
        return e.height ? Back : Back | Down;
    }
    // Mai's 6C into 623 leaves a gap before the familiar strikes
    // around frame 29-30. Don't dash into its still-empty attack box.
    // Once the shot is visible, let Guard time the RG as usual.
    if (skill == 3 && id == 12 && other == 2 && !e.height &&
        e.foe >= CMai::k623A && e.foe <= CMai::k623C && seen <= 30 && e.shot > 14) {
        dash = think = walk = 0;
        return Back | Down;
    }
    // A threat can interrupt movement, even in the middle of 66.
    int guard = Guard(e);
    if (guard >= 0) {
        think = dash = walk = 0;
        return guard;
    }
    // Stars accelerate after spawning. Stay free to RG even before a
    // projectile enters the short contact forecast, including air 236.
    if (skill == 3 && other == 9 && id == 12 && e.distance > 65 &&
        (SayuriShot(e.foe) || e.shot <= 20)) {
        dash = think = walk = 0;
        return e.height ? Back : Down;
    }
    if ((id == 10 || id == 22) && CanEatJam(e, seen)) {
        dash = think = walk = 0;
        return kInputD;
    }
    int pressure = Pressure(e);
    if (pressure >= 0)
        return pressure;
    // Meet a rising 66 with a jump only when the throw can reach it.
    bool intercept = e.foe == kDashForward && styles[other].dash == Rise && e.otherFall <= 0;
    if (e.self <= kCrouch && e.seal < 3 && skill >= 2 && seen >= l.reaction &&
        (intercept || (skill == 3 && recovering)) &&
        (e.airThrow == AirThrow::Jump || e.airThrow == AirThrow::JumpForward)) {
        ++stats.antiAir;
        dash = think = 0;
        return e.airThrow == AirThrow::Jump ? Up : Up | F;
    }
    // The normal six-frame anti-air check is too late for sleeping
    // Nayuki's 2C. Interrupt walking as soon as a jump enters its arc.
    if ((id == 10 || id == 22) && e.intercept2C && !e.invulnerable && e.cancellable &&
        e.shot > 16 && e.strike > 15 && seen >= l.reaction) {
        ++stats.antiAir;
        think = dash = 0;
        return Down | C;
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
    // Start the two taps while ascending so the second is above the
    // character's air dash height threshold. Wait for the actual dash.
    if (skill == 3 && !dash && e.self == kJumpForward && e.airDash &&
        SafeAirApproach(skill, id, other, e) && e.height >= 28 && e.height <= 45 && e.fall < 0 &&
        e.distance >= 88 && e.distance <= 160 && !e.otherHeight && !e.invulnerable &&
        e.shot > 15 && e.strike > 12)
        return Dash(e, F, 2);
    int stop = e.height ? 78 : Range(styles[id]) + 5;
    // A short 66 for j.B starts inside normal poke range. Finish the
    // second tap even when the opponent is already within reach.
    if (skill == 3 && id == 9 && e.self <= kCrouch && e.foe == kLyingDown)
        stop = 0;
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
    if (!e.recoilCounter || e.self != last || e.foe != previousFoe)
        counterPlan = Counter::Undecided;
    if (e.self != Ex::k2A)
        reply2A = -1;
    if ((id == 10 || id == 22) && skill == 3 && RollForJam(e)) {
        command = CNayuki::kCmd41236B;
        dash = think = walk = 0;
        return 0;
    }
    if (akaneJump == JumpMix::Confirm && !e.comboHits)
        akaneJump = JumpMix::None;
    if (skill == 3 && id == 4 && (e.self == CAkane::kAir236A || e.self == CAkane::kAir236B) &&
        e.rf && e.cancellable && (e.connected || e.akaneBlocked)) {
        akaneJump = e.connected ? JumpMix::Confirm : JumpMix::Low;
        command = kCmd22C;
        return 0;
    }
    if (e.comboHits) {
        // Start 5C on landing after air IC. The combo player's input
        // delay can lose this link, but it can take over during 5C.
        if (id == 4 && akaneJump == JumpMix::Confirm && e.foe == kHitAirLaunch) {
            if (e.self == kAirInstantCharge || e.self == kFall)
                return 0;
            if (e.self == kLand && e.cancellable && e.distance < 69)
                return C;
        }
        if (skill == 3 && id == 6) {
            if (e.self == CNagamori::k6B && e.connected && e.rf && e.cancellable) {
                command = kCmd22C;
                return 0;
            }
            // Rep 748. The combo player's input delay loses the link
            // after IC. Release immediately if a note already launched.
            if (e.comboHits == 1 && e.foe == kHitCrouchMedium && !e.shotOut &&
                (e.self == kInstantCharge || (e.self == kStand && last == kInstantCharge))) {
                last = e.self;
                command = kCmd236A;
                return 0;
            }
        }
        if (skill == 3 && (id == 10 || id == 22) && e.jamSetup == JamSetup::Super &&
            CanEatJam(e, 0))
            return kInputD;
        int input = ConfirmExNanase(e);
        if (input >= 0)
            return uint8_t(input);
        command = 0;
        return 0;
    }
    shotHit = 0;
    if (skill == 3 && id == 12)
        ContinueGrab(e);
    ++stats.frames;
    if (specialWait)
        --specialWait;
    if (e.self != last) {
        age = 0;
        if (Guarding(e.self) || Knockdown(e.self)) {
            dash = think = walk = 0;
            buffered = 0;
            reverse = Chance(levels[skill].reversal + (e.guard > 260 ? 20 : 0));
            stats.recoil += RG(e.self);
        }
        if (e.self >= 0xc8 && !Running(e.self, id))
            think = dash = 0;
    } else {
        ++age;
    }
    if (e.foe != previousFoe) {
        if (skill == 3 && other == 12) {
            int nextButton = 0;
            for (int i = 0; i < 4; ++i) {
                const auto& branch = grabBranches[i];
                if (previousFoe == branch.state) {
                    bool escaped = e.foe == Ex::kGrabEscaped;
                    grabA[i] += e.foe == branch.a || (escaped && grabButton == C);
                    grabB[i] += e.foe == branch.b || (escaped && grabButton == B);
                }
                if (e.foe == branch.state)
                    nextButton = Roll(grabA[i] + grabB[i] + 2) < grabB[i] + 1 ? B : C;
            }
            grabButton = nextButton;
        }
        if (skill == 3 && !walk && e.self == 0xcc && e.distance <= 55 &&
            (e.foe == kGuardStandLight || e.foe == kGuardCrouchLight)) {
            walk = 14;
            walkThrow = Chance(40 + guardHabit * 5);
        }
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
    if (skill == 3 && id == 2) {
        if (Guarding(e.self) || (e.self >= kFirstHitReaction && e.self <= kLastHitReaction) ||
            e.otherHeight || e.distance > 190 || e.foe >= kFirstCharacterAction)
            maiPressure = 0;
        else if (e.familiarAttack || e.self == CMai::kSummonFamiliar ||
                 (Guarding(e.foe) && 599 - e.room - e.distance <= 65))
            maiPressure = 26;
        else if (maiPressure)
            --maiPressure;
        if (!maiPressure || (last != e.self && e.self != kJumpForward &&
            !(maiMix == Mix::Throw && e.self <= kCrouch)))
            maiMix = Mix::None;
    }
    int input = Decide(e);
    if (skill == 3 && id == 6 && last != e.self) {
        if (e.self == CNagamori::k214A)
            ++noteLinks;
        else if (e.self >= kFirstCharacterAction || Guarding(e.self) || Knockdown(e.self))
            noteLinks = 0;
    }
    if (skill == 3 && id == 2)
        DirectFamiliar(e, input);
    if (skill == 3 && id == 12 && other == 17) {
        if (e.foe == kWakeUp) {
            wakeWatch = e.distance <= 85 ? 5 : 0;
        } else if (wakeWatch) {
            --wakeWatch;
            bool attack = e.foe >= kFirstCharacterAction;
            if (attack || Guarding(e.foe) || !wakeWatch) {
                int change = attack ? 2 : RG(e.foe) ? 1 : -1;
                wakeHabit = std::clamp(wakeHabit + change, 0, 3);
                wakeWatch = 0;
            }
        }
    }
    // On leaving blockstun, Ground can mistake a walk-in for our turn.
    // Keep a medium only if it can reach during the remaining recovery.
    if (skill == 3 && id == 12 && !e.height && !e.otherHeight &&
        (e.self <= kCrouch || e.self == kStandUp || e.self == kCrouchDown) &&
        e.distance <= styles[id].pokes[1].reach && command == kCmdNone &&
        (input == B || input == (Down | B))) {
        bool blocked = last >= kGuardStandLight && last <= kGuardCrouchHeavy;
        bool close = e.distance < styles[id].farAt;
        const Poke& medium = styles[id].pokes[(input & Down) ? 3 : (close ? 2 : 5)];
        bool punishable = e.recovery >= medium.touch && e.distance <= medium.reach &&
                          !(input == B && close && e.closeBMiss);
        // Mai and Shiori can contest close gaps with 5F mediums,
        // including the return to neutral after both sides RG a jab.
        bool jabGap = (other == 2 || other == 8) && !e.recovery && !Knockdown(e.foe);
        if ((blocked && !punishable) || jabGap) {
            input = Down | A;
            reply2A = 0;
        }
    }
    if (id == 12 && skill == 3 && input == B && e.closeBMiss && e.distance < styles[id].farAt &&
        !e.height && !e.otherHeight && e.self != kDashForward)
        input = Down | A;
    if (e.self != last && !RG(e.self))
        recoilReply = RG(last) && e.self >= kFirstCharacterAction;
    last = e.self;
    // A direct reversal can be armed while the guard animation is locked.
    if (RG(e.self) && !e.cancellable && command != kCmdNone)
        return RecoilGuard(e);
    if (skill == 3 && id == 12 && e.self == kDashForward && !e.rf && input == (Down | B))
        return Down | A;
    return uint8_t(input);
}

} // namespace efz::agent
