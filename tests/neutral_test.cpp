// Combat decisions with synthetic sightings, no game data or agent files.
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include "agent/exnanase_air.h"
#include "agent/neutral.h"
#include "agent/observe.h"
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

void RecoilCounters()
{
    auto e = Ground(53);
    e.self = CEXNanase::k5BFar;
    e.foe = kRecoilGuardCrouch;
    e.recoilCounter = e.recoilCancel = true;
    e.rf = true;
    Neutral cpu(12, 10, 4, 1);
    for (int i = 0; i < 22; ++i)
        CHECK(!cpu.Step(e) && cpu.Command() == kCmdNone);

    // A jab is visible for one frame before the level 4 reaction.
    // The cancel window has closed but RC still works in recovery.
    e.foe = kFirstCharacterAction;
    e.strike = 3;
    e.cancellable = false;
    e.guardMask = kAttackGuardCrouch;
    CHECK(cpu.Step(e) == 0);
    e.heldHorizontal = true;
    e.strike = 2;
    CHECK(cpu.Step(e) == 0);
    e.heldHorizontal = false;
    e.strike = 1;
    CHECK(cpu.Step(e) == (Back | Down) && cpu.Command() == kCmdNone);
    e.heldHorizontal = true;
    e.rgWindow = 33;
    e.strike = 3;
    e.guardMask = kAttackGuardStand;
    CHECK(cpu.Step(e) == Back); // keep an expiring window against a faster hit
    e.shot = 1;
    e.shotMask = kAttackGuardCrouch;
    CHECK(cpu.Step(e) == (Back | Down));
    e.height = 30;
    CHECK(cpu.Step(e) == Back); // even when ordinary air guard is illegal
    e.shotMask = 0;
    CHECK(cpu.Step(e) == 0);
    e.shotMask = 7;
    e.guardLocked = true;
    CHECK(cpu.Step(e) == 0);
    e.guardLocked = e.recoilCounter = false;
    CHECK(cpu.Step(e) == 0); // no RC on an ordinary block

    // A direct reversal may cancel a connected ground normal. Keep
    // guarding if the engine rejects the cancel. Never buffer past it.
    auto reply = Ground(42);
    reply.self = CEXNanase::k2B;
    reply.foe = kFirstCharacterAction;
    reply.strike = 3;
    reply.recoilCounter = reply.recoilCancel = reply.rf = true;
    int reversals = 0, locked = 0;
    for (int seed = 1; seed <= 100; ++seed) {
        Neutral ex(12, 10, 4, seed);
        CHECK(!ex.Step(reply));
        int pad = ex.Step(reply);
        if (ex.Command() == kCmd623C) {
            ++reversals;
            CHECK(pad == (Back | Down));
            CHECK(ex.Step(reply) == pad && ex.Command() == kCmd623C);
            CHECK(ex.stats.reversals == 1);
            auto lost = reply;
            lost.rf = false;
            CHECK(ex.Step(lost) == pad && ex.Command() == kCmdNone);
            lost.recoilCounter = false;
            lost.self = CEXNanase::k623C;
            CHECK(!ex.Step(lost) && ex.Command() == kCmdNone);
        }
        auto lock = reply;
        lock.rgWindow = 19;
        Neutral blocked(12, 10, 4, seed);
        blocked.Step(lock);
        blocked.Step(lock);
        locked += blocked.Command() == kCmd623C;
        lock.recoilCancel = false; // only a detached projectile was RG'd
        blocked.Step(lock);
        CHECK(blocked.Command() == kCmdNone);
    }
    CHECK(reversals > 0 && reversals < 50 && locked > 85);

    reply.self = CEXNanase::kDash2B;
    reply.foe = kRecoilGuardStand;
    reply.strike = 999;
    CHECK(!cpu.Step(reply) && cpu.Command() == kCmd22C);

    // RG -> jab -> opponent RC -> our RC. Don't jab into another RC.
    Neutral chain(12, 10, 4, 1);
    auto rg = Ground(40);
    rg.self = kRecoilGuardCrouch;
    rg.foe = kFirstCharacterAction;
    for (int i = 0; i < 16; ++i)
        chain.Step(rg);
    CHECK(chain.Step(rg) == A);
    reply.self = kFirstCharacterAction;
    reply.rf = false;
    CHECK(!chain.Step(reply));
    reply.foe = kFirstCharacterAction;
    reply.strike = 3;
    chain.Step(reply);
    CHECK(chain.Step(reply) == (Back | Down));
    rg.rf = true;
    for (int i = 0; i < 24; ++i)
        CHECK(chain.Step(rg) == (Back | Down) && chain.Command() == kCmdNone);
    rg.self = kStand;
    CHECK(chain.Step(rg) == (Back | Down));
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
    e.airThrow = AirThrow::Press;
    CHECK(guard.Step(e) == (F | C));
}

void AirThrows()
{
    for (int other : {1, 9, 23}) {
        Neutral cpu(15, other, 4, 1);
        auto e = Ground(90);
        e.foe = kDashForward;
        CHECK(cpu.Step(e) == 0); // wait for takeoff
        e.otherHeight = 6;
        e.otherFall = -4;
        e.airThrow = AirThrow::JumpForward;
        CHECK(cpu.Step(e) == (Up | F));
        CHECK(cpu.stats.antiAir == 1);
        e.self = kJumpForward;
        e.cancellable = false;
        e.airThrow = AirThrow::None;
        CHECK(cpu.Step(e) == 0); // keep C released during jump startup
        e.cancellable = true;
        e.height = 14;
        e.distance = 68;
        e.airThrow = AirThrow::Wait;
        CHECK(cpu.Step(e) == 0);
        e.distance = 61;
        e.foe = 0xcf;
        e.strike = 4;
        e.airThrow = AirThrow::Press;
        CHECK(cpu.Step(e) == (F | C)); // closes into reach during startup
        e.strike = 1;
        CHECK(cpu.Step(e) != (F | C));
        e.strike = 999;
        e.distance = 36;
        e.airThrow = AirThrow::None; // close but outside the projected box
        CHECK(cpu.Step(e) != (F | C));
    }

    auto dash = Ground(70);
    dash.foe = kDashForward;
    Neutral jump(1, 1, 4, 3), sealed(1, 1, 4, 3), low(1, 5, 4, 3);
    CHECK(jump.Step(dash) == 0);
    CHECK(low.Step(dash) == (Down | B)); // Mayu's low arc
    dash.seal = 3;
    CHECK(sealed.Step(dash) == (Down | B));
    dash.seal = 0;
    dash.otherHeight = 9;
    dash.otherFall = -4;
    dash.airThrow = AirThrow::Jump;
    CHECK(jump.Step(dash) == Up);

    for (int tech : {kAirRecoveryForward, kAirRecoveryBack}) {
        auto e = Ground(78);
        e.foe = tech;
        e.otherHeight = 90;
        e.otherFall = -2;
        e.airThrow = AirThrow::JumpForward;
        Neutral chase(12, 1, 4, 3);
        CHECK(chase.Step(e) != (Up | F));
        CHECK(chase.Step(e) == (Up | F));
        e.self = kJumpForward;
        CHECK(chase.Step(e) == 0);
        e.height = 63;
        e.airThrow = AirThrow::Wait;
        CHECK(chase.Step(e) == 0);
        e.airThrow = AirThrow::Press;
        CHECK(chase.Step(e) == (F | C));
    }
}

void ExNanaseEscapes()
{
    using Ex = CEXNanase;
    for (int id = 0; id < kCharacters; ++id) {
        Neutral cpu(id, 12, 4, 7);
        auto e = Ground(40);
        e.self = kThrownDoubledOver;
        for (int state : {Ex::kGrabHold, Ex::kGrabFollowA, Ex::kGrabFollowAA, Ex::kGrabFollowAB}) {
            e.foe = state;
            if (state == Ex::kGrabFollowAA || state == Ex::kGrabFollowAB)
                e.self = kLyingDown;
            int button = cpu.Step(e);
            CHECK(button == B || button == C);
            for (int t = 1; t < 30; ++t) {
                CHECK(cpu.Step(e) == (t % 2 ? 0 : button));
                CHECK(cpu.Command() == kCmdNone);
            }
        }
        cpu.Reset();
        e.foe = Ex::kGrabHold;
        CHECK(cpu.Step(e) != 0);
        e.foe = Ex::kGrabRelease;
        CHECK(cpu.Step(e) == 0);
        e.foe = Ex::kGrabHold;
        Neutral other(id, 0, 4, 7);
        CHECK(other.Step(e) == 0);
    }
    // The response learns from observed branches across handoffs.
    for (bool b : {false, true}) {
        Neutral cpu(1, 12, 4, 11);
        auto e = Ground(40);
        e.self = kThrownDoubledOver;
        int correct = 0;
        for (int i = 0; i < 50; ++i) {
            e.foe = Ex::kGrabHold;
            bool escaped = cpu.Step(e) == (b ? B : C);
            correct += escaped;
            e.foe = escaped ? Ex::kGrabEscaped : b ? Ex::kGrabFollowB : Ex::kGrabFollowA;
            cpu.Step(e);
            cpu.Reset();
        }
        CHECK(correct >= 40);
    }
}

void ExNanaseFollowUps()
{
    using Ex = CEXNanase;
    auto e = Ground(0);
    e.self = Ex::kGrabFollowA;
    e.foe = kKnockdown;
    e.stepFrame = 9;
    e.cancellable = false; // UpdatePattern reads the continuation directly
    e.power = 999;
    Neutral cpu(12, 1, 4, 7), lower(12, 1, 3, 7), other(0, 1, 4, 7);
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
    e.power = 1000;
    CHECK(lower.Step(e) == 0 && lower.Command() == kCmdNone);
    CHECK(other.Step(e) == 0 && other.Command() == kCmdNone);
    e.seal = 2;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
    e.seal = 0;
    e.foe = kAirRecoveryBack;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
    e.foe = kLyingDown;
    CHECK(cpu.Step(e) == 0);
    int choice = cpu.Command();
    CHECK(choice == kCmd236A || choice == kCmd236B);
    e.stepFrame = 10;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == choice);
    e.stepFrame = 11;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);

    for (int stage : {Ex::kGrabFollowAA, Ex::kGrabFollowAB}) {
        int switched = 0, a = 0;
        for (int seed = 1; seed <= 100; ++seed) {
            Neutral follow(12, 1, 4, seed);
            e.self = stage;
            e.power = 1999;
            e.stepFrame = 1;
            CHECK(follow.Step(e) == 0 && follow.Command() == kCmdNone);
            e.power -= 1000;
            e.stepFrame = 2;
            CHECK(follow.Step(e) == 0 && follow.Command() == kCmdNone);
            e.power = 1000;
            e.stepFrame = stage == Ex::kGrabFollowAA ? 7 : 8;
            CHECK(follow.Step(e) == 0);
            int first = follow.Command();
            CHECK(first == Ex::kCmd236236A || first == Ex::kCmd236236B);
            a += first == Ex::kCmd236236A;
            e.self = Ex::kGrabEscaped;
            e.foe = kAirRecoveryBack;
            CHECK(follow.Step(e) == 0 && follow.Command() == kCmdNone);
            follow.Reset();
            e.self = stage;
            e.foe = kLyingDown;
            follow.Step(e);
            CHECK(follow.Command() == Ex::kCmd236236A || follow.Command() == Ex::kCmd236236B);
            switched += follow.Command() != first;
        }
        CHECK(a > 0 && a < 100 && switched > 60);
    }
}

