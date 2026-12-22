"""A league opponent adapted from AI Girls Battle's sim/src/cpu.

One mind per match. Forced reactions interrupt a script. A normal opens the
next branch of a chain only on visible contact. Between decisions hold a
direction. All distances, timers and inputs here are EFZ's, at frame_skip=1.
"""
from collections import deque
from functools import lru_cache
import json
import os
import random

import numpy as np

from efz_env import ActionTable
from efz_env.history import Delay
import advantages as adv
import tactics

STYLES = ('rules', 'rules-rush', 'rules-guard')
TABLE = ActionTable()
INDEX = {a: i for i, a in enumerate(TABLE.actions)}
# The first nine actions are the nine directions without a button.
NEUTRAL, BACK, LOW, WALK, JUMP = (INDEX[d, ''] for d in (5, 4, 1, 6, 9))
DX, Y, VY, ACTION, HIT, BLOCK, STOP, CHAR, AIR = 4, 14, 16, 18, 20, 21, 23, 34, 39
THEM = 32  # offset from self_* to opp_* in observe.cpp


@lru_cache(None)
def frames():
    path = os.path.join(adv.HERE, 'framedata.json')
    if not os.path.isfile(path):
        return {}
    with open(path) as f:
        return {name: {int(k, 16): v for k, v in data.items()}
                for name, data in json.load(f).items()}


@lru_cache(None)
def probes(name):
    return adv.motions(name) if os.path.isfile(os.path.join(adv.HERE, 'motions.json')) else {}


@lru_cache(None)
def moves(name):
    """Shared, read-only. A fresh checkout can still play the common normals.
    With the probes use each fighter's actual reach, cancels and special inputs."""
    if probes(name).get('pokes'):
        _, normals, chains = adv.pokes(name)
        if normals:
            return (normals, chains, adv.object_moves(name), adv.wake_moves(name),
                    adv.invincible_moves(name), adv.antiairs(name))
    normals = {}
    for key, pattern, reach, touch in (('2A', 0xcc, 46, 5), ('5A', 0xc8, 52, 5),
                                       ('5B', 0xc9, 68, 7), ('2B', 0xcd, 80, 9),
                                       ('2C', 0xce, 84, 14)):
        m = frames().get(name, {}).get(pattern)
        if m and m['startup'] is not None:
            reach, touch = max(30, m['reach'] - adv.POKE_SHORT), m['startup'] + 1
        normals[key] = (reach, pattern, touch)
    chains = {'2A': ('5A', '5B', '2B', '2C'), '5A': ('5B', '2B', '2C'),
              '5B': ('2C',), '2B': ('2C',), '2C': ()}
    return normals, chains, [], [], [], ((16, 24), {})


def can_pay(v, needs):
    if needs == 'bar':
        return v[adv.SELF_GAUGE] >= 1 / 3
    if needs == 'rf':
        return bool(v[adv.SELF_BLUE] or v[adv.SELF_RF] >= .5)
    return True


def incoming(v):
    """A nearby live object at body height. The view omits object facing,
    so allow for travel in either direction."""
    for k in range(120, 168, 6):
        if not v[k]:
            break
        if v[k + 5] and abs(float(v[k + 2] - v[Y])) < .45 and \
                abs(float(v[k + 1])) * 320 < 46 + abs(float(v[k + 3])) * 160:
            return True
    return False


