// Offline CPU. One decision per displayed frame, controls relative to the opponent.
// The game adapter supplies visible motion, animation data and the CPU's own resources.
#ifndef EFZ_AGENT_NEUTRAL_H
#define EFZ_AGENT_NEUTRAL_H

#include <stdint.h>

class CPlayer;

namespace efz::agent {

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
    int guardMask = 3, shotMask = 3; // stand = 1, crouch = 2
    int wakeIn = 0; // opponent rising
    // Appended so earlier CPU snapshots can still consume the original prefix.
    bool stepClear = false; // Kaori's low step clears the predicted attack boxes
    int stepFrame = 0; // current animation frame, unaffected by hitstop
    bool cancellable = true; // current frame permits a command (v2)
};

// The native CPU and the matrix driver use the same hit-confirm boundary.
constexpr int kCpuLead = 8;
bool ComboWindow(CPlayer* victim);
Exchange SeeExchange(CPlayer* self, CPlayer* foe);
// After the game reads both pads, before ProcessInput. Zero leaves the parser
// untouched (stock, agents, combos and old snapshots). Returns the override
// actually applied, for deterministic fight records.
uint8_t ApplyCpuCommand(CPlayer* player, uint8_t command);

class Neutral {
public:
    Neutral(int character, int opponent, int level, uint32_t seed);
    uint8_t Step(const Exchange& e);
    // Alongside the pad byte, a special to give StartCommand this frame.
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
    int think = 0, hold = 0, shotWait = 0, guardHabit = 0, rushHabit = 0;
    int dash = 0, dashDir = 0, taps = 0, guardPlan = 0, lastGuard = 6;
    int slip = 0; // inputs left to complete Kaori's defensive 66
    bool reverse = false, punish = false;
    uint8_t command = 0, buffered = 0;

    int Roll(int n);
    bool Chance(int percent);
    int Hold(int input, int frames);
    int Dash(const Exchange& e, int direction, int frames);
    int Guard(const Exchange& e);
    int KaoriStep(const Exchange& e);
    int Air(const Exchange& e);
    int Ground(const Exchange& e);
    int Decide(const Exchange& e);
};

} // namespace efz::agent
#endif