void RecoilReplies()
{
    // Every character's defensive RG can jab, reverse or keep guarding.
    // Vary distance through the normal, sweep and dash ranges.
    for (int id = 0; id < kCharacters; ++id) {
        for (int state : {kRecoilGuardStand, kRecoilGuardCrouch, kRecoilGuardAir}) {
            for (int distance : {30, 50, 65, 78, 90, 105, 160}) {
                Neutral cpu(id, 4, 4, distance);
                auto e = Ground(distance);
                e.self = state;
                e.height = state == kRecoilGuardAir ? 40 : 0;
                e.foe = CAkane::k5C;
                e.recovery = 15;
                for (int t = 0; t <= 42; ++t) {
                    e.frozen = t < 20;
                    e.cancellable = t >= 22;
                    if (t == 42)
                        e.self = e.height ? kFall : kStand;
                    int input = cpu.Step(e);
                    if (cpu.Command() != kCmdNone) {
                        if (id == 0)
                            CHECK(cpu.Command() == kCmd623A);
                        if (e.cancellable)
                            CHECK(input == 0);
                    } else if (input & A) {
                        CHECK(e.cancellable && (input == A || input == (Down | A)));
                    } else {
                        CHECK(input == Back || input == (Back | Down));
                    }
                    if (!e.cancellable)
                        CHECK(input & Back);
                }
            }
        }
    }

    auto reply = [](int distance, int strike, int shot = 999) {
        Neutral cpu(12, 4, 4, 3);
        auto e = Ground(distance);
        e.self = kRecoilGuardCrouch;
        e.foe = CAkane::k5C;
        e.strike = strike;
        e.shot = shot;
        e.cancellable = false;
        for (int t = 0; t < 22; ++t)
            CHECK(cpu.Step(e) == (Back | Down));
        e.cancellable = true;
        return cpu.Step(e);
    };
    CHECK(reply(45, 5) == A);
    CHECK(reply(65, 5) == (Down | A));
    CHECK(reply(66, 15) == (Back | Down));
    CHECK(reply(45, 4) == (Back | Down));
    CHECK(reply(45, 8, 3) == (Back | Down));

    // Mishio's extended far B can be jabbed beyond idle reach.
    Neutral extended(12, 15, 4, 1);
    auto far = Ground(100);
    far.self = kRecoilGuardCrouch;
    far.foe = CMishio::k5BFar;
    far.cancellable = false;
    for (int t = 0; t < 22; ++t)
        extended.Step(far);
    far.cancellable = true;
    far.jabContact[0] = 4;
    far.jabContact[1] = -1;
    CHECK(extended.Step(far) == A);
    far.spentStrike = true;
    CHECK(extended.Step(far) == (Down | B));
    far.shot = 9;
    CHECK(extended.Step(far) == A);
    far.shot = 999;
    far.distance = 119;
    CHECK(extended.Step(far) == A);
    far.distance = 40;
    far.jabContact[0] = -1;
    CHECK(extended.Step(far) == (Back | Down));

    // Once we are out of RG, the next independent punish can use B.
    Neutral cpu(12, 4, 4, 1);
    auto e = Ground(75);
    e.self = kRecoilGuardStand;
    e.foe = CAkane::k5C;
    e.recovery = 12;
    cpu.Step(e);
    e.self = kStand;
    CHECK(cpu.Step(e) == (Back | Down));
    CHECK(cpu.Step(e) == B);
}

void RecoilDefence()
{
    // The second hit can land after the freeze but before RG cancels.
    // Even a buffered RF reversal needs to keep the correct guard.
    for (bool rf : {false, true}) {
        Neutral cpu(12, 4, 4, 3);
        auto e = Ground(65);
        e.self = kRecoilGuardCrouch;
        e.foe = CAkane::k5C;
        e.cancellable = false;
        e.rf = rf;
        e.strike = 2;
        for (int t = 0; t <= 21; ++t) {
            e.frozen = t < 20;
            CHECK(cpu.Step(e) == (Back | Down));
        }
        CHECK(cpu.Command() == (rf ? kCmd623C : kCmdNone));
        e.guardMask = 1;
        CHECK(cpu.Step(e) == Back);
        e.cancellable = true;
        e.self = kCrouch;
        cpu.Step(e);
        CHECK(cpu.Command() == (rf ? kCmd623C : kCmdNone));
    }

    auto air = Ground(70);
    air.height = 48;
    air.self = kFall;
    air.foe = CMishio::k5C;
    air.heldHorizontal = true;
    air.guardMask = 3;
    air.strike = 5;
    Neutral cpu(12, 15, 4, 6);
    cpu.Step(air);
    CHECK(cpu.Step(air) == 0);
    air.heldHorizontal = false;
    air.strike = 4;
    CHECK(cpu.Step(air) == Back);
    air.heldHorizontal = true;
    air.rgWindow = 57;
    CHECK(cpu.Step(air) == Back);
    air.shotMask = 3;
    air.shot = 2;
    air.rgWindow = 0;
    CHECK(cpu.Step(air) == 0);
    air.shot = 1;
    CHECK(cpu.Step(air) == Back);
}

void ExNanaseCloseB()
{
    int highs = 0;
    for (int seed = 1; seed <= 48; ++seed) {
        auto choose = [seed](Exchange e, int level = 4) {
            Neutral cpu(12, 14, level, seed);
            return cpu.Step(e);
        };
        auto e = Ground(42);
        e.foe = kCrouch;
        int normal = choose(e);
        int lower = choose(e, 3);
        e.closeBMiss = true;
        CHECK(choose(e) == (normal == B ? Down | A : normal));
        CHECK(choose(e, 3) == lower);
        highs += normal == B;
        e.distance = 50;
        int far = choose(e);
        e.closeBMiss = false;
        CHECK(choose(e) == far);
    }
    CHECK(highs > 0);
}

void ExNanaseSpacing()
{
    using Ex = CEXNanase;
    int tips = 0, charges = 0, shots = 0;
    for (int seed = 1; seed <= 100; ++seed) {
        auto poke = [seed](Exchange e) {
            Neutral cpu(12, 1, 4, seed);
            return cpu.Step(e);
        };
        auto e = Ground(183);
        tips += poke(e) == (F | C);
        e.foe = kCrouch;
        CHECK(poke(e) != (F | C));
        e.distance = 141;
        e.self = kWalkForward;
        CHECK(poke(e) != (F | C));
        e.rf = true;
        charges += poke(e) == (F | C);
        e.self = kDashForward;
        CHECK(poke(e) == (Down | B));
        e.rf = false;
        CHECK(poke(e) == F);
        e.distance = 75;
        CHECK(poke(e) == (Down | A));

        for (int foe : {kWalkForward, kJumpForward, kDashForward, kWalkBack}) {
            Neutral cpu(12, 1, 4, seed);
            auto shot = Ground(165);
            shot.foe = foe;
            shot.approach = 2;
            cpu.Step(shot);
            if (cpu.Command() == kCmd214A) {
                CHECK(foe == kWalkForward);
                ++shots;
            }
        }
        auto hop = Ground(135);
        hop.self = kJumpForward;
        hop.airDash = true;
        hop.height = 32;
        hop.fall = -8;
        Neutral safe(12, 15, 4, seed);
        CHECK(safe.Step(hop) != F);
        hop.cover = true;
        Neutral covered(12, 15, 4, seed);
        CHECK(covered.Step(hop) == F);
    }
    CHECK(tips && charges && shots);

    Neutral cpu(12, 1, 4, 1);
    auto e = Ground(100);
    e.frozen = true;
    e.foe = kGuardCrouchHeavy;
    for (int move : {Ex::k6C, Ex::kDash2B}) {
        e.self = move;
        e.rf = false;
        CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
        e.rf = true;
        CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd22C);
    }
    e.foe = kStand;
    e.room = 450;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
    e.self = Ex::k6C;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd22C);
    e.foe = kHitAirLaunch;
    e.self = kInstantCharge;
    e.rf = false;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd22C);
    e.self = kStand;
    e.frozen = false;
    CHECK(cpu.Step(e) == (F | C) && cpu.Command() == kCmdNone);
}

void ExNanaseApproach()
{
    // Even with a life deficit, keep guard available as far 5B recovers.
    auto dashes = [](int foe, int distance, bool cover = false, int level = 4) {
        int count = 0;
        for (int seed = 1; seed <= 64; ++seed) {
            Neutral cpu(12, 15, level, seed);
            auto e = Ground(distance);
            e.foe = foe;
            e.hpLead = -1200;
            e.cover = cover;
            if (foe == CMishio::k5BFar)
                e.recovery = 2;
            cpu.Step(e);
            count += cpu.stats.dashes;
        }
        return count;
    };
    CHECK(!dashes(CMishio::k5BFar, 145));
    CHECK(!dashes(kWalkForward, 225));
    CHECK(dashes(kWalkForward, 226));
    CHECK(dashes(kWalkForward, 150, true));
    CHECK(dashes(kWalkForward, 150, false, 3));
    CHECK(!dashes(kKnockdown, 260));
    CHECK(!dashes(kLyingDown, 260));

    // Leave 2B available for punishment or when a shot covers the approach.
    auto e = Ground(105);
    e.hpLead = -1200;
    Neutral walking(12, 15, 4, 3);
    CHECK(walking.Step(e) == F);
    e.cover = true;
    Neutral covered(12, 15, 4, 3);
    CHECK(covered.Step(e) == (Down | B));
    e.cover = false;
    e.foe = CMishio::k5BFar;
    e.recovery = 12;
    Neutral punish(12, 15, 4, 3);
    punish.Step(e);
    CHECK(punish.Step(e) == (Down | B));

    auto interrupt = [](int foe, int distance, int strike, int shot = 999) {
        Neutral cpu(12, 15, 4, 3);
        auto e = Ground(distance);
        e.self = kDashForward;
        e.foe = foe;
        e.strike = strike;
        e.shot = shot;
        return cpu.Step(e);
    };
    CHECK(interrupt(CMishio::k5A, 105, 5) == (Down | A));
    CHECK(interrupt(CMishio::k5BFar, 133, 6) == (Down | A));
    CHECK(interrupt(CMishio::kDashA, 105, 3) != (Down | A));
    CHECK(interrupt(CMishio::k5A, 105, 5, 3) != (Down | A));
}

