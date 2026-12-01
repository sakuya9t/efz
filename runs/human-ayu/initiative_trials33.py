"""Branch exact game records to learn when to start pressure and when Ayu should make contact."""
import argparse
from concurrent.futures import ProcessPoolExecutor
import json
from pathlib import Path

import numpy as np

from efz_env import EfzVecEnv
from efz_env.actions import A, B, BACK, DOWN, FORWARD, UP
from human_approach29 import world
from initiative33 import DELAY, LYING, clock_key
import tactics

FREE_GROUND = (0, 1, 2, 3, 7, 8)
OPTIONS = ('recorded', 'low-6', 'low+0', 'low+6', 'mid-6', 'mid+0', 'mid+6',
           'jump-6', 'jump+0', 'jump+6')
REPHASE = (-6, 6)  # Offline diagnostics only, never actions for a fitted policy.
HORIZON = 96


def cues(v, prev, neutral_ready):
    if v[2] or v[3] or v[20] or v[21]:
        return
    action = int(v[50])
    if action == LYING and prev[50] != LYING:
        return 'wake'
    if action in tactics.GUARDS and int(prev[50]) not in tactics.GUARDS:
        return 'guard'
    dist = abs(float(v[4])) * 640
    if (neutral_ready and dist <= 135 and int(v[18]) in FREE_GROUND
            and action in FREE_GROUND and not (v[39] or v[71] or v[52])):
        return 'entry'


def lead_for(kind, v, clock):
    if kind == 'entry':
        return 14
    table = clock[kind]
    return max(5, min(65, table.get(clock_key(kind, v), table['default']) - DELAY))


def script(option, lead):
    """One approach and one button edge. Move the jump and its strike together."""
    move, shift = option[:-2], int(option[-2:])
    startup = {'low': 4, 'mid': 5, 'jump': 7}[move]
    strike = max(1, lead + shift - startup)
    seq = [FORWARD] * strike
    if move == 'jump':
        launch = max(0, strike - 18)
        seq[launch] = UP | FORWARD
    button = DOWN | A if move == 'low' else B
    return seq + [button, button] + [DOWN | BACK] * 3


def fight_job(job):
    fight, recordings, data, clock = job
    with fight.open() as stream:
        header = json.loads(stream.readline())
    if header['players'][0]['name'] != 'ayu' or header['mode_name'] != 'vs human':
        return []
    with np.load(recordings / f"{header['session']}-{header['fight']:03}.npz") as d:
        views = np.concatenate((d['obs'][:, 0], d['final_obs'][None, 0]))
        inputs = d['controls']
    points = []
    last_entry = last_exchange = -HORIZON
    for b in range(1, len(inputs) - DELAY):
        v = views[b]
        if (v[2] or v[3] or v[20] or v[52] or int(v[18]) in tactics.DOWN + tactics.GUARDS
                or int(v[50]) in tactics.DOWN + tactics.GUARDS):
            last_exchange = b
        kind = cues(v, views[b-1], b-last_exchange >= 24 and b-last_entry >= HORIZON)
        if kind is None:
            continue
        t = b + DELAY
        if views[t, 1] != views[b, 1] or views[t, 3]:
            continue
        if kind == 'entry':
            last_entry = b
        points.append((t, kind, lead_for(kind, views[b], clock)))
    env = world(data, header)
    batch = EfzVecEnv(data, len(OPTIONS) + len(REPHASE), num_threads=1, rounds_to_win=header['rounds_to_win'],
                      skip_noninteractive=False, autoreset='disabled', reward_match=0)
    batch.set_matches(chars=tuple(p['name'] for p in header['players']), stage=header['stage'])
    batch.reset()
    current = 0
    rows = []
    try:
        for t, kind, lead in points:
            while current < t:
                env.step(inputs[current:current+1])
                current += 1
            np.testing.assert_allclose(env.obs[0, 0], views[t], rtol=0, atol=1e-6)
            state = env.save_state(0)
            for i in range(batch.num_envs):
                batch.load_state(i, state)
            seqs = [[]] + [script(o, lead) for o in OPTIONS[1:]]
            # Move the whole recorded approach (including jump/landing timing) on a game copy.
            # The two shifts are diagnostic controls; the earlier one accesses future tape.
            for shift in REPHASE:
                hold = int(inputs[t-1, 0]) & 15
                prefix = []
                for age in range(min(lead+16, len(inputs)-t)):
                    j = t+age-shift
                    if j >= len(inputs) or views[j, 1] != views[t, 1] or views[j, 3]:
                        break
                    prefix.append(hold if j < t else int(inputs[j, 0]))
                seqs.append(prefix if kind == 'wake' else [])
            rows.append(dict(fight=header['fight'], opponent=header['players'][1]['name'], t=t,
                             kind=kind, distance=round(abs(float(views[t-DELAY, 4]))*640), lead=lead,
                             values=rollout(batch, inputs, views, t, kind, seqs)))
    finally:
        batch.close()
        env.close()
    return rows


