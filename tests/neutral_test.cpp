// Combat decisions with synthetic sightings, no game data or agent files.
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include "agent/neutral.h"
#include "efz.h"

using namespace efz::agent;

namespace {

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); \
                                  std::exit(1); } } while (false)

constexpr int F = 1, Back = 2, Down = 4, Up = 8, A = 16, B = 32, C = 64, D = 128;

Exchange Ground(int distance)
{
    Exchange e;
    e.room = 160;
    e.distance = distance;
    return e;
}

void Defence()
{
    // A fresh press only when it is safe. A closer shot beats the wind-up.
    int timed = 0;
    for (int seed = 1; seed <= 100; ++seed) {
        Neutral cpu(1, 4, 4, seed);
        auto e = Ground(150);
        e.shot = 6;
        e.heldHorizontal = true;
        if (cpu.Step(e) != Down)
            continue;
        ++timed;
        e.heldHorizontal = false;
        e.shot = 2;
        CHECK(cpu.Step(e) == (Back | Down));
        e.heldHorizontal = true;
        e.rgWindow = 52;
        e.shot = 4;
        CHECK(cpu.Step(e) == (Back | Down));
    }
    CHECK(timed > 30 && timed < 90);

    for (int mask : {1, 2}) {
        auto e = Ground(70);
        e.foe = 0xcb;
        e.self = 0x99;
        e.guardMask = mask;
        e.strike = 1;
        Neutral cpu(1, 4, 4, 1);
        cpu.Step(e);
        CHECK(cpu.Step(e) == (mask == 1 ? Back : Back | Down));
    }
}

void Reversals()
{
    auto test = [](int id, int state, bool rf, int power, int delay,
                   int expected, bool ready = true, int seal = 0) {
        Neutral cpu(id, 1, 4, 3);
        auto e = Ground(36);
        e.self = state;
        e.frozen = state == 0xa9;
        e.power = power;
        e.rf = rf;
        e.specialReady = ready;
        e.seal = seal;
        for (int t = 0; t < delay; ++t) {
            cpu.Step(e);
            CHECK(cpu.Command() == kCmdNone);
        }
        CHECK(cpu.stats.reversals == 0);
        int input = cpu.Step(e);
        CHECK(cpu.Command() == expected);
        if (expected == kCmdNone) {
            CHECK(cpu.stats.reversals == 0);
            return;
        }
        CHECK(input == 0);
        // Still frozen, then released between two displayed frames.
        CHECK(cpu.Step(e) == 0 && cpu.Command() == expected);
        e.self = kStandUp;
        e.frozen = false;
        CHECK(cpu.Step(e) == 0 && cpu.Command() == expected);
        e.self = kFirstCharacterAction;
        CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
        CHECK(cpu.stats.reversals == 1);
    };
    test(1, 0xa9, true, 0, 16, kCmd623C);
    test(1, 0xa9, false, 999, 24, kCmdNone);
    test(1, 0xa9, false, 1000, 16, CAyu::kCmd641236A);
    test(1, 0x60, true, 0, 20, kCmd623C);
    test(1, 0x60, true, 3000, 24, kCmdNone, true, 2);
    test(15, 0xa9, false, 0, 16, kCmd623A);
    test(20, 0xa9, true, 0, 16, kCmd236D);
    test(20, 0xa9, false, 3000, 24, kCmdNone);
    test(20, 0xa9, true, 3000, 24, kCmdNone, false);
    test(14, 0xa9, true, 2999, 24, kCmdNone);
    test(14, 0xa9, false, 3000, 16, CIkumi::kCmd4123641236C);
    test(21, 0x60, true, 3000, 32, kCmdNone);

    // An interruption, lost RF or a combo handoff discards an armed reversal.
    for (int interrupted : std::initializer_list<int>{kFirstHitReaction, kRecoilGuardStand, kStand}) {
        Neutral cpu(1, 4, 4, 3);
        auto e = Ground(36);
        e.self = kRecoilGuardStand;
        e.rf = true;
        for (int t = 0; t <= 16; ++t)
            cpu.Step(e);
        CHECK(cpu.Command() == kCmd623C);
        if (interrupted == kStand) {
            cpu.Reset();
            CHECK(cpu.Command() == 0);
        } else {
            e.self = interrupted;
            e.rf = interrupted != kRecoilGuardStand;
            cpu.Step(e);
            CHECK(cpu.Command() == kCmdNone);
        }
        e.self = kStandUp;
        cpu.Step(e);
        CHECK(cpu.Command() == kCmdNone);
    }
}

void Shots()
{
    auto test = [](int id, int command) {
        auto e = Ground(240);
        e.heldHorizontal = true; // walking forward used to turn 236 into 623
        int shots = 0;
        for (int seed = 1; seed <= 100; ++seed) {
            Neutral cpu(id, 1, 4, seed);
            int bits = cpu.Step(e);
            if (cpu.Command() == kCmdNone)
                continue;
            Neutral locked(id, 1, 4, seed);
            Exchange startup = e;
            startup.cancellable = false;
            locked.Step(startup);
            CHECK(locked.Command() == kCmdNone);
            ++shots;
            CHECK(bits == 0 && cpu.Command() == command);
            cpu.Step(e);
            CHECK(cpu.Command() == kCmdNone);
        }
        CHECK(shots > 0);
    };
    test(16, kCmd236A);
    test(9, kCmd236B);
    test(18, CMizukaB::kCmd41236A);
    test(23, CMisuzu::kCmd421A);
}