void AgainstMai()
{
    // Both fighters are back in neutral after the last RG. Even
    // without a recent block, 2A beats Mai's 5F close B to contact.
    auto close = Ground(41);
    close.self = close.foe = kCrouch;
    Neutral cpu(12, 2, 4, 1);
    CHECK(cpu.Step(close) == (Down | A));
    close.self = CEXNanase::k2A;
    close.foe = kHitStandLowLight;
    close.connected = true;
    close.comboHits = 1;
    for (int t = 0; t <= kCpuLead; ++t)
        CHECK(cpu.Step(close) == (t == kCpuLead ? B : 0));

    int inRange = 0, covered = 0;
    for (int seed = 1; seed <= 32; ++seed) {
        auto poke = [seed](int distance, bool cover) {
            Neutral player(12, 2, 4, seed);
            auto e = Ground(distance);
            e.foe = kWalkForward;
            e.closing = 3;
            e.cover = cover;
            return player.Step(e);
        };
        CHECK(poke(94, false) != B);
        inRange += poke(82, false) == B;
        covered += poke(94, true) == B;
    }
    CHECK(inRange && covered);

    // A 6C hit can leave EX Nanase free to dash just before the
    // familiar gains its first attack box. Wait through that gap.
    for (int action : {CMai::k623A, CMai::k623B, CMai::k623C}) {
        Neutral wait(12, 2, 4, 1);
        auto e = Ground(144);
        e.foe = action;
        e.self = kHitCrouchHeavy;
        for (int t = 0; t < 23; ++t)
            wait.Step(e);
        e.self = kCrouch;
        for (int t = 23; t <= 30; ++t)
            CHECK(wait.Step(e) == (Back | Down));
        CHECK(!wait.stats.dashes);
    }
}

void AgainstAyu()
{
    // No uncovered 2B or far 5B race. Allow a real whiff punish.
    for (int seed = 1; seed <= 32; ++seed) {
        auto e = Ground(95);
        Neutral cpu(12, 1, 4, seed);
        CHECK(cpu.Step(e) == F);
        e.distance = 55;
        CHECK(cpu.Step(e) == (Down | A));
        e.distance = 150;
        e.airDash = true;
        for (int i = 0; i < 12; ++i)
            CHECK(!(cpu.Step(e) & Up));
        CHECK(cpu.stats.dashes == 0);
    }
    Neutral punish(12, 1, 4, 1);
    auto e = Ground(95);
    e.foe = CAyu::k5BFar;
    e.recovery = 14;
    punish.Step(e);
    CHECK(punish.Step(e) == (Down | B));

    // Start 214A after blocking the first far B, before Ayu can repeat it.
    auto poke = Ground(118);
    poke.self = kCrouch;
    poke.foe = CAyu::k5BFar;
    poke.spentStrike = true;
    poke.recovery = 2;
    auto response = [](Exchange e, int level = 4) {
        Neutral cpu(12, 1, level, 1);
        cpu.Step(e);
        return cpu.Command();
    };
    CHECK(response(poke) == kCmd214A);
    CHECK(response(poke, 3) != kCmd214A);
    for (int d : {105, 111, 133}) {
        auto unsafe = poke;
        unsafe.distance = d;
        CHECK(response(unsafe) != kCmd214A);
    }
    auto unsafe = poke;
    unsafe.spentStrike = false;
    CHECK(response(unsafe) != kCmd214A);
    unsafe = poke;
    unsafe.shot = 12;
    CHECK(response(unsafe) != kCmd214A);
    unsafe = poke;
    unsafe.seal = 2;
    CHECK(response(unsafe) != kCmd214A);

    // Do not swing 2C under a descending Ayu, even after reaction time.
    for (int action : {int(kFall), int(CAyu::kJumpA), int(kAirRecoveryForward),
                       int(kAirRecoveryBack), int(kAirDashForward)}) {
        Neutral defender(12, 1, 4, 1);
        auto jump = Ground(64);
        jump.foe = action;
        jump.otherHeight = 110;
        jump.otherFall = 4;
        jump.closing = 3;
        bool swung = false;
        for (int frame = 0; frame < 6; ++frame) {
            int reply = defender.Step(jump);
            if (action != kAirDashForward)
                CHECK(reply == Back);
            swung |= reply == (Down | C);
        }
        CHECK(swung == (action == kAirDashForward));
    }

    // Re-arm RG for 2B. Do not try to throw the rising 623 or
    // release ordinary air guard between its hits.
    e = Ground(55);
    e.self = kFall;
    e.height = 50;
    e.foe = CAyu::k2B;
    e.strike = 6;
    e.guardMask = 3;
    e.heldHorizontal = true;
    Neutral cpu(12, 1, 4, 1);
    CHECK(cpu.Step(e) == 0);
    e.heldHorizontal = false;
    CHECK(cpu.Step(e) == Back);
    e.rgWindow = 53;
    e.strike = 1;
    CHECK(cpu.Step(e) == Back);
    e.guardMask = 7;
    e.airThrow = AirThrow::Press;
    e.strike = 5;
    e.otherHeight = 38;
    for (int move : {CAyu::k623A, CAyu::k623B, CAyu::k623C, CAyu::kAir623C}) {
        e.foe = move;
        CHECK(cpu.Step(e) == Back);
    }
}

void ExNanaseAirButtons()
{
    auto choice = [](int height, int foeHeight, int fall, int foeFall) {
        Neutral cpu(12, 1, 4, 1);
        auto e = Ground(46);
        e.self = kFall;
        e.foe = foeHeight ? kFall : kStand;
        e.height = height;
        e.otherHeight = foeHeight;
        e.fall = fall;
        e.otherFall = foeFall;
        return cpu.Step(e);
    };
    CHECK(choice(60, 60, 0, 0) == A);
    CHECK(choice(60, 108, 0, 0) == B);
    CHECK(choice(60, 108, 0, 5) != B);
    CHECK(choice(73, 0, 2, 0) == C);
}

void AgainstSayuri()
{
    for (int seed = 1; seed <= 64; ++seed) {
        Neutral cpu(12, 9, 4, seed);
        auto e = Ground(100);
        e.hpLead = -1500;
        CHECK(cpu.Step(e) == F);
        e.distance = 160;
        for (int t = 0; t < 12; ++t)
            CHECK(!(cpu.Step(e) & Up));
        CHECK(cpu.stats.dashes == 0);
    }

    // Respect the startup even when there is no flying object yet.
    for (int action : {CSayuri::k236A, CSayuri::k236B, CSayuri::k236C,
                       CSayuri::kAir236A, CSayuri::kAir236B, CSayuri::kAir236C}) {
        Neutral cpu(12, 9, 4, 1);
        auto e = Ground(155);
        e.foe = action;
        e.otherHeight = action >= CSayuri::kAir236A ? 60 : 0;
        CHECK(cpu.Step(e) == Down);
        e.foe = kStand;
        e.shot = 18;
        CHECK(cpu.Step(e) == Down);
        e.shot = 1;
        CHECK(cpu.Step(e) == (Back | Down));
    }
    Neutral wait(12, 9, 4, 1);
    auto e = Ground(50);
    e.foe = CSayuri::k214Parry;
    wait.Step(e);
    CHECK(wait.Step(e) == F);
    e.distance = 42;
    for (int t = 0; t < 22; ++t)
        CHECK(wait.Step(e) == 0);
    CHECK(wait.Command() == kCmdNone);
    e.recovery = 21;
    CHECK(wait.Step(e) == B);
    e.distance = 83;
    CHECK(wait.Step(e) == (Down | B));
    e.recovery = 8;
    CHECK(wait.Step(e) == F);
    e.recovery = 21;
    e.shot = 1;
    CHECK(wait.Step(e) == (Back | Down));

    Neutral rg(12, 9, 4, 1);
    e = Ground(98);
    e.self = kRecoilGuardCrouch;
    e.foe = CSayuri::k2B;
    e.jabContact[0] = 4;
    for (int i = 0; i < 16; ++i)
        rg.Step(e);
    CHECK(rg.Step(e) == A);
    e.spentStrike = true;
    CHECK(rg.Step(e) == (Down | B));
    e.shot = 8;
    CHECK(rg.Step(e) == A);
}

void ExNanaseWakeBait()
{
    using N = CNayukiB;
    Neutral cpu(12, 17, 4, 1);
    auto setup = Ground(90);
    setup.foe = kLyingDown;
    setup.wakeIn = 38;
    CHECK(cpu.Step(setup) == (Up | F));
    setup.foeRF = true;
    CHECK(cpu.Step(setup) == F);
    setup.wakeIn = 48;
    CHECK(cpu.Step(setup) == (Up | F));

    auto land = Ground(35);
    land.foe = kWakeUp;
    land.wakeIn = 4;
    land.self = kLand;
    auto afterJump = [](Neutral& cpu, Exchange land) {
        auto air = land;
        air.self = CEXNanase::kJumpC;
        air.height = 5;
        ++air.wakeIn;
        cpu.Step(air);
        return cpu.Step(land);
    };
    land.foeRF = true;
    CHECK(afterJump(cpu, land) == Down);
    land.foeRF = false;
    land.foePower = 2000;
    CHECK(afterJump(cpu, land) == Down);
    land.foePower = 1999;
    CHECK(afterJump(cpu, land) == (Down | A));
    auto rise = Ground(35);
    rise.foe = N::k2B;
    rise.strike = 5;
    rise.guardMask = kAttackGuardCrouch;
    CHECK(cpu.Step(rise) == (Back | Down));
    cpu.Reset(); // combo handoff keeps the read, not the current watch
    CHECK(afterJump(cpu, land) == Down);
    cpu.Step(Ground(35));
    rise.foe = kGuardCrouchLight;
    rise.strike = 999;
    cpu.Step(rise);
    cpu.Reset();
    CHECK(afterJump(cpu, land) == (Down | A));

    // A first RG must not spend a reversal or jab into another swing.
    for (int move : {N::k623C, N::k412C, N::k214C}) {
        Neutral wait(12, 17, 4, 2);
        auto e = Ground(35);
        e.foe = move;
        e.self = kRecoilGuardStand;
        e.rf = true;
        e.otherHeight = 28;
        for (int t = 0; t < 24; ++t) {
            CHECK(wait.Step(e) == (move == N::k623C ? Back | Down : Back));
            CHECK(wait.Command() == kCmdNone);
        }
        e.self = kStand;
        e.distance = 65;
        e.recovery = 12;
        CHECK(wait.Step(e) == F);
        e.otherHeight = 0;
        e.recovery = 7;
        CHECK(wait.Step(e) == B);
        CHECK(wait.stats.punishes == 1);
        e.recovery = 3;
        CHECK(wait.Step(e) == 0);
    }
    auto super = Ground(70);
    super.foe = N::k236236B;
    super.recovery = 15;
    super.foeObject = true;
    CHECK(cpu.Step(super) == (Back | Down));

    auto rush = Ground(25);
    rush.foe = N::k412C;
    rush.self = kGuardStandHeavy;
    rush.strike = 0;
    CHECK(cpu.Step(rush) == (Back | Down));
    rush.self = kGuardCrouchHeavy;
    rush.guardMask = kAttackGuardStand | kAttackGuardAir;
    rush.strike = 2;
    CHECK(cpu.Step(rush) == Back);
}

