"""Credit Ayu's ender and pressure choices through the next exchange against a responding player."""
import argparse
from collections import Counter, deque
from concurrent.futures import ProcessPoolExecutor
import json
from pathlib import Path

import numpy as np

from efz_env.actions import BACK, C, DOWN, FORWARD
from efz_env.export import NativeAgent
from human_approach29 import world
from initiative33 import DELAY, LYING, RISING
from initiative_trials33 import lead_for, script
from tactics import DOWN as DOWN_ACTIONS, GUARDS, RG, THROWN

HERE = Path(__file__).resolve().parent
WARM = 40
HORIZON = 320
SETUPS = ('native', 'low', 'high', 'delay', 'bait')
OPTIONS = {'combo': [f'{ender}/{setup}' for ender in ('native', 'sweep') for setup in SETUPS],
           'guard': list(SETUPS)}


def trigger(prev, seen):
    if seen[2] or seen[3] or seen[20] or seen[21]:
        return None
    if round(float(seen[30])*30) >= 2 > round(float(prev[30])*30):
        return 'combo'
    if int(seen[50]) in GUARDS and int(prev[50]) not in GUARDS:
        return 'guard'
    return None


def context(seen):
    return 'near' if abs(float(seen[4]))*640 <= 85 else 'far'


class Plan:
    def __init__(self, kind, option, clock):
        self.kind, self.clock = kind, clock
        self.ender, self.setup = option.split('/') if kind == 'combo' else ('native', option)
        self.age = 0
        self.sequence = deque()
        self.started = self.swept = self.done = False

    def step(self, prev, seen, native):
        self.age += 1
        action = int(seen[50])
        if (seen[2] or seen[3] or seen[20] or self.age > 200 or
                (self.kind == 'combo' and self.age > 1 and
                 (trigger(prev, seen) == 'combo' or action in (0x9d, 0x9e)))):
            self.done = True
            return native
        if self.kind == 'combo' and not self.started:
            if (self.ender == 'sweep' and not self.swept and self.age <= 18
                    and not seen[39] and 0xc8 <= seen[18] <= 0xce and abs(seen[4])*640 <= 120):
                self.swept = True
                return DOWN | C
            if action != LYING or prev[50] == LYING:
                return native
        if not self.started:
            self.started = True
            lead = lead_for('wake' if self.kind == 'combo' else 'guard', seen, self.clock)
            if self.setup == 'bait':
                self.sequence.extend([FORWARD]*max(0, lead-14) + [DOWN | BACK]*19)
            elif self.setup != 'native':
                opt = {'low': 'low+0', 'high': 'jump+0', 'delay': 'mid+6'}[self.setup]
                self.sequence.extend(script(opt, lead))
        # Once a new hit is visible, hand the confirmed hit back to the native route planner.
        if (self.age > 1 and seen[30] > prev[30]) or not self.sequence:
            self.done = True
            return native
        value = self.sequence.popleft()
        self.done = not self.sequence
        return value


class Outcomes:
    """Events from actual game frames, independent of what the agent was allowed to see."""
    def __init__(self):
        self.wake_age = self.guard_age = 999
        self.pending = self.new_move = False
        self.quiet = 0
        self.wake_block = False
        self.counts = Counter()

    def step(self, v, w):
        o, before = int(w[50]), int(v[50])
        guard = o in GUARDS
        contact = guard and (o != before or w[51] < v[51])
        dealt = max(0, round((max(0., float(v[40]))-max(0., float(w[40])))*9999))
        taken = max(0, round((max(0., float(v[8]))-max(0., float(w[8])))*9999))
        hit = (dealt > 0 and not guard) or (o in THROWN and before not in THROWN)
        hurt = taken or int(w[18]) in THROWN or 0x32 <= w[18] < 0x60
        c = self.counts
        c['hp'] += dealt-taken
        busy = (v[20] or v[52] or int(v[18]) in GUARDS+DOWN_ACTIONS or before in GUARDS+DOWN_ACTIONS)
        self.quiet = 0 if busy else self.quiet+1
        if self.quiet >= 48 and not hurt:
            c['neutral_guard'] += int(contact)
            c['neutral_hit'] += int(hit)
        self.wake_age += 1
        self.guard_age += 1
        if before == RISING and o != RISING:
            c['wakes'] += 1
            c['close'] += int(abs(w[4])*640 <= 100)
            self.wake_age = 0
        if hurt:
            self.wake_age = 999
            self.pending = False
        timely_block = self.wake_age <= 4 and contact and o not in RG
        if self.wake_age <= 16 and (contact or hit):
            c['within4'] += int(self.wake_age <= 4)
            c['within16'] += 1
            c['wake_hit16'] += int(hit)
            self.wake_age = 999
        self.pending &= self.guard_age <= 48
        self.new_move |= self.pending and w[18] >= 200 and (w[18] != v[18] or w[19] < v[19])
        if self.pending and self.new_move and (hit or contact) and o not in RG:
            c['follow_hit' if hit else 'follow_guard'] += 1
            c['wake_follow'] += int(self.wake_block)
            self.pending = False
        if hit:
            self.pending = False
        if contact:
            if before not in GUARDS:
                c['guards'] += 1
            if self.guard_age > 48 and not hurt and o not in RG:
                self.pending, self.new_move = True, False
                self.wake_block = timely_block
            self.guard_age = 0


