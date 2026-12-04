"""Branch from community fights excluded from both route libraries at a calibrated planning budget."""
import argparse
import csv
import json
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

from efz_env.export import NativeAgent
from human_approach29 import exchange_starts, first_hit_starts
from neutral_trials import env_for
from train_approach29 import recover, WARM, IDLE


def rows(path):
    with path.open(encoding='utf-8-sig') as f:
        return list(csv.DictReader(f))


def select(archive):
    with np.load(archive / 'combo-library-victims.npz') as z:
        source = {str(m['id']) for m in json.loads(str(z['meta']))}
    names = {r['player']: r['name'] for r in rows(archive / 'player_names.csv')}
    opponents = {(r['id'], int(r['side'])): r['player'] for r in rows(archive / 'players.csv')}
    files = {r['id']: str(archive.joinpath(*r['path'].split('\\'))) for r in rows(archive / 'index.csv')}
    records = rows(archive / 'datasets/ayu/matches.csv')
    np.random.default_rng(3255).shuffle(records)
    used = set()
    selected = []
    for char in ('makoto', 'ikumi', 'mayu', 'nayukib'):
        count = 0
        for row in records:
            rid, side = row['id'], int(row['side'])
            if rid in source or row['in_sync'] != '1' or row['ended'] != 'ko' or row['opponent'].lower() != char:
                continue
            player = opponents.get((rid, 1-side))
            if player is None or player in used or names[player].lower() in ('efzplayer', 'efz_bot'):
                continue
            used.add(player)
            selected.append(dict(id=rid, side=side, char=char, file=files[rid], player=player,
                                 frames=int(row['frames']), winner=int(row['winner'])))
            count += 1
            if count == 6:
                break
        if count == 0:
            raise ValueError(f'No eligible games against {char}')
    return selected


def trial(state, branch, views, inputs, t, side, agent, seed):
    branch.load_state(0, state)
    agent.attach(branch, 0, side, seed=seed)
    agent.plan_budget(7700, settle=True, own=27)
    for j in range(t-WARM, t):
        v = branch.obs[0, side]
        agent.step(v, not (v[2] or v[3]))
        agent.played(int(inputs[j, side]))
        branch.step(inputs[j:j+1])
    np.testing.assert_allclose(branch.obs[0], views[t], rtol=0, atol=1e-6)
    net = 0
    for j in range(t, min(len(inputs), t + 160)):
        pair = inputs[j:j+1].copy()
        v = branch.obs[0, side]
        pair[0, side] = agent.step(v, not (v[2] or v[3]))
        _, reward, done, cut, info = branch.step(pair)
        if info['replay'][0]:
            raise ValueError('Branch is still playing the original replay')
        net += round(float(reward[0, side]) * 9999)
        if done[0] or cut[0] or branch.obs[0, side, 1] != views[t, side, 1]:
            break
    return net


def compare(job):
    record, data, paths, out = job
    src, branch = env_for(data), env_for(data)
    agents = [NativeAgent(path) for path in paths]
    try:
        views, inputs = recover(src, record)
        side = record['side']
        ayu_first = views[:, [side, 1-side]]
        starts = ([(t, 'exchange') for t in exchange_starts(ayu_first)[::2]] +
                  [(t, 'first_hit') for t in first_hit_starts(ayu_first)[::2]])
        current = 0
        results = []
        for t, kind in sorted(starts):
            while current < t - WARM:
                src.step(IDLE)
                current += 1
            state = src.save_state(0)
            for draw in range(2):
                seed = int(record['id']) * 371 + t + draw*8191
                hp = [trial(state, branch, views, inputs, t, side, agent, seed) for agent in agents]
                results.append(dict(kind=kind, frame=t, draw=draw, net=hp))
        with (out / f"{record['id']}.json").open('x') as f:
            json.dump(dict(char=record['char'], player=record['player'], trials=results), f)
    finally:
        for agent in agents:
            agent.close()
        branch.close()
        src.close()


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    for key in ('archive', 'data', 'out'):
        p.add_argument('--' + key, required=True, type=Path)
    p.add_argument('--agents', required=True, nargs=2, type=Path)
    p.add_argument('--workers', type=int, default=3)
    args = p.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    records = select(args.archive)
    (args.out / 'manifest.json').write_text(json.dumps(records, indent=2))
    with ProcessPoolExecutor(args.workers) as pool:
        list(pool.map(compare, ((r, args.data, args.agents, args.out) for r in records)))