void ExNanaseJumpIn()
{
    // Take off from either side of the jump's travel distance. In both
    // cases landing cancels the active j.C before the opponent rises.
    for (int gap : {55, 125}) {
        Neutral cpu(12, 17, 4, 1);
        auto e = Ground(gap);
        e.foe = kLyingDown;
        e.invulnerable = true;
        e.wakeIn = 48;
        CHECK(cpu.Step(e) == (Up | F));
        e.self = kJumpForward;
        e.foe = kWakeUp;
        e.height = 70;
        e.fall = 4;
        e.distance = gap < 100 ? 20 : 50;
        e.wakeIn = 14;
        CHECK(cpu.Step(e) == C);
        e.self = CEXNanase::kJumpC;
        e.height = 5;
        e.wakeIn = 5;
        CHECK(cpu.Step(e) == 0);
        e.self = kLand;
        e.height = e.fall = 0;
        e.distance = gap < 100 ? 45 : 25;
        e.wakeIn = 4;
        auto threatened = cpu;
        auto distant = cpu;
        CHECK(cpu.Step(e) == (Down | A));
        CHECK(cpu.Command() == kCmdNone);
        e.distance = 70;
        CHECK(!(distant.Step(e) & A));
        e.distance = 30;
        e.shot = 1;
        CHECK(threatened.Step(e) == (Back | Down));
    }
    int early = 0;
    for (int seed = 1; seed <= 50; ++seed) {
        auto e = Ground(90);
        e.foe = kLyingDown;
        e.wakeIn = 48;
        Neutral cpu(12, 1, 4, seed);
        early += cpu.Step(e) == (Up | F);
        e.awakened = true;
        Neutral awakened(12, 17, 4, seed);
        CHECK(!(awakened.Step(e) & Up));
    }
    CHECK(early > 0 && early < 50);
    for (int gap : {76, 100}) {
        Neutral cpu(12, 1, 4, 1);
        auto e = Ground(gap);
        e.foe = kLyingDown;
        e.invulnerable = true;
        e.wakeIn = 39;
        CHECK(cpu.Step(e) == 0);
        e.wakeIn = 38;
        CHECK(cpu.Step(e) == (Up | F));
        e.self = kJumpForward;
        e.height = 87;
        e.distance = gap - 50;
        e.foe = kWakeUp;
        e.wakeIn = 15;
        CHECK(cpu.Step(e) == 0);
        e.wakeIn = 14;
        e.fall = -2;
        CHECK(cpu.Step(e) == 0);
        e.fall = 1;
        CHECK(cpu.Step(e) == C);
    }
    auto e = Ground(78);
    e.foe = kLyingDown;
    e.wakeIn = 38;
    e.seal = 3;
    Neutral sealed(12, 1, 4, 1);
    CHECK(!(sealed.Step(e) & Up));
    e.seal = 0;
    e.shot = 1;
    Neutral threatened(12, 1, 4, 1);
    CHECK(threatened.Step(e) == (Back | Down));
}

void NagamoriPressure()
{
    using N = CNagamori;
    Neutral cpu(6, 12, 4, 11);
    auto e = Ground(30);
    e.room = 569;
    e.foe = kKnockdown;
    e.wakeIn = 60;
    e.power = 1000;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == N::kCmd214214A);
    e.noteGap = 0;
    e.foe = kLyingDown;
    e.wakeIn = 35;
    e.power = 51;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd214A);
    e.power = 50;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
    e.foe = kWakeUp;
    e.wakeIn = 7;
    e.lowNote = true;
    CHECK(cpu.Step(e) == (Down | C));
    e.noteCooldown = 15;
    CHECK(cpu.Step(e) != (Down | C));
    e.shortNote = true;
    CHECK(cpu.Step(e) == (Down | C));
    e.shotOut = true;
    CHECK(cpu.Step(e) != (Down | C));

    // A blocked 2C can place the short note before the first blast.
    e.shotOut = false;
    e.shortNote = false;
    e.power = 250;
    e.wakeIn = 0;
    e.foe = kGuardCrouchHeavy;
    e.self = N::k2C;
    e.blockLeft = 21;
    e.explosionIn = 13;
    e.nagamoriBlocked = true;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd214A);
    e.nagamoriBlocked = false;
    e.self = N::k214A;
    cpu.Step(e);
    e.self = kStand;
    e.distance = 70;
    e.room = 529;
    e.blockLeft = 11;
    e.explosionIn = 6;
    CHECK(cpu.Step(e) != (F | B));
    e.rf = true;
    e.blockLeft = 3;
    CHECK(cpu.Step(e) != (F | B));
    e.blockLeft = 11;
    CHECK(cpu.Step(e) == (F | B));
    e.self = N::k6B;
    e.foe = kGuardStandMedium;
    e.nagamoriBlocked = true;
    e.frozen = true;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd22C);

    // On hit, cover the first post-IC frame. An intervening explosion
    // hands an airborne victim straight to the combo controller.
    e.nagamoriBlocked = false;
    e.foe = kHitCrouchMedium;
    e.comboHits = 1;
    e.connected = true;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd22C);
    e.rf = e.connected = false;
    e.self = kInstantCharge;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd236A);
    e.frozen = false;
    e.self = kStand;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd236A);
    e.self = N::k236A;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == 0);
    e.self = kInstantCharge;
    e.comboHits = 2;
    e.foe = kHitAirLaunch;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == 0);

    // Two 24F placements advance the 17F fuse from 14 to 7 to 0.
    // Place across the zero only if the long note can relay the blast.
    cpu.Reset();
    e = Ground(99);
    e.room = 500;
    e.foe = kGuardCrouchHeavy;
    e.noteGap = 50;
    e.power = 350;
    e.blockLeft = 12;
    e.explosionIn = 7;
    e.noteCooldown = 13;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd214A);
    e.self = N::k214A;
    cpu.Step(e);
    e.self = kStand;
    e.blockLeft = 5;
    e.explosionIn = 0;
    e.noteCooldown = 4;
    cpu.Step(e);
    CHECK(cpu.Command() != kCmd214A);
    e.noteCooldown = 0;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd214A);
    for (int i = 2; i <= 6; ++i) {
        e.self = N::k214A;
        cpu.Step(e);
        e.self = kStand;
        e.blockLeft = 16;
        e.explosionIn = 10;
        if (i < 6)
            CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd214A);
    }
    CHECK(cpu.Step(e) == F && cpu.Command() == kCmdNone);
    CHECK(cpu.Step(e) == 0);
    CHECK(cpu.Step(e) == F);
    e.self = kDashForward;
    e.distance = 92;
    CHECK(cpu.Step(e) == (Down | A));

    // The last relay can also cover a walk into 6B range. After IC
    // stay close and delay 2C with another low while the note is high.
    cpu.Reset();
    e = Ground(89);
    e.room = 510;
    e.foe = kGuardCrouchHeavy;
    e.noteGap = 35;
    e.rf = true;
    e.blockLeft = 12;
    e.explosionIn = 6;
    CHECK(cpu.Step(e) == F);
    e.distance = 80;
    e.room = 519;
    e.explosionIn = 3;
    CHECK(cpu.Step(e) == (F | B));
    e.distance = 39;
    e.room = 560;
    e.explosionIn = 999;
    e.rf = false;
    e.noteCooldown = 14;
    CHECK(cpu.Step(e) == F);
    e.distance = 24;
    e.room = 575;
    e.blockLeft = 7;
    CHECK(cpu.Step(e) == (Down | A));
    e.self = N::k2A;
    e.nagamoriBlocked = true;
    e.noteCooldown = 0;
    CHECK(cpu.Step(e) == (Down | A));
    e.lowNote = true;
    e.distance = 39;
    e.room = 560;
    CHECK(cpu.Step(e) == (Down | C));

    cpu.Reset();
    e = Ground(53);
    e.foe = kGuardCrouchHeavy;
    e.nagamoriBlocked = true;
    e.blockLeft = 19;
    e.power = 300;
    e.self = N::k2B;
    CHECK(cpu.Step(e) == (Down | C));
    e.self = N::k2C;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd214B);
    e.self = N::k214B;
    e.nagamoriBlocked = false;
    cpu.Step(e);
    e = Ground(108);
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd236A);
    for (int level = 1; level <= 3; ++level) {
        Neutral lower(6, 12, level, 1);
        e = Ground(30);
        e.room = 569;
        e.foe = kLyingDown;
        e.wakeIn = 48;
        e.power = 2000;
        lower.Step(e);
        CHECK(lower.Command() != N::kCmd214214A);
    }
}

