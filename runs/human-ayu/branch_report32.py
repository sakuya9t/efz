"""Pair the two builds within each recorded position, then resample entire fights."""
import argparse
from collections import defaultdict
import json
from pathlib import Path

import numpy as np


def summarize(games):
    means = np.array([np.mean(rows) for rows in games])
    bootstrap = np.random.default_rng(3200).choice(means, size=(20000, len(means))).mean(1)
    return dict(fights=len(games), paired_draws=sum(map(len, games)),
                favorable_fights=int(np.sum(means > 0)), mean_net_hp=round(float(means.mean()), 2),
                ci95=np.quantile(bootstrap, [.025, .975]).round(2).tolist())


def tester(folder):
    groups = defaultdict(list)
    for path in sorted(folder.glob('*.jsonl')):
        rows = [json.loads(s) for s in path.read_text().splitlines()]
        if not rows or len({(t, draw) for t, draw, _ in rows}) != len(rows):
            raise ValueError(f'Incomplete or duplicated position in {path}')
        diff = [b-a for _, _, (a, b) in rows]
        groups[path.stem.split('-')[0]].append(diff)
        groups['all'].append(diff)
    if len(groups['all']) != 28:
        raise ValueError('Expected all 28 tester fights')
    return {k: summarize(g) for k, g in groups.items()}


def community(folder):
    manifest = json.loads((folder / 'manifest.json').read_text())
    kinds = defaultdict(lambda: defaultdict(list))
    for record in manifest:
        fight = json.loads((folder / f"{record['id']}.json").read_text())
        if (record['player'], record['char']) != (fight['player'], fight['char']):
            raise ValueError('Mismatched community record')
        trials = fight['trials']
        if len({(r['kind'], r['frame'], r['draw']) for r in trials}) != len(trials):
            raise ValueError('Duplicate community trial')
        for kind in ('exchange', 'first_hit'):
            diff = [r['net'][1]-r['net'][0] for r in trials if r['kind'] == kind]
            if diff:
                kinds[kind][record['char']].append(diff)
                kinds[kind]['all'].append(diff)
    return {kind: {group: summarize(games) for group, games in groups.items()}
            for kind, groups in kinds.items()}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--community', action='store_true')
    args = parser.parse_args()
    print(json.dumps((community if args.community else tester)(args.folder), indent=2))