class Mind:
    def __init__(self, style, delay, seed):
        self.rng = random.Random(seed)
        self.delay = delay
        # Commit to a style for the match. More patient fighters wait for
        # mistakes. The others get in quickly and throw a passive defender.
        self.rush = self.rng.uniform(.2, .8) if style == 'rules' else (
            .9 if style == 'rules-rush' else .1)
        self.block_read = 0
        self.round = None

    def start_round(self, v):
        self.round = int(v[1])
        me, them = tactics.names()[int(v[CHAR])], tactics.names()[int(v[CHAR + THEM])]
        self.normals, self.chains, self.objects, self.reversals, self.counters, aa = moves(me)
        self.cell, self.antis = aa
        self.by_action = {m[1]: key for key, m in self.normals.items()}
        self.fast = sorted(self.normals, key=lambda k: self.normals[k][2])
        self.enemy = frames().get(them, {})
        self.rise = probes(them).get('rise') or 21
        self.script = deque()
        self.used = set()
        self.own = self.other = None
        self.age = self.their_age = self.cooldown = self.think = 0
        self.confirmed = self.intercepted = self.jump_read = False
        self.walk_in = 0
        self.reversing = False
        self.hold = NEUTRAL

    def hold_for(self, key, steps):
        self.think, self.hold = steps - 1, key
        return key

    def motion(self, dirs, button, repeat=1):
        # A press, then release. Retrying a normal during hitstop catches
        # the first cancel frame. Never repeat a special's directions.
        self.script.extend(INDEX[d, ''] for d in dirs[:-1])
        self.script.extend([INDEX[dirs[-1], button], INDEX[dirs[-1], '']] * repeat)
        self.think = 0
        self.cooldown = self.delay + len(self.script)
        return self.script.popleft()

    def press(self, name, repeat=1):
        return self.motion([int(name[0])], name[1], repeat)

    def follow(self, v, distance, blocked):
        """Once per move, after seeing our hitstop and their reaction."""
        self.confirmed = True
        self.block_read = min(4, self.block_read + 1) if blocked else 0
        if self.other in adv.RG:
            return LOW
        name = self.by_action.get(self.own)
        if name is None:
            return LOW
        self.used.add(name)
        # Leave a gap on block sometimes. On hit keep the chain going,
        # budgeting for pushback before the next move starts.
        if blocked and self.rng.random() > .48 + .5 * self.rush:
            return LOW
        for key in adv.PRESS_ORDER:
            if key not in self.used and key in self.chains[name] and \
                    self.normals[key][0] >= distance + (14 if blocked else 6):
                # Hitstop ticks down three times per game frame. A long
                # burst after a late confirm would start an extra move.
                return self.press(key, max(2, 6 - self.delay // 2))
        if not blocked and distance < 100:
            for dirs, button, needs, _, _, startup in self.reversals:
                if startup <= 12 and can_pay(v, needs):
                    return self.motion(dirs, button)
        return LOW

    def defend(self, v, d, guard):
        """Buffer a reversal at the probed time, once per wake-up or RG.
        A new hit or guard interrupts even the buffered inputs."""
        if self.age == 0:
            self.script.clear()
            self.think = self.cooldown = self.walk_in = 0
            self.reversing = False
            if d < 100 and (self.own == adv.RISING or self.own in adv.RG[:2]):
                self.reversing = self.rng.random() < (.35 if self.own == adv.RISING else .8)
        if self.script:
            return self.script.popleft()
        if self.reversing:
            if self.own == adv.RISING:
                options = ((ds, b, needs, when) for ds, b, needs, _, when, _ in self.reversals)
            else:
                options = ((ds, b, needs, when) for ds, b, _, needs, _, when in self.counters)
            for dirs, button, needs, when in options:
                if can_pay(v, needs):
                    if self.age + self.delay >= when:
                        self.reversing = False
                        return self.motion(dirs, button)
                    break
        if v[HIT] and v[AIR] and self.own not in adv.DOWN and self.age % 2 == 0:
            return INDEX[4, 'A']
        return guard

    def punish(self, move, d):
        """A medium if it fits, a jab for a short recovery, a sweep for reach."""
        left = move['steps'] - self.their_age - self.delay
        for key in ('5B', '2B', '2A', '5A', '2C'):
            if key in self.normals:
                reach, _, touch = self.normals[key]
                if touch < left and d <= reach:
                    return self.press(key)
        return None

    def neutral(self, v, d):
        air = v[AIR + THEM]
        throwable = not (air or v[adv.OPP_THROW_PROTECTED] or v[HIT + THEM] or v[BLOCK + THEM])
        # Walk past jab range against a passive guard. Commit to the walk
        # once, but let a jump, attack or projectile interrupt it.
        if (self.block_read >= 2 and d < 95 and self.other in tactics.BLOCKING
                and not self.walk_in and self.rng.random() < .25 + .6 * self.rush):
            self.walk_in = 32
            self.block_read = 0
        if self.walk_in:
            self.walk_in -= 1
            if d > 28:
                return WALK
            self.walk_in = 0
            if throwable:
                return self.press('6C')
        if d < 29 and throwable and self.rng.random() < .15 + .13 * self.block_read + .25 * self.rush:
            return self.press('6C')
        for key in self.fast:
            reach, _, startup = self.normals[key]
            if d <= reach and (startup <= 12 or self.other >= adv.FIRST_OWN or v[HIT + THEM]):
                return self.press(key)
        if d >= 155 and self.objects and not v[72] and self.rng.random() < .2:
            for dirs, button, needs, _, _ in self.objects:
                if can_pay(v, needs):
                    return self.motion(dirs, button)
        if d >= 120 and self.rng.random() < .08:
            return self.hold_for(JUMP, 4)
        if d < 125 and self.rng.random() < .55 - .46 * self.rush:
            return self.hold_for(LOW, self.rng.randint(5, 13))
        if d >= 130 and self.own != tactics.DASH and self.rng.random() < self.rush:
            self.script.extend([WALK, NEUTRAL, WALK, WALK, WALK])
            return NEUTRAL
        return self.hold_for(WALK, self.rng.randint(3, 7))

    def step(self, v):
        if v[2] or v[3]:  # intro / KO
            self.round = None
            return NEUTRAL
        if self.round != int(v[1]):
            self.start_round(v)
        a, o = int(v[ACTION]), int(v[ACTION + THEM])
        self.cooldown = max(0, self.cooldown - 1)
        if a != self.own:
            self.own, self.age, self.confirmed = a, 0, False
            if a < adv.FIRST_OWN:
                self.used.clear()
        else:
            self.age += 1
        if o != self.other:
            self.other, self.their_age = o, 0
        elif not v[STOP + THEM]:
            self.their_age += 1
        air = bool(v[AIR + THEM])
        if not air:
            self.intercepted = self.jump_read = False
        d = abs(float(v[DX])) * 640
        move = self.enemy.get(o)
        high = air or (move and move['guard'] == 'high')
        guard = BACK if high or v[AIR] else LOW

        if v[HIT] or v[BLOCK] or a in adv.DOWN:
            return self.defend(v, d, guard)
        if self.script:
            return self.script.popleft()
        if a >= adv.FIRST_OWN:
            if not self.confirmed and v[STOP] and (v[HIT + THEM] or v[BLOCK + THEM]):
                return self.follow(v, d, bool(v[BLOCK + THEM]))
            return guard
        if self.cooldown or (a not in adv.FREE and a != tactics.DASH):
            return guard

        if v[AIR]:
            self.walk_in = 0
            if d < 100 and abs(float(v[Y] - v[Y + THEM])) < .4:
                return self.press('5A' if air else '5B')
            return BACK

        if incoming(v):
            self.walk_in = 0
            return self.hold_for(guard, 5)
        if air or o >= adv.FIRST_OWN or o in adv.DOWN:
            self.walk_in = 0
        if air and not v[HIT + THEM]:
            if not self.intercepted and v[VY + THEM] > 0:
                cell = (int(d // self.cell[0]), int(-float(v[Y + THEM]) * 480 // self.cell[1]), 1, o)
                options = self.antis.get(cell)
                if options:
                    self.intercepted = True
                    return self.motion(*options[0][:2])
            # On the way up, meet the jump with j.A. On the way down
            # without a known answer, stand guard through the landing.
            if d < 145 and v[VY + THEM] < 0 and not self.jump_read:
                self.jump_read = True
                if self.rng.random() < .65:
                    self.intercepted = True
                    return self.hold_for(JUMP, 3)
            if d < 160 and not (self.think and self.hold == JUMP):
                return self.hold_for(BACK, 3)

        if move and move['startup'] is not None:
            # Estimate the active window from visible time in this action.
            # action_frame counts sprites, not elapsed game ticks.
            if d <= move['reach'] + 32 and self.their_age <= move['startup'] + 5:
                return self.hold_for(guard, 3)
            if not air and self.their_age > move['startup'] + 5:
                punish = self.punish(move, d)
                if punish is not None:
                    return punish
        elif o >= adv.FIRST_OWN and d <= 115 and self.their_age < 14:
            return self.hold_for(guard, 3)

        if o in adv.DOWN:
            if d > 45:
                return WALK
            # Aim just after the rise, allowing for the observation delay.
            key = self.fast[0]
            if o != adv.RISING or self.their_age + self.delay + self.normals[key][2] < self.rise + 2:
                return LOW
            return self.press(key, 2)
        if self.think:
            self.think -= 1
            return self.hold
        return self.neutral(v, d)


class Rules:
    """SB3 mixture member (already delayed rows) and evaluation player (raw rows)."""
    takes_index = True

    def __init__(self, style='rules', delay=11, seed=7):
        if style not in STYLES or delay < 0:
            raise ValueError('expected a rules style and a nonnegative delay')
        self.style, self.delay, self.seed = style, delay, seed
        self.minds = {}
        self.matches = []
        self.seen = None

    def attach(self, env, side=None):
        if side is None:  # training
            # finetune rebuilds the environment between chunks. End any
            # unfinished fights without replaying the first draws each time.
            if len(self.matches) == env.env.num_envs:
                self.reset()
            else:
                self.batch(env.env.num_envs)
            env.on_end.append(self.reset)

    def batch(self, n):
        self.minds.clear()
        self.seen = None
        self.matches = [0] * n

    def reset(self, mask=None):
        if self.seen is not None:
            self.seen.clear(mask)
        ended = range(len(self.matches)) if mask is None else np.flatnonzero(mask)
        for i in ended:
            if self.minds.pop(i, None) is not None:
                self.matches[i] += 1

    def __call__(self, obs, idx):
        actions = np.empty(len(obs), np.int64)
        for j, (i, row) in enumerate(zip(idx, obs)):
            i = int(i)
            if i not in self.minds:
                seed = np.random.SeedSequence([self.seed, i, self.matches[i]])
                self.minds[i] = Mind(self.style, self.delay, int(seed.generate_state(1)[0]))
            actions[j] = self.minds[i].step(row)
        return actions

    def controls(self, obs, step):
        if self.delay:
            if self.seen is None:
                self.seen = Delay((len(obs),), self.delay, obs.shape[1])
            obs = self.seen.push(obs)
        return TABLE.to_bytes(self(obs, range(len(obs))))

    def observe(self, controls):
        pass
