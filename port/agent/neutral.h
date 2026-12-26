// Offline CPU. One decision per displayed frame, controls relative to the opponent.
// The game adapter supplies visible motion, animation data and the CPU's own resources.
#ifndef EFZ_AGENT_NEUTRAL_H
#define EFZ_AGENT_NEUTRAL_H

#include <stdint.h>

class CPlayer;

namespace efz::agent {

enum class AirThrow : uint8_t { None, Jump, JumpForward, Wait, Press };

constexpr bool HasAirThrow(int id) { return id != 19 && id != 24; } // except Kanna and Mizuka

enum class JamSetup : uint8_t { None, JumpC, Super };

struct Exchange {
    int self = 0, foe = 0; // action numbers
    int distance = 0, closing = 0, room = 0; // pixels, pixels/frame, space behind us
    int height = 0, otherHeight = 0, fall = 0, otherFall = 0; // positive above ground, down
    int hpLead = 0, guard = 0, seal = 0, power = 0;
    bool rf = false, specialReady = true, tech = false, airDash = false;
    bool frozen = false, protectedThrow = false, invulnerable = false;
    bool cover = false, shotReady = true, heldHorizontal = false;
    int rgWindow = 0; // ticks, 60..30 active, 29..1 lockout
    int strike = 999, shot = 999; // predicted contact, frames
    int recovery = 0; // after the last active box
    int guardMask = 7, shotMask = 7; // stand = 1, crouch = 2, air = 4
    int wakeIn = 0; // frames to first control after knockdown
    // Appended so earlier CPU snapshots can still consume the original prefix.
    bool stepClear = false; // Kaori's low step clears the predicted attack boxes
    int stepFrame = 0; // current animation frame, unaffected by hitstop
    bool cancellable = true; // current frame permits a command (v2)
    bool intercept2C = false; // projected into sleeping Nayuki's anti-air
    int8_t approach = 0; // opponent's approach for Mayu and EX Nanase, -3 to 3 px/frame
    AirThrow airThrow = AirThrow::None; // projected against the opponent's push box
    int jabContact[2] = {}; // RG 5A/2A in frames, -1 misses, 0 uses the style table
    int comboHits = 0; // positive only when offering a hit to the rules before handoff
    int freezeTicks = 0;
    bool connected = false, spentStrike = false, awakened = false;
    int jam = -1; // sleeping Nayuki's 0..9 gauge
    bool foeObject = false; // even a delayed projectile can interrupt 5D
    JamSetup jamSetup = JamSetup::None;
    bool blocked5C = false;
    int foeHp = 9999, foePower = 0;
    bool foeRF = false;
    // Start after the previous v2 layout, including its trailing padding.
    alignas(int) bool recoilCounter = false; // our attack was RG'd, until a pattern change
    bool recoilCancel = false; // our own grounded attack connected
    bool guardLocked = false;
    alignas(int) bool closeBMiss = false; // EX Nanase's close 5B clears the low hurtbox
    int familiarGap = -1; // Mai's idle, commandable familiar to the opponent, px
    bool familiarAttack = false, maiBlocked = false;
    int noteGap = 999; // Nagamori's persistent note to the opponent, px
    int noteCooldown = 0, explosionIn = 999, blockLeft = 0; // displayed frames
    bool lowNote = false, shortNote = false, shotOut = false, nagamoriBlocked = false;
    int leapTicks = 0; // Akane's follow-ups open after tick 52
    bool crossed = false, akaneBlocked = false, floorJab = false;
};

// The native CPU and the matrix driver use the same hit-confirm boundary.
constexpr int kCpuLead = 8;
bool ComboWindow(CPlayer* player, CPlayer* victim, uint8_t previousCommand);
JamSetup TrackJamSetup(CPlayer* player, CPlayer* foe, JamSetup previous);
bool CanConfirm(CPlayer* player, bool handed, JamSetup setup);
Exchange SeeExchange(CPlayer* self, CPlayer* foe, bool confirm = false,
                     JamSetup setup = JamSetup::None);
// After the game reads both pads, before ProcessInput. Zero leaves the parser
// untouched (stock, agents, combos and old snapshots). Returns the override
// actually applied, for deterministic fight records.
uint8_t ApplyCpuCommand(CPlayer* player, uint8_t command);

class Neutral {
public:
    Neutral(int character, int opponent, int level, uint32_t seed);
    uint8_t Step(const Exchange& e);
    // Alongside the pad byte, a special to give StartCommand this frame.
    // On a combo offer, zero hands the frame back to the combo player.
    // kCmdNone leaves movement commands intact and rejects stray specials.
    uint8_t Command() const { return command; }
    void Reset(); // round boundary or combo handoff
    struct Stats {
        int frames = 0, dashes = 0, antiAir = 0, punishes = 0, recoil = 0, reversals = 0;
    } stats;

private:
    int id, other, skill;
    uint32_t rng;
    int last = -1, previousFoe = -1, age = 0, seen = 0;
    int think = 0, hold = 0, specialWait = 0, guardHabit = 0, rushHabit = 0;
    int dash = 0, dashDir = 0, taps = 0, guardPlan = 0, lastGuard = 6;
    int slip = 0; // inputs left to complete Kaori's defensive 66
    enum class Counter { Undecided, Pass, Guard, Reverse };
    Counter counterPlan = Counter::Undecided;
    bool recoilReply = false; // the current attack was started out of RG
    int walk = 0; // remaining approach frames after a blocked 2A
    bool walkThrow = false;
    int reply2A = -1; // frames since the post-block 2A hit, -1 when not armed
    int wakeHabit = 0, wakeWatch = 0; // awake Nayuki's close wake-up replies
    int shotHit = 0; // EX Nanase 214A is hit 1 in neutral or hit 3 after 2B, 5C
    int maiPressure = 0;
    enum class Mix { None, Low, Moon, Throw };
    Mix maiMix = Mix::None;
    int noteLinks = 0;
    bool leapThrow = false;
    enum class JumpMix { None, Dive, Low, Confirm };
    JumpMix akaneJump = JumpMix::None;
    // EX Nanase's four opportunities to guess. Keep branch counts across
    // combo handoffs, like the other opponent habits.
    int grabA[4] = {}, grabB[4] = {};
    int grabButton = 0;
    // Attacking as EX Nanase. Remember the last escaped continuation
    // separately for A, AA and AB. Never inspect the captive's inputs.
    uint8_t grabFollow = 0, escapedFollow[3] = {};
    bool reverse = false, punish = false;
    uint8_t command = 0, buffered = 0;

    int Roll(int n);
    bool Chance(int percent);
    int Hold(int input, int frames);
    int Dash(const Exchange& e, int direction, int frames);
    int Guard(const Exchange& e);
    int RecoilGuard(const Exchange& e);
    int RecoilCounter(const Exchange& e);
    int KaoriStep(const Exchange& e);
    int Pressure(const Exchange& e);
    int AkaneJump(const Exchange& e);
    int AkanePressure(const Exchange& e);
    int MaiPressure(const Exchange& e);
    void DirectFamiliar(const Exchange& e, int input);
    int NagamoriPressure(const Exchange& e);
    void ContinueGrab(const Exchange& e);
    int Air(const Exchange& e);
    int Ground(const Exchange& e);
    int BaitNayuki(const Exchange& e);
    int ConfirmExNanase(const Exchange& e);
    int Decide(const Exchange& e);
};

} // namespace efz::agent
#endif