void AkaneJumpMix()
{
    using K = CAkane;
    int dives = 0, lows = 0;
    for (int seed = 1; seed <= 100; ++seed) {
        Neutral cpu(4, 12, 4, seed);
        auto e = Ground(104);
        e.foe = kKnockdown;
        e.wakeIn = 54;
        e.rf = true;
        if (cpu.Step(e) != (Up | F))
            continue;
        e.self = kJumpForward;
        e.height = 41;
        e.fall = -6;
        e.wakeIn = 44;
        CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
        e.self = kFall;
        e.foe = kWakeUp;
        e.invulnerable = true;
        e.wakeIn = 13;
        e.distance = 24;
        e.fall = 8;
        Neutral close = cpu, crossed = cpu, far = cpu;
        CHECK(cpu.Step(e) == 0);
        if (cpu.Command() == kCmd236A) {
            ++dives;
            e.distance = 8;
            CHECK(close.Step(e) == 0 && close.Command() == kCmd236B);
            e.distance = 20;
            e.crossed = true;
            CHECK(crossed.Step(e) == 0 && crossed.Command() == kCmd236B);
            e.crossed = false;
            e.distance = 50;
            CHECK(far.Step(e) == 0 && far.Command() == kCmdNone);
        } else {
            ++lows;
            CHECK(cpu.Command() == kCmdNone);
            e.height = 24;
            CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
            e.self = kLand;
            e.height = 0;
            e.wakeIn = 8;
            CHECK(cpu.Step(e) == Down);
            e.self = kCrouch;
            e.wakeIn = 5;
            CHECK(cpu.Step(e) == (Down | A));
        }
    }
    CHECK(dives && lows);

    for (int dive : {K::kAir236A, K::kAir236B}) {
        auto e = Ground(28);
        e.self = dive;
        e.height = 30;
        e.rf = e.frozen = true;
        Neutral whiff(4, 12, 4, 1);
        CHECK(whiff.Step(e) == 0 && whiff.Command() == kCmdNone);
        e.foe = kGuardStandHeavy;
        e.akaneBlocked = true;
        Neutral block(4, 12, 4, 1);
        CHECK(block.Step(e) == 0 && block.Command() == kCmd22C);
        auto land = Ground(28);
        land.self = kLand;
        CHECK(block.Step(land) == (Down | A));

        Neutral hit(4, 12, 4, 1);
        e.akaneBlocked = false;
        e.connected = true;
        e.comboHits = 1;
        e.foe = kHitAirLaunch;
        e.rf = false;
        CHECK(hit.Step(e) == 0 && hit.Command() == 0);
        e.rf = true;
        CHECK(hit.Step(e) == 0 && hit.Command() == kCmd22C);
        e.connected = e.frozen = e.rf = false;
        for (int action : {kAirInstantCharge, kFall}) {
            e.self = action;
            CHECK(hit.Step(e) == 0 && hit.Command() == kCmdNone);
        }
        e.self = kLand;
        e.height = 0;
        CHECK(hit.Step(e) == C && hit.Command() == kCmdNone);
        CHECK(whiff.Step(e) == 0 && whiff.Command() == 0);
        e.self = K::k5C;
        CHECK(hit.Step(e) == 0 && hit.Command() == 0);
    }
}

void AkanePressure()
{
    using K = CAkane;
    auto block = Ground(66);
    block.self = K::k5BClose;
    block.foe = kGuardCrouchMedium;
    block.akaneBlocked = true;
    block.blockLeft = 15;
    int strikes = 0, throws = 0, drills = 0;
    for (int seed = 1; seed <= 100; ++seed) {
        Neutral cpu(4, 12, 4, seed);
        CHECK(cpu.Step(block) == 0);
        int cmd = cpu.Command();
        CHECK(cmd == kCmd214A || cmd == K::kCmd412A);
        auto e = Ground(40);
        e.self = cmd == kCmd214A ? int(K::k214A) : int(K::k412A);
        e.cancellable = false;
        e.height = 98;
        e.fall = -4;
        e.leapTicks = 51;
        CHECK(cpu.Step(e) == 0);
        e.leapTicks = 54;
        if (cmd == K::kCmd412A) {
            e.crossed = true;
            e.distance = 17;
            e.wakeIn = 22;
            CHECK(cpu.Step(e) == 0);
            e.wakeIn = 18;
            CHECK(cpu.Step(e) == (Down | C));
            ++drills;
        } else if (int input = cpu.Step(e)) {
            CHECK(input == C);
            ++strikes;
        } else {
            e.height = 76;
            e.fall = 6;
            e.distance = 21;
            e.leapTicks = 111;
            e.protectedThrow = true;
            CHECK(cpu.Step(e) == 0);
            e.protectedThrow = false;
            e.height = 69;
            e.leapTicks += 3;
            auto crossed = e;
            crossed.crossed = true;
            crossed.distance = 30;
            Neutral switched = cpu;
            CHECK(switched.Step(crossed) == C);
            CHECK(cpu.Step(e) == (Back | C));
            ++throws;
        }
    }
    CHECK(strikes && throws && drills);

    for (int state = 0; state < 4; ++state) {
        Neutral cpu(4, 12, state == 0 ? 3 : 4, 19);
        auto e = block;
        if (state == 1)
            e.akaneBlocked = false;
        if (state == 2)
            e.seal = 2;
        if (state == 3)
            e.frozen = true;
        CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
    }
    Neutral cpu(4, 12, 4, 17);
    auto e = Ground(33);
    e.foe = kLyingDown;
    e.wakeIn = 43;
    CHECK(cpu.Step(e) == Back);
    e = Ground(42);
    e.self = K::k214C;
    e.height = 97;
    e.leapTicks = 60;
    CHECK(cpu.Step(e) == 0);
    e.crossed = true;
    e.distance = 25;
    e.leapTicks = 105;
    CHECK(cpu.Step(e) == C);

    // Rep 437. The first free frame can be stand-up after the drill.
    // Only pick up a vulnerable floor pose that 2A can still reach.
    e = Ground(25);
    e.self = kStandUp;
    e.foe = kKnockdownHittable;
    CHECK(cpu.Step(e) != (Down | A));
    e.floorJab = true;
    e.protectedThrow = true;
    CHECK(cpu.Step(e) == (Down | A));
    e.self = K::k2A;
    e.foe = kHitAir;
    e.comboHits = 15;
    e.connected = true;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == 0);
    cpu.Reset();
    e = Ground(25);
    e.foe = kKnockdown;
    CHECK(cpu.Step(e) != (Down | A));
}

void MaiPressure()
{
    Neutral mai(2, 12, 4, 1);
    auto e = Ground(88);
    e.self = CMai::k2B;
    e.foe = kGuardCrouchMedium;
    // D is a pad edge on block only. It must not become a special
    // or take a confirmed hit away from the combo player.
    CHECK(mai.Step(e) == 0);
    e.maiBlocked = true;
    CHECK(mai.Step(e) == (F | D) && mai.Command() == kCmdNone);
    e.comboHits = 1;
    CHECK(mai.Step(e) == 0 && mai.Command() == 0);
    e.comboHits = 0;
    e.self = CMai::k2C;
    e.shotReady = false;
    e.familiarGap = 200;
    CHECK(mai.Step(e) == D && mai.Command() == kCmdNone);
    e.familiarGap = 42;
    e.cancellable = false;
    CHECK(mai.Step(e) == 0 && mai.Command() == CMai::kCmd412D);
    e.seal = 2;
    mai.Step(e);
    CHECK(mai.Command() == kCmdNone);
    mai.Reset();
    e.seal = 0;
    e.self = CMai::k5C;
    e.foe = kRecoilGuardCrouch;
    e.recoilCounter = true;
    for (int i = 0; i < 20; ++i) {
        mai.Step(e);
        CHECK(mai.Command() == kCmdNone);
    }
    e.foe = CEXNanase::k5BFar;
    e.strike = 3;
    mai.Step(e);
    CHECK(mai.Command() == kCmd22D);
    e.familiarGap = 115;
    mai.Step(e);
    CHECK(mai.Command() == kCmd214D);

    mai.Reset();
    e = Ground(120);
    e.room = 479;
    e.foe = kGuardCrouchHeavy;
    e.self = CMai::k6C;
    e.maiBlocked = true;
    CHECK(mai.Step(e) == 0 && mai.Command() == kCmd623A);
    e.distance = 135;
    e.room = 464;
    CHECK(mai.Step(e) == 0 && mai.Command() == kCmd623B);
    e = Ground(100);
    e.foe = kLyingDown;
    e.wakeIn = 31;
    CHECK(mai.Step(e) == 0 && mai.Command() == kCmd236B);
    e.shotReady = false;
    e.familiarAttack = true;
    e.foe = kGuardCrouchMedium;
    e.wakeIn = 0;
    CHECK(mai.Step(e) == F);
    CHECK(mai.Step(e) == 0);
    CHECK(mai.Step(e) == F);
    e.self = kDashForward;
    e.height = 3;
    CHECK(mai.Step(e) == 0);
    e = Ground(165);
    e.shotReady = false;
    e.familiarGap = 160;
    mai.Step(e);
    CHECK(mai.Command() == kCmd236D);
    e.self = kGuardCrouchLight;
    mai.Step(e);
    CHECK(mai.Command() == kCmdNone);

    int moon = 0, jumpCancel = 0, low = 0, throws = 0;
    for (int seed = 1; seed <= 100; ++seed) {
        Neutral cpu(2, 12, 4, seed);
        e = Ground(35);
        e.room = 564;
        e.foe = kLyingDown;
        e.wakeIn = 45;
        CHECK(cpu.Step(e) == D);
        e.shotReady = false;
        e.self = CMai::kSummonFamiliar;
        e.familiarGap = 35;
        cpu.Step(e);
        CHECK(cpu.Command() == kCmdNone);
        e.self = kStand;
        e.wakeIn = 20;
        if (cpu.Step(e) == (Up | F)) {
            CHECK(cpu.Command() == kCmdNone);
            e.self = kJumpForward;
            e.wakeIn = 19;
            CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
            e.height = 12;
            CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd623A);
            e.self = CMai::kAir623A;
            e.wakeIn = 15;
            CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
            e.foe = kGuardStandMedium;
            e.wakeIn = 0;
            e.frozen = true;
            CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
            e.frozen = false;
            for (int t = 2; t < 37; ++t) {
                cpu.Step(e);
                CHECK(cpu.Command() == kCmdNone);
            }
            cpu.Step(e);
            CHECK(cpu.Command() == kCmd22D);
            ++moon;
        } else {
            CHECK(cpu.Command() == CMai::kCmd412D);
        }

        cpu.Reset();
        e = Ground(26);
        e.room = 573;
        e.foe = kGuardCrouchMedium;
        e.self = CMai::k5BClose;
        e.maiBlocked = true;
        e.shotReady = false;
        e.familiarGap = 25;
        int input = cpu.Step(e);
        if (input == (Up | F)) {
            e.self = kJumpForward;
            e.maiBlocked = false;
            e.height = 10;
            CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd623A);
            ++jumpCancel;
        } else if (input == (Down | B)) {
            ++low;
        } else {
            CHECK(input == 0);
            e.self = kStand;
            e.maiBlocked = false;
            e.protectedThrow = true;
            CHECK(cpu.Step(e) == F);
            e.foe = kCrouch;
            CHECK(cpu.Step(e) == F);
            e.protectedThrow = false;
            CHECK(cpu.Step(e) == (F | C));
            ++throws;
        }
    }
    CHECK(moon > 0 && moon < 100 && jumpCancel > 0 && low > 0 && throws > 0);
}

