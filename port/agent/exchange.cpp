// Time the next threat from the visible animation and its .pat data. No access to
// the opponent's command history, next input, random choices or combo planner.
#include <algorithm>
#include <cmath>
#include "efz.h"
#include "agent/neutral.h"

namespace efz::agent {
namespace {

void Strike(Exchange& e, CPlayer* q, int toward)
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
            int dx = (e.distance - e.closing * lead) * -toward * q->facing;
            if (at >= e.strike || dx + 22 < box.left - sprite.x ||
                dx - 22 > box.right - sprite.x || dy < box.top - sprite.y ||
                dy - 100 > box.bottom - sprite.y)
                continue;
            e.strike = at;
            e.guardMask = (f.flagsAA & kAttackUnblockable) ? 0 : f.flagsAA & 3;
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
        const auto& o = owner->m_objects[i];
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
                if (t >= e.shot || x + 22 < box.left || x - 22 > box.right ||
                    y < box.top || y - 100 > box.bottom)
                    continue;
                e.shot = t;
                e.shotMask = (f.flagsAA & kAttackUnblockable) ? 0 : f.flagsAA & 3;
            }
        }
    }
}

} // namespace

uint8_t ApplyCpuCommand(CPlayer* p, uint8_t command)
{
    if (!command || p->m_cpu || p->m_game->m_intro || p->m_game->m_roundOver)
        return 0;
    // A decision spans several ticks. Once the move starts, stop presenting
    // the command. Never turn a normal button into a buffered special.
    if (p->pattern >= kFirstCharacterAction)
        command = kCmdNone;
    if (command == kCmdNone && (p->m_command < kCmd236A || p->m_command == kCmdNone))
        return 0;
    p->m_command = command;
    return command;
}

bool ComboWindow(CPlayer* victim)
{
    return victim->IsInHitstun() &&
           (victim->pattern < kWakeUp || victim->pattern > kLyingDown);
}

Exchange SeeExchange(CPlayer* p, CPlayer* q)
{
    Exchange e;
    int toward = q->x > p->x ? 1 : -1;
    e.self = p->pattern;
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
    }
    if (p->m_charId == 4)
        e.shotReady = static_cast<CAkane*>(p)->m_helperState == 0;
    if (p->m_charId == 8)
        e.shotReady = static_cast<CShiori*>(p)->m_summonOut == 0;
    if (p->m_charId == 9)
        e.shotReady = static_cast<CSayuri*>(p)->m_shotsOut == 0;
    if (p->m_charId == 10 || p->m_charId == 22) {
        int warm = static_cast<CNayuki*>(p)->m_warmUp;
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
    e.airDash = p->m_airDashes < airLimit && e.seal == 0;
    if (p->m_charId == 13 && !e.height) {
        e.stepClear = true;
        e.stepFrame = p->frame;
    }
    Strike(e, q, toward);
    Objects(e, p, p, toward);
    Objects(e, q, p, toward);
    return e;
}

} // namespace efz::agent
