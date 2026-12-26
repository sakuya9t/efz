// Time the next threat from the visible animation and its .pat data. No access to
// the opponent's command history, next input, random choices or combo planner.
#include <algorithm>
#include <cmath>
#include "efz.h"
#include "agent/neutral.h"

namespace efz::agent {
namespace {

AirThrow ProjectAirThrow(CPlayer* p, CPlayer* q, int toward)
{
    // Air 6C checks facing at input, then the throw box against the
    // opponent's push box two frames later (scene3). Some rising
    // dashes give C a different move.
    int id = p->m_charId;
    if (!HasAirThrow(id) || toward != p->facing ||
        (p->pattern == kDashForward && (id == 10 || id == 22 || (id == 5 && p->frame > 5))) ||
        (q->pattern >= kFirstHitReaction && q->pattern <= kGuardAir) ||
        q->pattern >= 505 || q->frame >= q->anims[q->pattern].frameCount ||
        !q->m_patterns[q->pattern].frames)
        return AirThrow::None;
    // Ayu, Mai, Akane and Akiko use 0xf0. Nanase and Mayu split the
    // same six startup ticks across two animation frames.
    int move = id == 1 || id == 2 || id == 4 || id == 16 ? 0xf0 : 0xf8;
    if (id == 11 && static_cast<CMio*>(p)->m_stance)
        move = CMio::kFloatAirThrow;
    int active = id == 0 || id == 5 ? 2 : 1;
    if (!p->anims[move].frames || !q->anims[q->pattern].frames ||
        active >= p->anims[move].frameCount || !p->m_patterns[move].frames ||
        p->m_patterns[p->pattern].cancelLevel > p->m_patterns[move].level)
        return AirThrow::None;
    const auto& sprite = p->anims[move].frames[active];
    const auto& box = p->m_patterns[move].frames[active].attackBoxes[0];
    const auto& foe = q->anims[q->pattern].frames[q->frame];
    const auto& push = q->m_patterns[q->pattern].frames[q->frame].pushBox;
    if (push.right <= push.left || push.bottom <= push.top)
        return AirThrow::None;
    int left = q->facing == toward ? push.left - foe.x : foe.x - push.right;
    int right = left + push.right - push.left;
    double gap = (q->x - p->x) * toward;
    double approach = -q->vx * q->facing * toward;
    auto overlaps = [&](int ticks, double dx, double y) {
        double other = q->y + q->vy * ticks + q->ay * (ticks * (ticks + 1) / 2);
        return y < 0 && other < 0 && dx + right > box.left - sprite.x &&
               dx + left < box.right - sprite.x &&
               other - y + push.bottom - foe.y > box.top - sprite.y &&
               other - y + push.top - foe.y < box.bottom - sprite.y;
    };
    if (p->y == 0) {
        // Estimate contact six or eight frames after jumping. A forward
        // jump covers about 9 or 15 px by then. Recheck once airborne.
        double dx = gap - approach * 18;
        if (dx >= 10 && dx < 40 && overlaps(18, dx, -27))
            return AirThrow::Jump;
        if (dx >= 40 && (overlaps(18, dx - 9, -27) ||
                         overlaps(24, gap - approach * 24 - 15, -43)))
            return AirThrow::JumpForward;
        // A recovery lasts long enough to chase a higher target. Don't
        // wait for the victim to descend into the six-frame intercept.
        if (q->pattern == kAirRecoveryForward || q->pattern == kAirRecoveryBack) {
            for (int frames = 10; frames <= 14; frames += 2) {
                double x = gap - approach * 3 * frames;
                double y = -55 - 5 * (frames - 10);
                if (x >= 10 && overlaps(3 * frames, x, y))
                    return AirThrow::Jump;
                if (x >= 38 && overlaps(3 * frames, x - 3 * (frames - 3), y))
                    return AirThrow::JumpForward;
            }
        }
        return AirThrow::None;
    }
    double closing = p->vx + approach;
    for (int wait = 0; wait <= 3; ++wait) {
        int ticks = 6 + 3 * wait;
        double y = p->y + p->vy * ticks + p->ay * (ticks * (ticks + 1) / 2);
        if (gap - closing * (3 * wait) < 100 && overlaps(ticks, gap - closing * ticks, y))
            return wait ? AirThrow::Wait : AirThrow::Press;
    }
    return AirThrow::None;
}

bool NayukiIntercept(CPlayer* p, CPlayer* q, int toward, int warm)
{
    // Sleeping Nayuki's 2C becomes active on animation frame 7. Warm-up
    // shortens the first four frames by three ticks each (nayuki_states).
    int ticks = 45 - 3 * std::clamp(warm - 4, 0, 4);
    double dx = (q->x - p->x + q->vx * q->facing * ticks) * toward;
    double height = -q->y - q->vy * ticks - q->ay * (ticks * (ticks + 1) / 2);
    // The arc reaches farther behind than in front. Aim inside each
    // hitbox, leaving a margin for changes to the jump trajectory.
    double ceiling = dx < -60 ? 92 : dx > 20 ? 106 : 123;
    return dx >= -78 && dx <= 48 && height >= 42 && height <= ceiling;
}

// A long poke can leave an arm in range of A even when the opponent's
// idle hurtbox would be out of reach. Compare the first active frame of
// the normal with the opponent's projected sprite during recovery.
int NormalContact(CPlayer* p, CPlayer* q, int toward, int move, int speedup = 0)
{
    const auto& attack = p->anims[move];
    // Crouch-down settles into a looping pose. Some characters even
    // hold a single zero-duration sprite until down is released.
    bool crouch = q->pattern == kCrouch || q->pattern == kCrouchDown;
    int pose = crouch ? kCrouch : q->pattern;
    const auto& target = q->anims[pose];
    // The first crouching input after a cross-up drill faces the victim
    // before StartCommand reads 2A, even on the very first free tick.
    if (!attack.frames || !target.frames || !p->m_patterns[move].frames ||
        !q->m_patterns[pose].frames || !target.frameCount ||
        (p->facing != toward && pose != kKnockdownHittable))
        return 0;

    int ticks = 0, frame = q->frame, end = -int(q->timer);
    for (int i = 0; i < attack.frameCount && ticks <= 24; ++i) {
        const auto& sprite = attack.frames[i];
        bool active = false;
        for (const auto& box : p->m_patterns[move].frames[i].attackBoxes) {
            if (box.right <= box.left || box.bottom <= box.top)
                continue;
            active = true;
            if (!crouch) {
                while (frame < target.frameCount && end <= ticks)
                    end += std::max(1, int(target.frames[frame++].duration));
                if (end <= ticks)
                    return 0;
            }
            int index = crouch ? 0 : frame - 1;
            const auto& foe = target.frames[index];
            double gap = (q->x - p->x + q->vx * q->facing * ticks) * toward;
            for (const auto& hurt : q->m_patterns[pose].frames[index].boxes) {
                if (hurt.right <= hurt.left || hurt.bottom <= hurt.top)
                    continue;
                double left = gap + (q->facing == toward ? hurt.left - foe.x : foe.x - hurt.right);
                if (left < box.right - sprite.x && left + hurt.right - hurt.left > box.left - sprite.x &&
                    hurt.top - foe.y < box.bottom - sprite.y && hurt.bottom - foe.y > box.top - sprite.y)
                    return std::max(1, (ticks + 2) / 3);
            }
        }
        if (active)
            return -1;
        ticks += std::max(1, int(sprite.duration) - speedup);
    }
    return 0;
}

// A counter-jab can hit the extended arm of the move that was RG'd.
// Use the recovering sprite in addition to the usual neutral body estimate.
bool Threatens(const Exchange& e, CPlayer* p, int facing, int ticks,
               double left, double right, double top, double bottom)
{
    if (left <= 22 && right >= -22 && top <= 0 && bottom >= -100)
        return true;
    if (!e.recoilCounter || p->pattern >= 505 || !p->m_patterns[p->pattern].frames)
        return false;
    const auto& anim = p->anims[p->pattern];
    ticks += p->timer;
    for (int i = p->frame; i < anim.frameCount; ++i) {
        const auto& sprite = anim.frames[i];
        ticks -= std::max(1, int(sprite.duration));
        if (ticks >= 0)
            continue;
        for (const auto& box : p->m_patterns[p->pattern].frames[i].boxes) {
            if (box.right <= box.left || box.bottom <= box.top)
                continue;
            int x = p->facing == facing ? box.left - sprite.x : sprite.x - box.right;
            if (x < right && x + box.right - box.left > left &&
                box.top - sprite.y < bottom && box.bottom - sprite.y > top)
                return true;
        }
        break;
    }
    return false;
}

void Strike(Exchange& e, CPlayer* p, CPlayer* q, int toward)
{
    if (q->pattern >= 505)
        return;
    const auto& anim = q->anims[q->pattern];
    const auto& data = q->m_patterns[q->pattern];
    if (!anim.frames || !data.frames || q->frame >= anim.frameCount)
        return;
    e.invulnerable |= (data.frames[q->frame].flagsB0 & kStateInvulnerable) != 0;
    if (q->pattern < kFirstCharacterAction && q->pattern != kWakeUpAttack && q->pattern != kWakeUp)
        return;

    // EFZ stores the duration in ticks (three per normal frame). Look past gaps
    // between hits before declaring a whiff punishable.
    int ticks = -int(q->timer);
    bool past = false, remaining = false;
    for (int i = 0; i < anim.frameCount; ++i) {
        const auto& f = data.frames[i];
        // A missed 214 has no attack boxes. Count recovery only after
        // both the high and low parry windows have closed.
        if (q->m_charId == 9 && q->pattern == CSayuri::k214Parry &&
            (f.flagsB0 & (kStateParryHigh | kStateParryLow))) {
            past |= i < q->frame;
            remaining |= i >= q->frame;
        }
        int at = std::max(0, ticks / 3);
        for (const auto& box : f.attackBoxes) {
            if (box.right <= box.left || box.bottom <= box.top)
                continue;
            if (i < q->frame) {
                past = true;
                continue;
            }
            remaining = true;
            int lead = std::min(8, at);
            int dy = e.otherHeight - e.height + (e.fall - e.otherFall) * lead;
            // Rectangles are relative to the sprite, not its stage origin.
            const auto& sprite = anim.frames[i];
            // A step advances into range. Check all boxes, even a lower one
            // behind the first contact. A throw checks the push box instead.
            // Leave a frame before Kaori stands up. Misaki's 5C repeats
            // animation frames 5..7 twice beyond their nominal duration.
            if (e.stepClear && at <= 17 &&
                ((f.flagsAA & kAttackThrow) || e.otherHeight || box.bottom - sprite.y >= -20 ||
                 ticks + sprite.duration > 42 || (q->m_charId == 7 && q->pattern == CMisaki::k5C)))
                e.stepClear = false;
            // An already guarded box cannot hit again until rearmed.
            // Keep later frames in the forecast for multi-hit attacks.
            if (e.self >= kRecoilGuardStand && e.self <= kRecoilGuardAir &&
                i == q->frame && q->m_attackResult == 2)
                continue;
            int dx = (e.distance - e.closing * lead) * -toward * q->facing;
            if (at >= e.strike || !Threatens(e, p, q->facing, std::max(0, ticks),
                    box.left - sprite.x - dx, box.right - sprite.x - dx,
                    box.top - sprite.y - dy, box.bottom - sprite.y - dy))
                continue;
            e.strike = at;
            e.guardMask = (f.flagsAA & kAttackUnblockable) ? 0 : f.flagsAA & 7;
        }
        if (i >= q->frame)
            ticks += std::max(1, int(anim.frames[i].duration));
    }
    if (past && !remaining)
        e.recovery = std::max(0, ticks / 3);
    if (q->pattern == kWakeUp)
        e.wakeIn = std::max(1, ticks / 3);
}

void Objects(Exchange& e, CPlayer* owner, CPlayer* self, int toward)
{
    for (int i = 0; i < 64; ++i) {
        if (!owner->m_objectActive[i])
            continue;
        if (owner != self)
            e.foeObject = true;
        const auto& o = owner->m_objects[i];
        if (owner == self && self->m_charId == 6) {
            using N = CNagamori;
            int gap = int(std::abs(o.x - (*self->m_opponent)->x));
            // A 2C checks a 90 x 50 radius about (x, -10). The
            // persistent note bobs out of that box on each cycle.
            bool low = std::abs(o.x - self->x) < 90 && std::abs(o.y + 10) < 50;
            if (o.pattern == N::kObjSuperBomb && gap < e.noteGap) {
                e.noteGap = gap;
                e.noteCooldown = std::max(0, int(static_cast<N*>(self)->m_objectTimer[i]) / 3);
                e.lowNote = low;
            }
            if (o.pattern == N::kObjBomb && low && gap <= 70)
                e.shortNote = true;
            // The attack boxes are still empty while the fuse burns.
            if (o.pattern == N::kObjExplosion && gap <= 70 && o.y >= -100 &&
                (o.frame < 14 || (o.frame == 14 && !o.timer))) {
                const auto& anim = owner->anims[o.pattern];
                if (anim.frames && anim.frameCount > 14) {
                    int ticks = -o.timer;
                    for (int j = o.frame; j < 14; ++j)
                        ticks += anim.frames[j].duration;
                    e.explosionIn = std::min(e.explosionIn, (ticks + 2) / 3);
                }
            }
        }
        if (owner == self && self->m_charId == 2) {
            // Idle has no attack boxes. Frame 3 is the first one which
            // faces the opponent and reads D commands in UpdateObjects.
            if (o.pattern == CMai::kObjFamiliar && o.frame > 2 && !o.hitstop &&
                o.attackResult != 4 && o.attackResult != 5 &&
                static_cast<CMai*>(self)->m_familiarGauge > 0)
                e.familiarGap = int(std::abs(o.x - (*self->m_opponent)->x));
            if (o.pattern == CMai::kObjFamiliar236B || o.pattern == CMai::kObjFamiliar623 ||
                o.pattern == CMai::kObjFamiliar623Hit || o.pattern == CMai::kObjFamiliar22D ||
                o.pattern == CMai::kObjFamiliar214D || o.pattern == CMai::kObjFamiliar236D ||
                o.pattern == CMai::kObjFamiliar412D || o.pattern == CMai::kObjFamiliar412DHit)
                e.familiarAttack = true;
        }
        if (o.hitsLeft <= 0 || o.attackResult != 0 || o.pattern >= 505)
            continue;
        const auto& anim = owner->anims[o.pattern];
        const auto& data = owner->m_patterns[o.pattern];
        if (!anim.frames || !data.frames || o.frame >= anim.frameCount)
            continue;
        const auto& sprite = anim.frames[o.frame];
        const auto& f = data.frames[o.frame];
        for (const auto& box : f.attackBoxes) {
            if (box.right <= box.left || box.bottom <= box.top)
                continue;
            if (owner == self) {
                double dx = (o.x - self->x) * toward;
                e.cover |= dx > 0 && dx < e.distance + 24 && o.y > -145;
                break;
            }
            // Project the current box, including arcing, stationary and rear shots.
            double vx = self->vx * self->facing - o.vx * o.facing;
            for (int t = 0; t <= 20 && (t < e.shot || e.stepClear); ++t) {
                int ticks = 3 * t;
                double x = (self->x - o.x + vx * ticks) * o.facing + sprite.x;
                double y = self->y - o.y + (self->vy - o.vy) * ticks + sprite.y
                           - 0.5 * o.ay * ticks * (ticks + 1);
                // Account for the extended forward hurtbox and travel of
                // Kaori's step, including a second shot or a descending shot.
                if (e.stepClear && t <= 17 && x + 105 >= box.left && x - 105 <= box.right &&
                    y >= box.top && y - 20 <= box.bottom)
                    e.stepClear = false;
                if (t >= e.shot || !Threatens(e, self, o.facing, ticks,
                        box.left - x, box.right - x, box.top - y, box.bottom - y))
                    continue;
                e.shot = t;
                e.shotMask = (f.flagsAA & kAttackUnblockable) ? 0 : f.flagsAA & 7;
            }
        }
    }
}

bool RecoilCancel(CPlayer* p)
{
    // A projectile can give its owner RC without connecting the current move.
    return p->m_canRecoilCounter && p->pattern >= kFirstCharacterAction &&
           p->m_attackResult == 2 && p->y == 0 && p->m_sealLevel < 2;
}

bool ExCancel(CPlayer* p, uint8_t command)
{
    using Ex = CEXNanase;
    if (p->m_charId != 12 || p->m_attackResult != 3)
        return false;
    return (p->pattern == Ex::k5C && command == kCmd214A && p->m_comboHits == 2) ||
           (p->pattern == Ex::k214A && command == kCmd22C &&
            (p->m_comboHits == 1 || p->m_comboHits == 3)) ||
           (p->pattern == Ex::kDash2C && command == Ex::kCmd214214A &&
            (p->m_comboHits == 2 || p->m_comboHits == 4));
}

bool GrabFollowTick(CPlayer* p, uint8_t command)
{
    // Only these UpdatePattern checks accept commands inside the grab.
    // A displayed frame can straddle the check or the escape animation.
    using Ex = CEXNanase;
    if (p->m_charId != 12 || p->m_gauge < 1000 || p->m_sealLevel >= 2)
        return false;
    if (p->pattern == Ex::kGrabFollowA)
        return p->frame == 10 && !p->timer && (command == kCmd236A || command == kCmd236B);
    if (command != Ex::kCmd236236A && command != Ex::kCmd236236B)
        return false;
    return (p->pattern == Ex::kGrabFollowAA && p->frame >= 2 && p->frame < 8) ||
           (p->pattern == Ex::kGrabFollowAB && p->frame == 8);
}

} // namespace

uint8_t ApplyCpuCommand(CPlayer* p, uint8_t command)
{
    if (!command || p->m_cpu || p->m_game->m_intro || p->m_game->m_roundOver)
        return 0;
    // A decision spans several ticks. Once the move starts, stop presenting
    // the command. Never turn a normal button into a buffered special.
    bool roll = (p->m_charId == 10 || p->m_charId == 22) && command == CNayuki::kCmd41236B &&
                p->pattern == CNayuki::k5C && (p->m_attackResult == 3 ||
                 (p->m_attackResult == 2 && (*p->m_opponent)->IsGuarding()));
    // D orders belong to the object. They are legal even during the
    // owner's recovery. Only allow body specials off a blocked normal.
    bool mai = p->m_charId == 2 &&
        (command == kCmd22D || command == kCmd214D || command == CMai::kCmd412D ||
         command == kCmd236D ||
         ((command == kCmd236B || command == kCmd623A || command == kCmd623B) &&
          p->pattern >= CMai::k5A && p->pattern <= CMai::k4C && p->m_attackResult == 2));
    bool noteCancel = p->m_charId == 6 && p->m_attackResult == 2 &&
        p->pattern >= CNagamori::k5A && p->pattern <= CNagamori::k6B &&
        (command == kCmd214A || command == kCmd214B || command == kCmd236A ||
         command == CNagamori::kCmd214214A);
    bool leap = p->m_charId == 4 && p->m_attackResult == 2 &&
        p->pattern >= CAkane::k5A && p->pattern <= CAkane::k2C &&
        (command == kCmd214A || command == kCmd214C ||
         (command >= CAkane::kCmd412A && command <= CAkane::kCmd412C));
    if (ExCancel(p, command) || roll || mai || noteCancel || leap) {
        p->m_command = command;
        return command;
    }
    if (command == kCmd22C) {
        // IC may be armed before impact. Check the actual result again
        // on each tick, including the tick that leaves hitstop.
        bool blocked = p->m_attackResult == 2 && (*p->m_opponent)->IsGuarding();
        bool charge = p->m_charId == 12 &&
            ((p->pattern == CEXNanase::k6C && (blocked || p->m_attackResult == 3)) ||
             (p->pattern == CEXNanase::kDash2B && blocked));
        if (p->m_charId == 6 && p->pattern == CNagamori::k6B &&
            (blocked || p->m_attackResult == 3))
            charge = true;
        if (p->m_charId == 4 && (p->pattern == CAkane::kAir236A ||
            p->pattern == CAkane::kAir236B) && (blocked || p->m_attackResult == 3))
            charge = true;
        // Sayuri's 236A sets attackResult before releasing the star.
        // Only the cancel window after its frame-4 spawn is useful here.
        if (p->m_charId == 9 && p->pattern == CSayuri::k236A && p->frame == 5 &&
            static_cast<CSayuri*>(p)->m_shotsOut && p->m_attackResult == 3)
            charge = true;
        if (!charge)
            command = kCmdNone;
    } else if (p->pattern >= kFirstCharacterAction && !GrabFollowTick(p, command) &&
               !RecoilCancel(p))
        command = kCmdNone;
    if (command == kCmdNone && (p->m_command < kCmd236A || p->m_command == kCmdNone))
        return 0;
    p->m_command = command;
    return command;
}

bool ComboWindow(CPlayer* p, CPlayer* q, uint8_t previousCommand)
{
    // Only the CPU that armed IC can finish its launcher before handing
    // off. The first standing frame supplies the link, then planning resumes.
    if (previousCommand == kCmd22C && p->m_charId == 12 && q->pattern == kHitAirLaunch &&
        ((p->pattern == CEXNanase::k6C && p->m_attackResult == 3) ||
         p->pattern == kInstantCharge || p->pattern == kStand))
        return false;
    return q->IsInHitstun() && (q->pattern < kWakeUp || q->pattern > kLyingDown);
}

// The combo player can own every frame of the attack, including the
// last hit. Carry its identity through the fall and landing only.
JamSetup TrackJamSetup(CPlayer* p, CPlayer* q, JamSetup previous)
{
    using N = CNayuki;
    if ((p->m_charId != 10 && p->m_charId != 22) || p->m_cpuSkill < 3.5f)
        return JamSetup::None;
    if (p->pattern == N::kJumpC && p->m_attackResult == 3 &&
        (p->m_comboHits >= 2 || previous == JamSetup::JumpC))
        return JamSetup::JumpC;
    if (p->pattern >= N::k214214A && p->pattern <= N::k214214C &&
        p->m_comboHits > 0 && q->pattern == kHitAirHigh && q->m_noAirRecovery)
        return JamSetup::Super;
    if (p->pattern > kLand)
        return JamSetup::None;
    if (previous == JamSetup::JumpC && (q->pattern == kHitAir ||
        q->pattern == kAirRecoveryForward || q->pattern == kAirRecoveryBack))
        return previous;
    if (previous == JamSetup::Super && q->pattern == kHitAirHigh && q->m_noAirRecovery)
        return previous;
    return JamSetup::None;
}

bool CanConfirm(CPlayer* p, bool handed, JamSetup setup)
{
    // Match the rounded, clamped level in CpuSetUp, including arcade.
    if (p->m_cpuSkill < 3.5f || p->m_comboHits <= 0)
        return false;
    if (p->m_charId == 4 && !handed) {
        if (p->pattern == CAkane::kAir236A || p->pattern == CAkane::kAir236B)
            return p->m_attackResult == 3 && (p->m_rfBlue || p->m_rfGauge >= 500);
        return p->pattern == kAirInstantCharge || p->pattern == kFall || p->pattern == kLand;
    }
    // Sleeping Nayuki can take back a grounded decision after a
    // combo ender. EX Nanase's confirms precede the handoff.
    if (p->m_charId == 10 || p->m_charId == 22)
        return (p->pattern == CNayuki::k5C && p->m_attackResult == 3) ||
               (setup != JamSetup::None && p->pattern <= kLand && p->y == 0);
    if (p->m_charId == 6)
        return !handed && ((p->pattern == CNagamori::k6B && p->m_attackResult == 3) ||
            (p->m_comboHits == 1 && (p->pattern == kInstantCharge || p->pattern == kStand)));
    return p->m_charId == 12 && !handed;
}

Exchange SeeExchange(CPlayer* p, CPlayer* q, bool confirm, JamSetup setup)
{
    Exchange e;
    int toward = q->x > p->x ? 1 : -1;
    e.self = p->pattern;
    e.stepFrame = p->frame;
    if (confirm) {
        e.comboHits = p->m_comboHits;
        e.freezeTicks = p->m_freezeTime;
        e.connected = p->m_attackResult == 3;
    }
    if (p->m_charId == 12)
        e.awakened = static_cast<CEXNanase*>(p)->m_awakened == 1;
    e.spentStrike = q->m_attackResult == 2 && !q->m_hitsLeft;
    e.cancellable = p->pattern < 505 && p->frame < p->anims[p->pattern].frameCount &&
                    p->m_patterns[p->pattern].frames &&
                    (p->m_patterns[p->pattern].frames[p->frame].flagsB0 & kStateCancellable);
    e.foe = q->pattern;
    e.distance = int(std::abs(q->x - p->x));
    e.room = int(toward > 0 ? p->x - 20 : 619 - p->x);
    e.closing = int(std::round((p->vx * p->facing - q->vx * q->facing) * 3 * toward));
    e.height = int(std::ceil(-p->y));
    e.otherHeight = int(std::ceil(-q->y));
    e.fall = int(std::round(p->vy * 3));
    e.otherFall = int(std::round(q->vy * 3));
    e.hpLead = p->m_hp - q->m_hp;
    e.guard = int(p->m_guardGauge);
    e.power = p->m_gauge;
    e.rf = p->m_rfBlue || p->m_rfGauge >= 500;
    e.seal = p->m_sealLevel;
    int airLimit = 1;
    if (p->m_charId == 1 || p->m_charId == 8 || p->m_charId == 14 || p->m_charId == 16)
        airLimit = 2;
    if (p->m_charId == 0)
        e.specialReady = !static_cast<CNanase*>(p)->m_swordThrown;
    if (p->m_charId == 2) {
        int familiar = static_cast<CMai*>(p)->m_familiarState;
        e.rf |= familiar == 4; // awakened Mai's 412C is free
        e.shotReady = familiar == 0;
        e.maiBlocked = p->m_attackResult == 2 &&
                       p->pattern >= CMai::k5A && p->pattern <= CMai::k4C;
    }
    if (p->m_charId == 4) {
        auto* akane = static_cast<CAkane*>(p);
        e.shotReady = akane->m_helperState == 0;
        e.akaneBlocked = p->m_attackResult == 2 && ((p->pattern >= CAkane::k5A &&
            p->pattern <= CAkane::k2C) || p->pattern == CAkane::kAir236A ||
            p->pattern == CAkane::kAir236B);
        e.crossed = p->facing != toward;
        if (p->pattern >= CAkane::k214A && p->pattern <= CAkane::k412C)
            e.leapTicks = akane->m_patternVar1;
        // The drill leaves the victim in 0x61. Test the actual floor hurtbox
        // at 2A startup, including whether it expires before contact.
        if (q->pattern == kKnockdownHittable && !e.height && e.cancellable &&
            p->pattern <= kCrouchDown && e.distance <= 80)
            e.floorJab = NormalContact(p, q, toward, CAkane::k2A) > 0;
    }
    if (p->m_charId == 6) {
        e.shotOut = static_cast<CNagamori*>(p)->m_shotState != 0;
        e.nagamoriBlocked = p->m_attackResult == 2 && p->pattern >= CNagamori::k5A &&
                            p->pattern <= CNagamori::k6B;
    }
    if (p->m_charId == 4 || p->m_charId == 6) {
        if (q->pattern >= kGuardStandLight && q->pattern <= kGuardCrouchHeavy) {
            const auto& guard = q->anims[q->pattern];
            int ticks = q->m_hitstop - q->timer;
            for (int j = q->frame; j < guard.frameCount; ++j)
                ticks += guard.frames[j].duration;
            e.blockLeft = std::max(0, ticks / 3);
        }
    }
    if (p->m_charId == 8)
        e.shotReady = static_cast<CShiori*>(p)->m_summonOut == 0;
    if (p->m_charId == 9)
        e.shotReady = static_cast<CSayuri*>(p)->m_shotsOut == 0;
    // Nayuki can start 5D during the fall onto the floor, before the
    // prone period used for jump setups. Allow for the shorter lie timers.
    bool nayuki = p->m_charId == 10 || p->m_charId == 22;
    bool landing = (nayuki || p->m_charId == 4 || p->m_charId == 6) &&
                   (q->pattern == kKnockdownHittable || q->pattern == kKnockdown);
    bool prone = (nayuki || p->m_charId == 2 || p->m_charId == 4 || p->m_charId == 6 ||
                  p->m_charId == 9 || p->m_charId == 12) &&
                 q->pattern == kLyingDown && !q->frame;
    // During 5C hitstop, project the standard launch only as far as
    // guaranteed hitstun. An earlier air recovery cancels the roll plan.
    int flight = 0;
    if (nayuki && confirm && q->pattern == kHitAirLaunch && !q->frame && !q->timer) {
        double y = q->y, vy = q->m_hitVy;
        do {
            vy += 0.032;
            y += vy;
            ++flight;
        } while (y < 0 && flight < q->m_untechTime);
        if (y < 0)
            flight = 0;
    }
    if ((prone || landing || flight) && q->anims[kLyingDown].frames && q->anims[kWakeUp].frames) {
        int limit = q->m_charId == 5 ? 71 : q->m_charId == 19 ? 62 : 101;
        int ticks = std::min(limit, int(q->anims[kLyingDown].frames[0].duration)) - q->timer;
        if (landing || flight) {
            int down = q->m_landHittable ? kKnockdownHittable : kKnockdown;
            const auto& anim = q->anims[flight ? down : q->pattern];
            ticks += flight;
            for (int i = flight ? 0 : q->frame; i < anim.frameCount; ++i)
                ticks += anim.frames[i].duration;
        }
        for (int i = 0; i < q->anims[kWakeUp].frameCount; ++i)
            ticks += q->anims[kWakeUp].frames[i].duration;
        e.wakeIn = std::max(1, ticks / 3);
    }
    if (nayuki || (p->m_charId == 12 && q->m_charId == 17)) {
        e.foePower = q->m_gauge;
        e.foeRF = q->m_rfBlue || q->m_rfGauge >= 500;
    }
    if (nayuki) {
        int warm = static_cast<CNayuki*>(p)->m_warmUp;
        e.jam = warm;
        e.jamSetup = setup;
        e.blocked5C = p->pattern == CNayuki::k5C && p->m_attackResult == 2 && q->IsGuarding();
        e.foeHp = q->m_hp;
        if (!e.height && e.otherHeight)
            e.intercept2C = NayukiIntercept(p, q, toward, warm);
        e.specialReady = warm > 1;
        airLimit += (warm > 2) + (warm > 7);
    }
    if (p->m_charId == 11) {
        e.specialReady = static_cast<CMio*>(p)->m_stance == 0;
        airLimit = e.specialReady ? 1 : 2;
    }
    if (p->m_charId == 19)
        airLimit = 0;
    if (p->m_charId == 20) {
        auto* kano = static_cast<CKano*>(p);
        e.specialReady = kano->m_chargeGauge < 10000;
        e.shotReady = kano->m_shotsOut == 0;
    }
    e.tech = p->CanAirRecover() != 0;
    e.frozen = p->m_freezeTime > 0 || p->m_hitstop > 0;
    e.protectedThrow = q->m_throwProtect > 0;
    e.invulnerable = q->m_invulTime > 0 || q->m_armorTime > 0;
    e.rgWindow = p->m_recoilGuardWindow;
    e.heldHorizontal = p->m_heldDirection != 0;
    e.recoilCounter = p->m_canRecoilCounter != 0 && p->pattern >= kFirstCharacterAction;
    e.recoilCancel = RecoilCancel(p);
    e.guardLocked = p->m_noGuardTime > 0;
    if (p->m_charId == 12 ||
        (p->m_charId == 5 && (p->pattern == CMayu::k214A || p->pattern == CMayu::k214C)))
        e.approach = std::clamp(int(std::round(-q->vx * q->facing * toward * 3)), -3, 3);
    e.airDash = p->m_airDashes < airLimit && e.seal == 0;
    if (p->m_charId == 13 && !e.height)
        e.stepClear = true;
    Strike(e, p, q, toward);
    if (nayuki && e.wakeIn) {
        // Two wake-ups move vertically. Mio lands early and jumps to
        // sprite 7, while Mayu repeats sprites 5..8 before landing.
        // Use the measured time to first control for the 5D decision.
        if (q->m_charId == 11 && (q->pattern != kWakeUp || q->frame < 7))
            e.wakeIn = std::max(1, e.wakeIn - 10);
        if (q->m_charId == 5 && (q->pattern != kWakeUp || q->frame < 5))
            e.wakeIn += 12;
    }
    if (e.self >= kRecoilGuardStand && e.self <= kRecoilGuardCrouch &&
        e.cancellable && !e.frozen && !e.otherHeight && e.foe >= kFirstCharacterAction &&
        e.foe < 505 && e.distance < 165) {
        e.jabContact[0] = NormalContact(p, q, toward, 0xc8);
        e.jabContact[1] = NormalContact(p, q, toward, 0xcc);
    }
    // The low box of close 5B only reaches 38 px and stops 38 px
    // above the floor. Recovery poses can also duck under it without
    // the crouch flag, as on Nagamori's blocked 236236 level 2.
    if (p->m_charId == 12 && !confirm && !e.height && !e.otherHeight &&
        e.distance < 50 && e.cancellable && q->pattern < 505 &&
        q->frame < q->anims[q->pattern].frameCount && q->m_patterns[q->pattern].frames &&
        (e.recovery || (q->m_patterns[q->pattern].frames[q->frame].flagsB0 & kStateCrouching)))
        e.closeBMiss = NormalContact(p, q, toward, CEXNanase::k5BClose, e.awakened ? 2 : 0) < 0;
    if (e.otherHeight && (e.height || e.foe == kDashForward ||
        e.foe == kAirRecoveryForward || e.foe == kAirRecoveryBack) && e.distance < 125 &&
        e.cancellable && !e.protectedThrow && !e.invulnerable)
        e.airThrow = ProjectAirThrow(p, q, toward);
    Objects(e, p, p, toward);
    Objects(e, q, p, toward);
    return e;
}

} // namespace efz::agent