void SayuriPressure()
{
    Neutral sayuri(9, 12, 4, 1);
    auto e = Ground(95);
    e.otherHeight = 63;
    e.otherFall = 3;
    e.foe = kFall;
    sayuri.Step(e);
    int intercept = 0;
    for (int t = 0; t < 3 && !sayuri.stats.antiAir; ++t)
        intercept = sayuri.Step(e);
    CHECK(intercept == (Down | B) && sayuri.stats.antiAir == 1);

    for (int height : {0, 100}) {
        Neutral air(9, 12, 4, 1);
        e = Ground(170);
        e.self = kFall;
        e.height = 65;
        e.otherHeight = height;
        CHECK(air.Step(e) == 0);
        CHECK(air.Command() == (height ? kCmd236A : kCmd236B));
        air.Reset();
        e.shotReady = false;
        air.Step(e);
        CHECK(air.Command() == kCmdNone);
    }

    e = Ground(97);
    e.foe = kLyingDown;
    e.wakeIn = 40;
    Neutral jump(9, 12, 4, 1);
    CHECK(jump.Step(e) == (Up | F));
    e.rf = true;
    CHECK(sayuri.Step(e) == 0 && sayuri.Command() == kCmd236A);
    e.self = CSayuri::k236A;
    e.stepFrame = 4;
    sayuri.Step(e);
    CHECK(sayuri.Command() == kCmdNone);
    e.stepFrame = 5;
    sayuri.Step(e);
    CHECK(sayuri.Command() == kCmdNone);
    e.shotReady = false;
    CHECK(sayuri.Step(e) == 0 && sayuri.Command() == kCmd22C);

    Neutral cross(9, 12, 4, 1);
    e = Ground(46);
    e.foe = kLyingDown;
    e.wakeIn = 25;
    CHECK(cross.Step(e) == F);
    CHECK(cross.Step(e) == 0);
    CHECK(cross.Step(e) == F);
    e.self = kFall;
    e.foe = kWakeUp;
    e.distance = 10;
    e.height = 42;
    e.invulnerable = true;
    e.wakeIn = 11;
    CHECK(cross.Step(e) == 0);
    e.wakeIn = 10;
    CHECK(cross.Step(e) == B);

    // The second forward press uses the first 66's input history.
    auto switchSide = [](bool cover, int room) {
        Neutral cpu(9, 12, 4, 5);
        auto dash = Ground(80);
        dash.room = room;
        dash.self = kDashForward;
        dash.foe = kWakeUp;
        dash.wakeIn = 14;
        dash.height = 30;
        dash.airDash = true;
        dash.cover = cover;
        for (int t = 0; t < 10; ++t)
            CHECK(cpu.Step(dash) == 0);
        return cpu.Step(dash);
    };
    CHECK(switchSide(true, 100) == F);
    CHECK(switchSide(false, 100) == 0);
    CHECK(switchSide(true, 519) == 0);
}

void AgainstShiori()
{
    // On the last sprites of ground ice the move can end between
    // decisions. The pad must already be guarding on the thaw tick.
    for (int state : {kEncased, kEncased2}) {
        Neutral cpu(12, 8, 4, 1);
        auto ice = Ground(34);
        ice.self = state;
        ice.foe = CShiori::k2B;
        ice.cancellable = false;
        ice.stepFrame = 2;
        ice.guardMask = kAttackGuardCrouch;
        ice.strike = 3;
        CHECK(cpu.Step(ice) == 0);
        ice.stepFrame = 3;
        CHECK(cpu.Step(ice) == (Back | Down));
        ice.stepFrame = 4;
        ice.strike = 0;
        CHECK(cpu.Step(ice) == (Back | Down));
        ice.guardMask = kAttackGuardStand;
        CHECK(cpu.Step(ice) == Back);
        ice.strike = 999;
        CHECK(cpu.Step(ice) == 0);
        ice.shot = 1;
        CHECK(cpu.Step(ice) == (Back | Down));
        ice.height = 20;
        CHECK(cpu.Step(ice) == 0);
    }

    for (int motion : {CShiori::k236A, CShiori::k236B, CShiori::k236C,
                       CShiori::kAir236A, CShiori::kAir236B, CShiori::kAir236C}) {
        auto beam = Ground(150);
        beam.foe = motion;
        Neutral cpu(12, 8, 4, 1);
        cpu.Step(beam);
        CHECK(cpu.Step(beam) == Down);
        beam.foeObject = true; // before the first active box
        CHECK(cpu.Step(beam) == (Back | Down));
        beam.shot = 0;
        CHECK(cpu.Step(beam) == (Back | Down));
        beam.shot = 999; // between hits
        CHECK(cpu.Step(beam) == (Back | Down));
        beam.height = 40;
        beam.self = kFall;
        CHECK(cpu.Step(beam) == Back);
        beam.self = CEXNanase::kJumpC;
        CHECK(cpu.Step(beam) == 0);
    }

    // Simultaneous close presses lose to Shiori's 5F mediums. Keep
    // close B for recovery punishes but use 2B on a crouching 2A hit.
    auto close = Ground(44);
    close.foe = kCrouch;
    Neutral cpu(12, 8, 4, 1);
    CHECK(cpu.Step(close) == (Down | A));
    close.self = CEXNanase::k2A;
    close.foe = kHitCrouchLight;
    close.comboHits = 1;
    close.connected = true;
    for (int t = 0; t <= kCpuLead; ++t)
        CHECK(cpu.Step(close) == (t == kCpuLead ? Down | B : 0));
    close.self = CEXNanase::k2B;
    CHECK(cpu.Step(close) == 0 && cpu.Command() == 0);
    auto punish = Ground(44);
    punish.foe = CShiori::k5C;
    punish.recovery = 14;
    cpu.Reset();
    cpu.Step(punish);
    CHECK(cpu.Step(punish) == B);

    for (int seed = 1; seed <= 32; ++seed) {
        Neutral walk(12, 8, 4, seed);
        auto gap = Ground(100);
        gap.foe = kWalkForward;
        gap.approach = 3;
        gap.closing = 3;
        CHECK(walk.Step(gap) == F);
        gap.distance = 85;
        CHECK(walk.Step(gap) == F);
        gap.distance = 65;
        CHECK(walk.Step(gap) == (Down | A));
    }
    punish.distance = 95;
    cpu.Reset();
    cpu.Step(punish);
    CHECK(cpu.Step(punish) == (Down | B));
}

void ExNanaseBlockReply()
{
    auto reply = [](Neutral& cpu, int distance) {
        auto e = Ground(distance);
        e.self = kGuardCrouchLight;
        e.foe = CNayuki::k2A;
        cpu.Step(e);
        e.self = kCrouch;
        e.foe = kWalkForward;
        e.closing = 2;
        return cpu.Step(e);
    };
    auto hit = Ground(60);
    hit.self = CEXNanase::k2A;
    hit.foe = kHitCrouchLight;
    hit.comboHits = 1;
    hit.connected = true;
    for (int other : {2, 6, 10, 17, 22}) {
        Neutral cpu(12, other, 4, 1);
        for (int distance : {49, 50}) {
            for (int pose : {kHitStandLowLight, kHitCrouchLight}) {
                cpu.Reset();
                CHECK(reply(cpu, 44) == (Down | A));
                auto confirm = hit;
                confirm.distance = distance;
                confirm.foe = pose;
                int medium = pose == kHitCrouchLight && distance < 50 ? Down | B : B;
                for (int t = 0; t <= kCpuLead; ++t)
                    CHECK(cpu.Step(confirm) == (t == kCpuLead ? medium : 0));
            }
        }
        cpu.Reset();
        CHECK(reply(cpu, 65) == (Down | A));
        for (int t = 0; t <= kCpuLead + 1; ++t) {
            CHECK(cpu.Step(hit) == (t == kCpuLead ? B : 0));
            CHECK(cpu.Command() == kCmdNone);
        }
        auto next = hit;
        next.self = CEXNanase::k5BFar;
        next.connected = false;
        CHECK(cpu.Step(next) == 0 && cpu.Command() == 0);
        cpu.Reset();
        CHECK(reply(cpu, 66) & B);
        cpu.Reset();
        CHECK(reply(cpu, 55) == (Down | A));
        auto block = hit;
        block.foe = kGuardCrouchLight;
        block.connected = false;
        block.comboHits = 0;
        CHECK(cpu.Step(block) == 0);
        cpu.Step(Ground(80));
        CHECK(cpu.Step(hit) == 0 && cpu.Command() == 0);
        cpu.Reset();
        CHECK(reply(cpu, 55) == (Down | A));
        cpu.Reset();
        CHECK(cpu.Step(hit) == 0 && cpu.Command() == 0);
    }
    // After Nagamori's 662A a short walk leaves EX Nanase 40-44 px
    // away on the first free frame. Neither medium beats the next jab.
    for (int other = 0; other < kCharacters; ++other) {
        for (int seed = 1; seed <= 16; ++seed) {
            Neutral cpu(12, other, 4, seed);
            CHECK(reply(cpu, 44) == (Down | A));
        }
    }
    for (int guard = kGuardStandLight; guard <= kGuardCrouchHeavy; ++guard) {
        Neutral cpu(12, 6, 4, 1);
        auto e = Ground(44);
        e.self = guard;
        e.foe = CNagamori::kDash2A;
        cpu.Step(e);
        e.self = kCrouch;
        e.foe = kWalkForward;
        e.closing = 3;
        CHECK(cpu.Step(e) == (Down | A));
        // A new neutral decision can use B again.
        CHECK(cpu.Step(e) & B);
    }
    for (int recovery : {2, 6}) {
        Neutral cpu(12, 6, 4, 1);
        auto e = Ground(44);
        e.self = kGuardStandHeavy;
        e.foe = CNagamori::k5C;
        cpu.Step(e);
        e.self = kStand;
        e.recovery = recovery;
        CHECK(cpu.Step(e) == (recovery == 6 ? B : Down | A));
    }
    // Nagamori's blocked level 2 super leaves 52F, but she ducks
    // under close B. Confirm the low jab even on a long recovery.
    Neutral low(12, 6, 4, 1);
    auto super = Ground(29);
    super.self = kGuardCrouchLight;
    super.foe = CNagamori::k236236Lv2;
    low.Step(super);
    super.self = kCrouch;
    super.recovery = 52;
    super.closeBMiss = true;
    CHECK(low.Step(super) == (Down | A));
    for (int t = 0; t <= kCpuLead; ++t)
        CHECK(low.Step(hit) == (t == kCpuLead ? B : 0));
    Neutral lower(12, 10, 3, 1);
    CHECK(reply(lower, 60) & B);
}