void Movement()
{
    // The same knockdown is a safe run-in for Ikumi. Ayu must walk so she
    // can stop on the ground. A new threat also cancels a pending second tap.
    auto e = Ground(215);
    e.foe = 0x63;
    Neutral run(14, 0, 4, 1), rise(1, 0, 4, 1);
    CHECK(run.Step(e) == F && run.Step(e) == 0 && run.Step(e) == F);
    CHECK(rise.Step(e) == F && rise.Step(e) == F && rise.Step(e) == F);
    run.Reset();
    CHECK(run.Step(e) == F);
    e.shot = 1;
    CHECK(run.Step(e) == (Back | Down));
    e.shot = 999;
    e.seal = 1;
    CHECK(run.Step(e) == F && run.Step(e) == F);

    // Start 66 from a walk with a release. Feed the observed ascent back
    // to the CPU and check the approach switches to an air normal.
    for (int id : {1, 5, 9, 10, 16, 19, 23}) {
        Neutral approach(id, 1, 4, 3);
        e = Ground(240);
        e.heldHorizontal = true;
        e.cover = true;
        CHECK(approach.Step(e) == 0);
        CHECK(approach.Step(e) == F);
        CHECK(approach.Step(e) == 0);
        CHECK(approach.Step(e) == F);
        e.self = 0xa3;
        e.distance = 64;
        e.height = 36;
        e.fall = -2;
        CHECK(approach.Step(e) == C);
    }

    Neutral guard(14, 1, 4, 5);
    e = Ground(110);
    e.foe = 0xa3;
    CHECK(guard.Step(e) == C);
    CHECK(guard.stats.antiAir == 1);
    e.height = 90;
    e.otherHeight = 84;
    e.distance = 36;
    e.foe = 5;
    CHECK(guard.Step(e) == (F | C));
}

void KaoriStep()
{
    // A shot high enough to step under, with just enough time for 656.
    auto e = Ground(115);
    e.stepClear = true;
    e.shot = 6;
    Neutral cpu(13, 1, 4, 42);
    CHECK(cpu.Step(e) == F);
    e.heldHorizontal = true;
    --e.shot;
    CHECK(cpu.Step(e) == 0);
    e.heldHorizontal = false;
    --e.shot;
    CHECK(cpu.Step(e) == F);
    e.self = 0xfa;
    e.distance = 45;
    e.shot = 1;
    for (int i = 0; i <= 5; ++i) {
        e.stepFrame = i;
        CHECK(cpu.Step(e) == 0);
    }
    e.shot = 999;
    CHECK(cpu.Step(e) == A);
    e.distance = 78;
    CHECK(cpu.Step(e) == 0);
    e.stepFrame = 6;
    CHECK(cpu.Step(e) == B);
    e.self = 0xfb;
    e.distance = 34;
    CHECK(cpu.Step(e) == A);

    // Walking requires an extra release. A low box appearing mid-input
    // must stop the dash and allow ordinary defence.
    cpu.Reset();
    e = Ground(98);
    e.stepClear = true;
    e.shot = 7;
    e.heldHorizontal = true;
    CHECK(cpu.Step(e) == 0);
    e.heldHorizontal = false;
    e.shot = 6;
    CHECK(cpu.Step(e) == F);
    e.stepClear = false;
    e.shot = 1;
    CHECK(cpu.Step(e) == (Back | Down));
    for (int i = 0; i < 5; ++i) {
        Neutral guard(i == 4 ? 1 : 13, 1, 4, 42);
        e = Ground(100);
        e.stepClear = i != 0;
        e.shot = i == 1 ? 5 : 6;
        e.heldHorizontal = i == 2;
        e.seal = i == 3;
        CHECK(guard.Step(e) != F && guard.stats.dashes == 0);
    }

    // A visible strike still requires a reaction.
    Neutral dodge(13, 1, 4, 42);
    e = Ground(100);
    e.stepClear = true;
    e.foe = 0xca;
    e.strike = 8;
    e.frozen = true;
    CHECK(dodge.Step(e) == 0);
    e.frozen = false;
    CHECK(dodge.Step(e) == F && dodge.stats.dashes == 1);
}

void Punish()
{
    for (int time : {3, 4, 5, 9}) {
        Neutral cpu(1, 4, 4, 77);
        auto e = Ground(36);
        e.foe = 0xcb;
        e.frozen = true;
        cpu.Step(e);
        e.frozen = false;
        e.recovery = time;
        int bits = cpu.Step(e);
        CHECK(cpu.stats.punishes == int(time >= 4));
        if (time == 4)
            CHECK(bits == A);
        if (time == 5 || time == 9)
            CHECK(bits == B);
    }
    // Ayu's far B reaches here, close B and the jab do not.
    Neutral cpu(1, 4, 4, 77);
    auto e = Ground(94);
    e.foe = 0xcb;
    e.frozen = true;
    cpu.Step(e);
    e.frozen = false;
    e.recovery = 7;
    CHECK(cpu.Step(e) == B && cpu.stats.punishes == 1);
}

void AllCharacters()
{
    for (int id = 0; id < 25; ++id) {
        for (int level = 1; level <= 4; ++level) {
            Neutral left(id, 24 - id, level, 42), right(id, 24 - id, level, 42);
            for (int i = 0; i < 500; ++i) {
                auto e = Ground(20 + (i * 11) % 235);
                e.foe = (i % 27 < 8) ? 0xc8 : 0;
                e.strike = e.foe ? 8 - i % 27 : 999;
                int x = left.Step(e);
                CHECK(x == right.Step(e));
                CHECK(left.Command() == right.Command());
                CHECK((x & 3) != 3 && (x & 12) != 12);
            }
        }
    }
}

} // namespace

int main()
{
    Defence();
    Reversals();
    Shots();
    Movement();
    KaoriStep();
    Punish();
    AllCharacters();
}
