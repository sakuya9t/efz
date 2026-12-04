"""Summarize counterfactual branches and complete paired three-game sets for round 29."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path

import numpy as np
from approach29 import OPTIONS


def read(path):
    return [json.loads(line) for line in path.read_text().splitlines()]


def branches(root):
    model = json.loads((root/'model.json').read_text())
    scores = defaultdict(list)
    for path in sorted((root/'samples').glob('*.jsonl')):
        for row in read(path):
            k = int(np.argmax(np.asarray(model[row['char']]) @ row['x']))
            actual = np.array(row['options'][OPTIONS[k]])
            baseline = np.array(row['options']['jump'])
            scores[row['split'],row['char']].append((row['id'],row['player'],k,actual-baseline))
    for group, items in sorted(scores.items()):
        ids, players, choices, deltas = zip(*items)
        d = np.stack(deltas)
        print(*group, len(items)//2, 'positions', len(set(ids)), 'replays', len(set(players)), 'defenders',
              'choices', dict(Counter(OPTIONS[k] for k in choices)),
              'change in HP dealt, taken, net', *np.rint([*d.mean(0), np.mean(d[:,0]-d[:,1])]).astype(int))


def full_sets(root):
    panels = defaultdict(lambda:defaultdict(dict))
    for path in sorted(root.glob('*-*-*-*-*.jsonl')):
        stage, char, profile, seed, arm = path.stem.split('-')
        games = read(path)
        if len(games)!=3 or [r['leg'] for r in games]!=[0,1,2] or any(r['seed']!=int(seed) for r in games):
            raise ValueError(f'Incomplete or mislabelled set in {path}')
        panels[stage,char,profile][arm][int(seed)] = games
    merged = defaultdict(lambda:defaultdict(list))
    for (stage,char,profile), groups in sorted(panels.items()):
        seeds = sorted(groups['base'])
        for arm, sets in sorted(groups.items()):
            if seeds != sorted(sets):
                raise ValueError(f'Unpaired {stage} {char} {profile} {arm}')
            games = [g for seed in seeds for g in sets[seed]]
            counts = Counter()
            for g in games:
                counts.update(g['counts'])
            print(stage,char,profile,arm, 'wins', sum(g['win'] for g in games), '/',len(games),
                  'net HP/game',round(np.mean([g['net'] for g in games])),
                  'signature hits',counts['signature'] if char in ('mishio','nagamori') else None,
                  'raw jumping B',counts['raw_jB'],
                  'choices',{k:v for k,v in counts.items() if k.startswith('choice_')},
                  'presses/s',round(counts['presses']*64/sum(g['frames'] for g in games),2)
                  if all('presses' in g['counts'] for g in games) else None)
            if stage in ('test','confirm') and arm!='base':
                group = 'confirmation' if stage=='confirm' else (
                    'target' if char in ('mishio','nagamori') else 'control')
                for seed in seeds:
                    a=sets[seed]
                    b=groups['base'][seed]
                    merged[group,arm][seed].extend((x['win']-y['win'],x['net']-y['net']) for x,y in zip(a,b))
    for group, by_seed in sorted(merged.items()):
        d=np.array([np.mean(v, axis=0) for v in by_seed.values()])*[100,1]
        ci=np.quantile(d[np.random.default_rng(83).integers(len(d),size=(5000,len(d)))].mean(1),
                       [.025,.975],axis=0).T
        print(*group,'paired change in win points, HP/game',d.mean(0).round(1).tolist(),
              '95% interval resampling seeds',ci.round(1).tolist())


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('root',type=Path)
    root=p.parse_args().root
    branches(root)
    full_sets(root)