void ExNanaseConfirm()
{
    using Ex = CEXNanase;
    Neutral cpu(12, 15, 4, 1);
    auto hit = Ground(88);
    hit.self = Ex::k2B;
    hit.foe = kHitStandLowMedium;
    hit.connected = hit.rf = true;
    hit.power = 1000;
    hit.comboHits = 1;
    auto e = hit;
    e.distance = 89;
    CHECK(cpu.Step(e) == (F | C));
    e.self = Ex::k6C;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == 0);
    e = hit;
    e.foe = kHitCrouchMedium;
    e.distance = 86;
    CHECK(cpu.Step(e) == (F | C));
    e.distance = 85;
    CHECK(cpu.Step(e) == C);
    cpu.Reset();
    e.awakened = true;
    CHECK(cpu.Step(e) == (F | C));
    e.distance = 79;
    CHECK(cpu.Step(e) == C);
    cpu.Reset();
    e.self = Ex::k5C;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == 0);

    // Keep the pad neutral through startup. Only cancel confirmed hits.
    CHECK(cpu.Step(hit) == C && cpu.Command() == kCmdNone);
    e = hit;
    e.self = Ex::k5C;
    e.connected = false;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
    e.connected = true;
    e.comboHits = 2;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd214A);
    e.self = Ex::k214A;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
    e.comboHits = 3;
    e.foe = kHitBurn;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd22C);
    e.self = kInstantCharge;
    e.connected = e.rf = false;
    e.freezeTicks = 6;
    CHECK(cpu.Step(e) == F);
    e.freezeTicks = 3;
    CHECK(cpu.Step(e) == 0);
    e.self = kStand;
    e.freezeTicks = 0;
    CHECK(cpu.Step(e) == F);
    e.self = kDashForward;
    e.distance = 100;
    CHECK(cpu.Step(e) == F);
    e.distance = 81;
    CHECK(cpu.Step(e) == (Down | C));
    e.awakened = true;
    CHECK(cpu.Step(e) == F);
    e.distance = 74;
    CHECK(cpu.Step(e) == (Down | C));
    e.self = Ex::kDash2C;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
    e.connected = true;
    e.comboHits = 4;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == Ex::kCmd214214A);
    e.self = Ex::k214214Lv1;
    CHECK(cpu.Step(e) == 0 && cpu.Command() == 0);

    for (bool rf : {false, true}) {
        cpu.Reset();
        CHECK(cpu.Step(hit) == C);
        e = hit;
        e.self = Ex::k214A;
        e.rf = rf;
        e.power = rf ? 999 : 1000;
        e.comboHits = 2;
        CHECK(cpu.Step(e) == 0 && cpu.Command() == 0);
    }
    Neutral lower(12, 15, 3, 1);
    CHECK(lower.Step(hit) == 0 && lower.Command() == 0);
    Neutral unknown(12, 19, 4, 1);
    CHECK(unknown.Step(hit) == 0 && unknown.Command() == 0);
    hit.comboHits = 2;
    CHECK(cpu.Step(hit) == 0 && cpu.Command() == 0);
}

void ExNanaseAirConfirm()
{
    using Ex = CEXNanase;
    float view[kObsDim]{};
    view[34] = 12;
    view[18] = Ex::kJumpA;
    view[30] = 1 / 30.0f;
    view[39] = view[71] = 1;
    CHECK(ExNanaseAirLink::Available(view));
    view[33] = 1;
    CHECK(!ExNanaseAirLink::Available(view));
    view[33] = 0;
    view[71] = 0;
    CHECK(!ExNanaseAirLink::Available(view));
    view[71] = 1;
    view[30] = 2 / 30.0f;
    CHECK(!ExNanaseAirLink::Available(view));

    ExNanaseAirLink link{8, 12};
    CHECK(link.Input(8, Ex::kJumpA, 1, false) == B);
    CHECK(link.Input(10, Ex::kJumpB, 1, false) == 0);
    CHECK(link.Input(16, Ex::kJumpB, 2, false) == (Up | F));
    for (int t = 26; t < 38; ++t)
        CHECK(link.Input(t, kAirJumpForward, 2, true) == 0);
    CHECK(link.Input(38, kAirJumpForward, 2, true) == B);
    CHECK(link.Input(39, Ex::kJumpB, 2, true) == 0);
    CHECK(link.Input(50, Ex::kJumpB, 3, true) == C);
    CHECK(link.Input(66, Ex::kJumpC, 4, true) == F);
    CHECK(link.Input(90, kWalkForward, 4, false) == A);
    CHECK(link.Input(93, Ex::k5A, 5, false) == B);
    CHECK(link.Input(103, Ex::k5BClose, 5, false) == 0);
    CHECK(link.Input(107, Ex::k5BClose, 6, false) == B);
    CHECK(link.Input(120, Ex::k5BFar, 7, false) == (F | C));
}

void ExNanaseShotConfirm()
{
    using Ex = CEXNanase;
    auto hit = Ground(120);
    hit.self = Ex::k214A;
    hit.foe = kHitBurn;
    hit.rf = true;
    hit.comboHits = 1;
    Neutral cpu(12, 1, 4, 1);
    for (int power : {0, 1000}) {
        cpu.Reset();
        auto e = hit;
        e.power = power;
        CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
        e.connected = true;
        CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmd22C);
        e.self = kInstantCharge;
        e.connected = e.rf = false;
        e.freezeTicks = 6;
        CHECK(cpu.Step(e) == F);
        e.freezeTicks = 3;
        CHECK(cpu.Step(e) == 0);
        e.freezeTicks = 0;
        e.self = kStand;
        CHECK(cpu.Step(e) == F);
        e.self = kDashForward;
        e.distance = 95;
        CHECK(cpu.Step(e) == F);
        e.distance = 94;
        if (!power) {
            CHECK(cpu.Step(e) == B);
            e.self = Ex::kDashB;
            CHECK(cpu.Step(e) == 0 && cpu.Command() == 0);
        } else {
            CHECK(cpu.Step(e) == F);
            e.distance = 81;
            CHECK(cpu.Step(e) == (Down | C));
            e.self = Ex::kDash2C;
            CHECK(cpu.Step(e) == 0 && cpu.Command() == kCmdNone);
            e.connected = true;
            e.comboHits = 2;
            CHECK(cpu.Step(e) == 0 && cpu.Command() == Ex::kCmd214214A);
        }
    }
    cpu.Reset();
    // 214A sets attackResult even on a miss. Only a real hit can spend IC.
    auto miss = hit;
    miss.connected = true;
    miss.comboHits = 0;
    miss.foe = kGuardStandMedium;
    CHECK(cpu.Step(miss) == 0 && cpu.Command() != kCmd22C);
    hit.connected = true;
    hit.rf = false;
    CHECK(cpu.Step(hit) == 0 && cpu.Command() == 0);
    cpu.Reset();
    hit.rf = true;
    hit.seal = 1;
    CHECK(cpu.Step(hit) == 0 && cpu.Command() == 0);
}

void Pressure()
{
    int grabs = 0, jabs = 0;
    for (int seed = 1; seed <= 100; ++seed) {
        Neutral cpu(12, 1, 4, seed);
        auto e = Ground(42);
        e.self = CEXNanase::k2A;
        e.foe = kGuardCrouchLight;
        e.frozen = true;
        CHECK(cpu.Step(e) == 0);
        e.self = kStand;
        e.frozen = false;
        e.protectedThrow = true;
        CHECK(cpu.Step(e) == F);
        e.self = kWalkForward;
        e.foe = kCrouch;
        e.distance = 25;
        for (int t = 0; t < 10; ++t) {
            e.protectedThrow = t < 8;
            int input = cpu.Step(e);
            if (input == (F | C)) {
                CHECK(!e.protectedThrow);
                ++grabs;
                break;
            }
            if (input == A) {
                ++jabs;
                break;
            }
            CHECK(input == F);
        }
    }
    CHECK(grabs && jabs && grabs + jabs == 100);

    Neutral approach(12, 1, 4, 31);
    auto e = Ground(135);
    e.self = kJumpForward;
    e.airDash = true;
    e.height = 32;
    e.fall = -8;
    // Don't start the low air dash into Ayu's 2B without cover.
    Neutral exposed(12, 1, 4, 31);
    CHECK(exposed.Step(e) == 0 && exposed.stats.dashes == 0);
    e.cover = true;
    CHECK(approach.Step(e) == F);
    CHECK(approach.Step(e) == 0);
    e.height = 47;
    CHECK(approach.Step(e) == F);
    e.self = kAirDashForward;
    e.airDash = false;
    e.distance = 45;
    e.cancellable = false;
    CHECK(approach.Step(e) == 0);
    e.self = kFall;
    e.fall = 1;
    e.cancellable = true;
    CHECK(approach.Step(e) == A);
    e.self = CEXNanase::kJumpA;
    e.foe = kGuardStandLight;
    CHECK(approach.Step(e) == 0);
    e.foe = kGuardAir;
    e.otherHeight = 90;
    CHECK(approach.Step(e) == B);
    e.foe = kRecoilGuardAir;
    CHECK(approach.Step(e) == 0);
}

