"""Summarize paired route trials, giving each fight equal weight in bootstrap intervals."""
import argparse
import json
from pathlib import Path

import numpy as np


def summarize(folder):
    games = {}
    for path in sorted(folder.glob('*.jsonl')):
        rows = [json.loads(line) for line in path.read_text().splitlines()]
        if not rows or len({r['frame'] for r in rows}) != len(rows):
            raise ValueError(f'Incomplete or duplicate trial in {path}')
        games[path.stem] = rows
    if not games:
        raise ValueError(f'No trials in {folder}')

    def group(selected, index):
        diffs = [[row['options'][index]['dealt'] - row['options'][0]['dealt'] for row in rows]
                 for rows in selected]
        values = np.concatenate(diffs)
        means = np.array([np.mean(row) for row in diffs])
        draws = np.random.default_rng(3232).choice(means, size=(20000, len(means))).mean(1)
        return dict(fights=len(selected), hits=len(values), better=int(sum(values > 0)),
                    worse=int(sum(values < 0)), mean_hp_per_hit=round(float(values.mean()), 2),
                    mean_hp_by_fight=round(float(means.mean()), 2),
                    fight_ci95=np.round(np.quantile(draws, [.025, .975]), 2).tolist())

    n = len(next(iter(games.values()))[0]['options'])
    sessions = sorted({name.split('-')[0] for name in games})
    groups = {tag: [rows for name, rows in games.items() if name.startswith(tag+'-')] for tag in sessions}
    groups['all'] = list(games.values())
    return [{tag: group(selected, index) for tag, selected in groups.items()} for index in range(1, n)]


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    print(json.dumps(summarize(parser.parse_args().folder), indent=2))
