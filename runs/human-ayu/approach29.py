"""Train and evaluate Ayu's takeoff choices with responding Mishio and Nagamori opponents."""
import argparse
from collections import Counter, deque
import json
from pathlib import Path

import numpy as np

from neutral_trials import DELAY, HERE, env_for
from efz_env.actions import A, B, C, UP, FORWARD, BACK, DOWN
from efz_env.export import NativeAgent
from tactics import GUARDS

GROUND_FREE = (0, 1, 2, 3, 7, 8)
AIR_FREE = (4, 5, 6, 9, 14, 15, 16)
OPTIONS = ('jump', 'vertical', 'guard_poke', 'step_poke')


class Defender:
    """Choose challenge or guard once on each approaching jump. Native policy plays between attempts."""
    def __init__(self, char, probability, seed):
        self.char = char
        self.probability = probability
        self.rng = np.random.default_rng(seed)
        self.clear()

    def clear(self):
        self.mode = None
        self.age = self.finish = 0
        self.used = False

    def step(self, v, native):
        if self.probability is None or v[2] or v[3]:
            return native
        air = bool(v[71])
        if not air:
            self.clear()
            return native
        distance = abs(float(v[4])) * 640
        height = -float(v[46]) * 480
        own_air = bool(v[39])
        free = int(v[18]) in GROUND_FREE + AIR_FREE
        if v[20] or v[21] or v[52] or v[53]:
            self.mode = None
            return native
        if self.used and self.mode is None:
            return native
        if self.mode is None:
            if not free or distance > (140 if self.char == 'mishio' else 195) or height < 12:
                return native
            self.used = True
            self.mode = 'challenge' if self.rng.random() < self.probability else 'guard'
        self.age += 1
        if self.age > 55 or distance > 245:
            self.mode = None
            return native
        if self.mode == 'guard':
            return BACK
        if self.finish:
            self.finish -= 1
            if not self.finish:
                self.mode = None
            return 0
        if self.char == 'mishio':
            if own_air or not free:
                return native
            # Fall toward the active frames of close 5B. The benchmark defender can see current positions.
            if distance < 69 and height < 265 and v[48] > 0 and self.age > 1:
                self.finish = 8
                return B
            return BACK if distance < 45 else 0
        if not own_air:
            return UP | FORWARD
        if free and distance < 165 and self.age > 1:
            self.finish = 11
            return C
        return 0


def eligible(seen, proposed, history):
    return ((proposed & 15) == (UP | FORWARD) and not any(x & UP for x in history)
            and not any(seen[k] for k in (2, 3, 20, 39, 52))
            and int(seen[18]) in GROUND_FREE and abs(float(seen[4])) * 640 <= 180)


def features(v):
    dx = abs(float(v[4])) * 640
    return [1., (dx - 90) / 90, float(dx <= 100), float(v[71]), float(v[50] >= 200),
            float(v[21] or v[53]), float(np.any(v[120:168:6])), float(int(v[50]) in GUARDS),
            float(np.clip(np.sign(v[4]) * (v[47]-v[15]) * 10, -1, 1))]


def response(option, age, seen, native):
    if option == 'vertical' and age < 8 and native & UP:
        return native & ~FORWARD
    if option in ('guard_poke', 'step_poke') and age < 15:
        if age < 12:
            return BACK if option == 'guard_poke' else FORWARD
        if (age == 12 and abs(float(seen[4])) * 640 <= 105 and not seen[39]
                and not seen[20] and not seen[52] and int(seen[18]) in GROUND_FREE):
            return DOWN | (A if option == 'guard_poke' else B)
        return DOWN | BACK
    return native


def set_games(args):
    env = env_for(args.data)
    mine = NativeAgent(args.agent)
    foe = NativeAgent(HERE / args.char / args.generation / 'combos.efzagent')
    assert mine.delay == foe.delay == DELAY
    model = json.loads(args.model.read_text()) if args.model else None
    for seed in range(args.seed, args.seed + args.sets):
        env.set_matches(chars=('ayu', args.char))
        env.seed(0, seed)
        env.reset()
        mine.attach(env, 0, 0, seed=seed)
        foe.attach(env, 0, 1, seed=seed+1)
        opponent = Defender(args.char, args.challenge, seed+2)
        for leg in range(3):
            if leg:
                mine.next_match()
                foe.next_match()
                env.reset()
            stats = Counter()
            old_round = -1
            t = net = last_input = 0
            while True:
                v, w = env.obs[0]
                if int(v[1]) != old_round:
                    old_round = int(v[1])
                    views = deque(maxlen=DELAY)
                    history = deque(maxlen=DELAY)
                    opponent.clear()
                    option, start = 'jump', -100
                live = not (v[2] or v[3])
                x, y = mine.step(v, live), foe.step(w, live)
                y = opponent.step(w, y)
                if live and len(views) == DELAY:
                    seen = views[0]
                    if t-start >= 23 and eligible(seen, x, history):
                        option = select(model, args.char, seen) if model else 'jump'
                        start = t
                        stats['choice_'+option] += 1
                    x = response(option, t-start, seen, x)
                views.append(v.copy())
                history.append(x)
                mine.played(x)
                foe.played(y)
                stats['presses'] += ((x & ~last_input) >> 4).bit_count()
                last_input = x
                before = v[[40,8]].copy()
                prev_jb, hurt, prev_action = v[18] == 208, bool(v[20]), int(v[18])
                _, r, done, cut, info = env.step(np.array([[x,y]], np.uint8))
                now = env.obs[0,0]
                dealt, taken = np.maximum(0,np.rint((before-now[[40,8]])*9999)).astype(int)
                stats['dealt'] += int(dealt)
                stats['taken'] += int(taken)
                if now[18] == 208 and prev_action != 208 and live and not now[52]:
                    stats['raw_jB'] += 1
                if prev_jb and not hurt and now[20] and live:
                    stats['hit_during_jB'] += 1
                    if int(now[50]) == (201 if args.char == 'mishio' else 209):
                        stats['signature'] += 1
                net += round(float(r[0,0])*9999)
                t += 1
                if done[0] or cut[0]:
                    assert done[0]
                    print(json.dumps(dict(seed=seed, leg=leg, char=args.char, win=int(info['winner'][0]==0),
                                          net=net, frames=t, counts=stats)), flush=True)
                    break
    mine.close()
    foe.close()
    env.close()


def select(model, char, seen):
    scores = np.asarray(model[char]) @ features(seen)
    return OPTIONS[int(np.argmax(scores))]


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--data', type=Path, required=True)
    p.add_argument('--agent', type=Path, required=True)
    p.add_argument('--char', required=True)
    p.add_argument('--generation', default='exploiter14')
    p.add_argument('--seed', type=int, required=True)
    p.add_argument('--sets', type=int, default=1)
    p.add_argument('--challenge', type=float)
    p.add_argument('--model', type=Path)
    args = p.parse_args()
    if (args.model or args.challenge is not None) and args.char not in ('mishio', 'nagamori'):
        p.error('the learned choices and challenge apply to Mishio or Nagamori')
    set_games(args)