def rollout(batch, inputs, views, start, kind, seqs):
    n = len(seqs)
    net = np.zeros(n, int)
    touch = np.zeros(n, int)  # first new hit (2), guard (1), or Ayu hurt (-1)
    frame = np.full(n, -1)
    down = np.zeros(n, bool)
    ended = np.zeros(n, bool)
    release = np.full(n, -1)
    for age in range(min(HORIZON, len(inputs)-start)):
        t = start + age
        ctrl = np.tile(inputs[t], (n, 1))
        for i, seq in enumerate(seqs):
            if age < len(seq):
                ctrl[i, 0] = seq[age]
        before = batch.obs[:, 0].copy()
        batch.step(ctrl)
        after = batch.obs[:, 0]
        if not ended[0]:
            np.testing.assert_allclose(after[0], views[t+1], rtol=0, atol=1e-6)
        dealt = np.maximum(0, np.rint((before[:, 40].clip(0)-after[:, 40].clip(0))*9999)).astype(int)
        taken = np.maximum(0, np.rint((before[:, 8].clip(0)-after[:, 8].clip(0))*9999)).astype(int)
        net += (dealt-taken) * ~ended
        guard = np.isin(after[:, 50], tactics.GUARDS)
        guard &= (before[:, 50] != after[:, 50]) | (before[:, 51] > after[:, 51])
        left = ~np.isin(after[:, 50], tactics.DOWN)
        release[(release < 0) & left] = age
        if kind == 'wake':
            window = (release >= 0) & (age-release <= 16)
        else:
            window = age < 44
        first = (touch == 0) & ~ended & window
        new = np.where(taken, -1, np.where(guard, 1, 2*(dealt>0)))
        frame[first & (new != 0)] = age
        touch[first] = new[first]
        down |= ~ended & (before[:, 50] != LYING) & (after[:, 50] == LYING) & (abs(after[:, 4])*640 <= 100)
        ended |= (after[:, 3] != 0) | (after[:, 1] != views[start, 1])
        if ended.all():
            break
    return np.column_stack((net, touch, frame, release, down)).astype(int).tolist()


def main(args):
    clock = json.loads(args.clock.read_text())['clock']
    jobs = [(f, args.recordings, args.data, clock) for f in sorted(args.session.glob('fight-*.jsonl'))]
    if not jobs:
        raise ValueError('No fight records found')
    with ProcessPoolExecutor(args.workers) as pool, args.out.open('x') as out:
        for result in pool.map(fight_job, jobs):
            for row in result:
                print(json.dumps(row), file=out)
            out.flush()


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    for k in ('clock', 'data', 'session', 'recordings', 'out'):
        p.add_argument('--'+k, type=Path, required=True)
    p.add_argument('--workers', type=int, default=2)
    main(p.parse_args())