void NayukiJam()
{
    auto eat = [](Exchange e, int id = 10) {
        Neutral cpu(id, 12, 4, 1);
        return cpu.Step(e) == D && cpu.Command() == kCmdNone;
    };
    auto down = Ground(40);
    down.foe = kKnockdown;
    down.jam = 3;
    down.wakeIn = 65;
    CHECK(eat(down) && eat(down, 22) && !eat(down, 17));
    auto e = down;
    e.self = kStandUp;
    e.jam = 8;
    CHECK(eat(e));
    e.jam = 9;
    CHECK(!eat(e));
    e = down;
    e.foe = kLyingDown;
    e.wakeIn = 40; // enough time to gain the level, too little to guard
    CHECK(!eat(e));
    e.distance = 220;
    CHECK(eat(e));
    e.foe = kWakeUp;
    e.wakeIn = 8;
    CHECK(!eat(e));
    e = down;
    e.foeObject = true;
    CHECK(!eat(e));
    e = down;
    e.shot = 18;
    CHECK(!eat(e));
    e = down;
    e.frozen = true;
    CHECK(!eat(e));
    e = down;
    e.cancellable = false;
    CHECK(!eat(e));
    e = down;
    e.seal = 2;
    CHECK(!eat(e));
    e = down;
    e.height = 3;
    CHECK(!eat(e));
    auto idle = [](Exchange e) {
        Neutral cpu(10, 12, 4, 1);
        for (int i = 0; i < 4; ++i)
            CHECK(cpu.Step(e) != D);
        return cpu.Step(e) == D;
    };
    e = Ground(230);
    e.jam = 0;
    CHECK(!idle(e));
    e.distance = 275;
    CHECK(idle(e));
    e.closing = 2;
    CHECK(!idle(e));
    e.closing = 0;
    e.foe = kDashForward;
    CHECK(!idle(e));
    e.foe = CEXNanase::k214A;
    CHECK(!idle(e));
    e = down;
    e.self = CNayuki::k5D;
    CHECK(!eat(e));

    auto roll = [](Exchange hit, int id = 10) {
        Neutral cpu(id, 5, 4, 1);
        return !cpu.Step(hit) && cpu.Command() == CNayuki::kCmd41236B;
    };
    auto hit = Ground(22);
    hit.self = CNayuki::k5C;
    hit.foe = kHitAirLaunch;
    hit.otherHeight = 35;
    hit.comboHits = 3;
    hit.connected = hit.frozen = true;
    hit.room = 240;
    hit.wakeIn = 92;
    hit.jam = 4;
    CHECK(roll(hit) && roll(hit, 22) && !roll(hit, 17));
    for (int level : {0, 3, 9}) {
        e = hit;
        e.jam = level;
        CHECK(!roll(e));
    }
    e = hit;
    e.wakeIn = 0; // can air recover before landing
    CHECK(!roll(e));
    e = hit;
    e.room = 100;
    CHECK(!roll(e));
    e = hit;
    e.foeObject = true;
    CHECK(!roll(e));
    e = hit;
    e.cancellable = false;
    CHECK(!roll(e));
    e = hit;
    e.connected = false;
    CHECK(!roll(e));
    e = hit;
    e.self = CNayuki::k2C;
    CHECK(!roll(e));

    auto poke = Ground(150);
    poke.room = 250;
    poke.jam = 6;
    Neutral high(10, 12, 4, 1);
    CHECK(high.Step(poke) == C);
    e = hit;
    e.comboHits = 1;
    CHECK(roll(e)); // a single 5C caught the opponent airborne
    e.foe = kHitStandLowHeavy;
    e.otherHeight = e.wakeIn = 0;
    CHECK(roll(e));
    e.power = 1000;
    CHECK(!roll(e)); // keep the super route
    e.comboHits = 0;
    e.connected = false;
    e.foe = kGuardCrouchHeavy;
    e.blocked5C = true;
    CHECK(roll(e));
    e.jam = 3;
    CHECK(!roll(e));
    e.jam = 6;
    e.foe = kRecoilGuardCrouch;
    CHECK(!roll(e));

    e = poke;
    e.jam = 4;
    e.self = kLand;
    e.jamSetup = JamSetup::JumpC;
    e.foe = kHitAir;
    e.otherHeight = 180;
    e.comboHits = 10;
    CHECK(roll(e));
    e.distance = 24;
    e.jam = 3;
    CHECK(!roll(e));
    e.jam = 4;
    CHECK(roll(e));
    e.distance = 150;
    e.otherHeight = 50;
    CHECK(!roll(e)); // low enough to relaunch
    e.comboHits = 0;
    e.otherHeight = 200;
    e.foe = kAirRecoveryBack;
    CHECK(roll(e));
    e.foe = kAirRecoveryForward;
    CHECK(!roll(e));
    e.foe = kAirRecoveryBack;
    e.room = 50;
    CHECK(!roll(e));

    e = Ground(50);
    e.self = kStandUp;
    e.jamSetup = JamSetup::Super;
    e.foe = kHitAirHigh;
    e.otherHeight = 210;
    e.comboHits = 14;
    e.jam = 2;
    CHECK(eat(e));
    auto super = e;
    e.foeObject = true;
    CHECK(!eat(e));
    e.foeObject = false;
    e.jamSetup = JamSetup::None;
    CHECK(!eat(e));

    // Keep the same contact, varying just the incentive to interrupt.
    e = hit;
    e.foeHp = 5000;
    e.jam = 5;
    CHECK(!roll(e));
    e.hpLead = 1500;
    CHECK(roll(e));
    e.rf = true;
    CHECK(!roll(e));
    e.foePower = 1000;
    CHECK(!roll(e));
    e.foeRF = true;
    CHECK(roll(e));
    e.hpLead = -1500;
    CHECK(!roll(e));
    e = super;
    e.foeHp = 600;
    CHECK(!eat(e));
    e.foeHp = 5000;
    e.hpLead = -4000;
    CHECK(!eat(e));
    e.hpLead = 2000;
    e.jam = 7;
    CHECK(!eat(e));
    e.distance = 260; // already out of follow-up range
    CHECK(eat(e));
    e = down;
    e.jam = 8;
    e.foeHp = 500;
    e.power = 3000;
    e.rf = true;
    CHECK(eat(e)); // no damage left to trade
    // An opponent who chased the roll can still stop the 5D attempt.
    for (bool chased : {false, true}) {
        Neutral cpu(10, 5, 4, 1);
        cpu.Step(hit);
        CHECK(cpu.Command() == CNayuki::kCmd41236B);
        e = Ground(260);
        e.jam = 4;
        e.self = CNayuki::k41236B;
        CHECK(cpu.Step(e) != D);
        e.self = kStandUp;
        e.foe = chased ? kDashForward : kLyingDown;
        e.wakeIn = chased ? 0 : 38;
        CHECK((cpu.Step(e) == D) == !chased);
    }
}

void NayukiAntiAir()
{
    // The swing must interrupt walking early, even on the way up.
    auto jump = Ground(92);
    jump.foe = kJumpForward;
    jump.otherHeight = 54;
    jump.otherFall = -6;
    jump.intercept2C = true;
    for (int id : {10, 22, 17}) {
        Neutral cpu(id, 1, 4, 1);
        CHECK(cpu.Step(jump) != (Down | C)); // reaction delay
        CHECK((cpu.Step(jump) == (Down | C)) == (id != 17));
    }
    auto check = [](Exchange e) {
        Neutral cpu(10, 1, 4, 1);
        cpu.Step(e);
        CHECK(cpu.Step(e) != (Down | C));
    };
    auto e = jump;
    e.strike = 9;
    check(e);
    e = jump;
    e.intercept2C = false;
    check(e);
    e = jump;
    e.invulnerable = true;
    check(e);
    e = jump;
    e.cancellable = false;
    check(e);
    e = jump;
    e.shot = 12;
    check(e);
}

void MayuWall()
{
    auto dive = Ground(90);
    dive.self = CMayu::k214A;
    dive.height = 100;
    Neutral cpu(5, 1, 4, 3);
    dive.stepFrame = 15;
    CHECK(cpu.Step(dive) == 0); // still clinging
    dive.stepFrame = 16;
    CHECK(cpu.Step(dive) == (F | B));
    dive.distance = 52;
    dive.approach = 3;
    CHECK(cpu.Step(dive) == (F | A));
    dive.otherHeight = 70;
    CHECK(cpu.Step(dive) == 0);
    dive.otherHeight = 0;
    dive.stepFrame = 20;
    CHECK(cpu.Step(dive) == 0); // too late
    dive.stepFrame = 18;
    dive.distance = 90;
    dive.height = 180;
    dive.approach = 0;
    CHECK(cpu.Step(dive) == (F | C));
    dive.self = CMayu::k214C;
    dive.distance = 25;
    CHECK(cpu.Step(dive) == (F | A));

    auto jump = Ground(135);
    jump.self = kJumpBack;
    jump.room = 60;
    jump.height = 98;
    Neutral wall(5, 1, 4, 3);
    CHECK(wall.Step(jump) == 0 && wall.Command() == kCmd214A);
    jump.room = 530;
    jump.distance = 60;
    jump.self = kFall;
    wall.Reset();
    wall.Step(jump);
    CHECK(wall.Command() != kCmd214C);
    jump.rf = true;
    wall.Reset();
    CHECK(wall.Step(jump) == 0 && wall.Command() == kCmd214C);

    int starts = 0;
    for (int seed = 1; seed <= 100; ++seed) {
        auto e = Ground(155);
        e.foe = kWalkForward;
        e.closing = 2;
        Neutral mid(5, 1, 4, seed), corner(5, 1, 4, seed);
        mid.Step(e);
        CHECK(mid.Command() != kCmd214A);
        e.room = 40;
        auto retreat = e;
        retreat.foe = kWalkBack;
        Neutral chase(5, 1, 4, seed);
        chase.Step(retreat);
        CHECK(chase.Command() != kCmd214A);
        auto run = e;
        run.foe = kDashForward;
        Neutral rushed(5, 0, 4, seed);
        rushed.Step(run);
        CHECK(rushed.Command() != kCmd214A);
        corner.Step(e);
        if (corner.Command() == kCmd214A) {
            ++starts;
            corner.Step(e);
            CHECK(corner.Command() != kCmd214A);
        }
    }
    CHECK(starts > 0 && starts < 100);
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
    e.distance = 130;
    CHECK(cpu.Step(e) == C);
    e.distance = 78;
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
    RecoilCounters();
    Shots();
    Movement();
    AirThrows();
    ExNanaseEscapes();
    ExNanaseFollowUps();
    RecoilDefence();
    RecoilReplies();
    ExNanaseCloseB();
    ExNanaseSpacing();
    ExNanaseApproach();
    AgainstMai();
    AgainstAyu();
    ExNanaseAirButtons();
    AgainstSayuri();
    ExNanaseJumpIn();
    ExNanaseWakeBait();
    AkanePressure();
    AkaneJumpMix();
    MaiPressure();
    NagamoriPressure();
    SayuriPressure();
    ExNanaseBlockReply();
    AgainstShiori();
    ExNanaseConfirm();
    ExNanaseAirConfirm();
    ExNanaseShotConfirm();
    Pressure();
    NayukiJam();
    NayukiAntiAir();
    MayuWall();
    KaoriStep();
    Punish();
    AllCharacters();
}
