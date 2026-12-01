"""Paired three-match sets for round 30, with separate development and confirmation panels."""
import argparse
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
import json
from pathlib import Path

import numpy as np

from approach29 import DELAY, Defender, HERE
from efz_env.export import NativeAgent
from neutral_trials import env_for
from tactics import GUARDS

SEEDS = {'dev': range(2101,2104), 'confirm': range(3201,3209), 'ground': range(4301,4304),
         'independent': range(7511,7523), 'roster': range(8901,8909), 'timed': range(9201,9205)}

def panel(stage):
    if stage == 'roster':
        return [(c, 'exploiter', None) for c in
                ('akane', 'akiko', 'mai', 'minagi', 'mio', 'misaki', 'misuzu', 'nayuki', 'shiori')]
    if stage == 'ground':
        return [('mishio','exploiter17',.85), ('nagamori','exploiter',.85)] + [
            (c,'exploiter17',None) for c in ('sayuri','kano','ikumi','makoto','mayu','nayukib')]
    if stage == 'independent':
        return [('mishio','exploiter16',.85), ('nagamori','exploiter',.85)] + [
            (c,'exploiter16',None) for c in ('sayuri','exnanase','kano','nanase','mizukab','kaori',
                                              'ikumi','makoto','mayu','nayukib')]
    generation = {'dev': 'exploiter18', 'confirm': 'exploiter19', 'timed': 'exploiter15'}[stage]
    # Nagamori has two generations. Reserve the non-training build for both panels.
    targets = [('mishio', generation, .85), ('nagamori', 'exploiter', .85)]
    others = ['sayuri', 'exnanase', 'kano', 'nanase', 'mizukab', 'kaori']
    if stage == 'confirm':
        others += ['ikumi', 'makoto', 'mayu', 'nayukib']
    return targets + [(c, generation, None) for c in others]


def play(job, intervention=None):
    data, path, dest, char, generation, probability, seed, budget = job
    env = env_for(data)
    mine, foe = NativeAgent(path), NativeAgent(HERE / char / generation / 'combos.efzagent')
    try:
        if mine.delay != DELAY or foe.delay != DELAY:
            raise ValueError('Incompatible reaction delay')
        env.set_matches(chars=('ayu', char))
        env.seed(0, seed)
        env.reset()
        mine.attach(env, 0, 0, seed=seed)
        foe.attach(env, 0, 1, seed=seed+1)
        if budget:
            mine.plan_budget(budget, settle=True, own=27)
        defender = Defender(char, probability, seed+2)
        controls = np.zeros((1,2), dtype=np.uint8)
        games = []
        for leg in range(3):
            if leg:
                mine.next_match()
                foe.next_match()
                env.reset()
            last_input, old_round = 0, -1
            counts = Counter()
            while True:
                v,w = env.obs[0]
                if int(v[1]) != old_round:
                    defender.clear()
                    if intervention is not None:
                        intervention.reset()
                    old_round = int(v[1])
                live = not (v[2] or v[3])
                x,y = mine.step(v,live), foe.step(w,live)
                if intervention is not None:
                    x = intervention.step(v, x, counts)
                y = defender.step(w,y)
                mine.played(x)
                foe.played(y)
                controls[0] = x,y
                presses = ((x & ~last_input) >> 4).bit_count()
                last_input = x
                counts['presses'] += presses
                counts['frames'] += 1
                if v[20] or int(v[18]) in GUARDS:
                    counts['defense_frames'] += 1
                    counts['defense_presses'] += presses
                _, reward, done, cut, info = env.step(controls)
                counts['net'] += round(float(reward[0,0])*9999)
                if cut[0]:
                    raise ValueError('Truncated match')
                if done[0]:
                    break
            if budget:
                stats = mine.stats()
                counts.update({k: stats[k] for k in ('route_plans', 'route_late', 'route_settled')})
                counts['route_budget'] = budget
            games.append(dict(counts, seed=seed, leg=leg, win=int(info['winner'][0]==0),
                              char=char, generation=generation, challenge=probability))
        with dest.open('x') as f:
            for game in games:
                print(json.dumps(game), file=f)
    finally:
        mine.close()
        foe.close()
        env.close()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--agent', required=True, type=Path)
    p.add_argument('--data', required=True, type=Path)
    p.add_argument('--out', required=True, type=Path)
    p.add_argument('--stage', choices=SEEDS, required=True)
    p.add_argument('--workers', type=int, default=6)
    args = p.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    seeds = SEEDS[args.stage]
    jobs = []
    for seed in seeds:
        for char,generation,probability in panel(args.stage):
            dest = args.out / f'{char}-{seed}.jsonl'
            if dest.exists():
                raise FileExistsError(dest)
            jobs.append((args.data, args.agent, dest, char, generation, probability, seed,
                         7700 if args.stage == 'timed' else 0))
    with ProcessPoolExecutor(args.workers) as pool:
        list(pool.map(play,jobs))


if __name__=='__main__':
    main()