def points(views, fight, samples):
    buckets = {k: [] for k in OPTIONS}
    for b in range(WARM, len(views)-DELAY-1):
        kind = trigger(views[b-1], views[b])
        t = b + DELAY
        if kind and views[t-WARM, 1] == views[t, 1] and not views[t, 3]:
            buckets[kind].append(t)
    rng = np.random.default_rng(3400+fight)
    return sorted((int(t), k) for k, group in buckets.items()
                  for t in rng.choice(group, min(samples, len(group)), replace=False))


def opponent_path(char, generation):
    path = HERE/char/generation/'combos.efzagent'
    return path if path.is_file() else HERE/char/'exploiter/combos.efzagent'


def branch_trial(env, state, models, controls, views, t, kind, option, clock, seed):
    env.load_state(0, state)
    for side, agent in enumerate(models):
        agent.attach(env, 0, side, seed=seed+side)
    models[0].plan_budget(7700, settle=True, own=27)
    for j in range(t-WARM, t):
        for side, agent in enumerate(models):
            v = env.obs[0, side]
            agent.step(v, not(v[2] or v[3]))
            agent.played(int(controls[j, side]))
        env.step(controls[j:j+1])
    np.testing.assert_allclose(env.obs[0], views[t], atol=1e-6, rtol=0)
    history = deque(views[t-DELAY-1:t, 0], maxlen=DELAY+2)
    plan = Plan(kind, option, clock)
    stats = Outcomes()
    # A guarded opener is already in progress at this late decision. Seed its bookkeeping.
    for j in range(t-WARM, t):
        stats.step(views[j, 0], views[j+1, 0])
    stats.counts.clear()
    pair = np.zeros((1, 2), np.uint8)
    early = None
    for j in range(HORIZON):
        v = env.obs[0, 0].copy()
        history.append(v)
        for side, agent in enumerate(models):
            x = agent.step(env.obs[0, side], True)
            if side == 0 and not plan.done:
                x = plan.step(history[0], history[1], x)
            pair[0, side] = x
            agent.played(x)
        _, _, done, cut, _ = env.step(pair)
        w = env.obs[0, 0]
        stats.step(v, w)
        if early is None and ((kind == 'combo' and w[30] == 0) or (kind == 'guard' and j == 31)):
            early = stats.counts['hp']
        if done[0] or cut[0] or w[3] or w[1] != v[1]:
            break
    return dict(stats.counts, early=stats.counts['hp'] if early is None else early,
                frames=j+1, setup=int(plan.started), sweep=int(plan.swept))


def trials(job):
    args, fight = job
    with fight.open() as f:
        h = json.loads(f.readline())
    if h['mode_name'] != 'vs human' or h['players'][0]['name'] != 'ayu':
        return
    char = h['players'][1]['name'].lower()
    with np.load(args.recordings/f"{h['session']}-{h['fight']:03}.npz") as z:
        views, controls = z['obs'], z['controls']
    clock = json.loads(args.clock.read_text())['clock']
    env, branch = world(args.data, h), world(args.data, h)
    models = [NativeAgent(args.agent), NativeAgent(opponent_path(char, args.generation))]
    now = 0
    try:
        with (args.out/f"{h['fight']:03}.jsonl").open('x') as out:
            for t, kind in points(views[:, 0], h['fight'], args.samples):
                while now < t-WARM:
                    env.step(controls[now:now+1])
                    now += 1
                state = env.save_state(0)
                results = {o: branch_trial(branch, state, models, controls, views, t, kind, o, clock,
                                           101*t+h['fight']) for o in OPTIONS[kind]}
                print(json.dumps(dict(fight=h['fight'], char=char, frame=t, kind=kind,
                                      context=context(views[t-DELAY, 0]), options=results)), file=out, flush=True)
    finally:
        for agent in models:
            agent.close()
        branch.close()
        env.close()


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    for k in ('data', 'recordings', 'session', 'clock', 'agent', 'out'):
        p.add_argument('--'+k, type=Path, required=True)
    p.add_argument('--generation', required=True)
    p.add_argument('--samples', type=int, default=4)
    p.add_argument('--workers', type=int, default=4)
    args = p.parse_args()
    args.out.mkdir(exist_ok=False)
    with ProcessPoolExecutor(args.workers) as pool:
        list(pool.map(trials, [(args, f) for f in sorted(args.session.glob('fight-*.jsonl'))]))
