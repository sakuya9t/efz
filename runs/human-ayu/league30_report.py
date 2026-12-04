"""Summarize paired match outcomes by seed, preserving the three games of each set."""
import argparse
import json
from pathlib import Path

import numpy as np
from league30 import SEEDS, panel


def load(folder, stage):
    result = {}
    seeds = SEEDS[stage]
    for char, gen, challenge in panel(stage):
        for seed in seeds:
            path = folder / f'{char}-{seed}.jsonl'
            games = [json.loads(s) for s in path.read_text().splitlines()]
            keys = [(g['char'], g['generation'], g['challenge'], g['seed'], g['leg']) for g in games]
            if keys != [(char, gen, challenge, seed, leg) for leg in range(3)]:
                raise ValueError(f'Incomplete or mislabelled set {path}')
            result[char,seed] = games
    return result


def report(root, stage, arm):
    base = load(root/'base',stage)
    trial = load(root/arm,stage)
    seeds = sorted({seed for c,seed in trial})
    chars = [c for c,g,p in panel(stage)]
    def summarize(group):
        a = [g for seed in seeds for c in group for g in base[c,seed]]
        b = [g for seed in seeds for c in group for g in trial[c,seed]]
        delta = np.array([[(y['win']-x['win'])*100,y['net']-x['net']] for x,y in zip(a,b)])
        means = delta.reshape(len(seeds),-1,2).mean(1)
        sample = np.random.default_rng(31415).integers(len(seeds),size=(20000,len(seeds)))
        ci = np.quantile(means[sample].mean(1),[.025,.975],axis=0).T
        def rate(presses,frames):
            total = sum(g.get(frames, 0) for g in b)
            return round(64 * sum(g.get(presses, 0) for g in b) / total, 3) if total else None
        return dict(matches=len(b),base_wins=sum(x['win'] for x in a),wins=sum(x['win'] for x in b),
                    delta=means.mean(0).round(2).tolist(),ci95=ci.round(2).tolist(),
                    presses=rate('presses','frames'),defense_presses=rate('defense_presses','defense_frames'))
    panels = [('target',chars[:2]),('transfer',chars[2:]),('all',chars)]
    if stage == 'roster':
        panels = [('all', chars)]
    if stage in ('confirm','independent'):
        panels.append(('added_characters', chars[8:]))
    if stage == 'ground':
        panels.append(('omitted_from_replay_training', chars[4:]))
    return {k:summarize(group) for k,group in panels + [(c,[c]) for c in chars]}


if __name__=='__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('root',type=Path)
    p.add_argument('stage',choices=SEEDS)
    p.add_argument('arm')
    args = p.parse_args()
    print(json.dumps(report(args.root,args.stage,args.arm),indent=2))
