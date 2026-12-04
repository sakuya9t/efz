"""Freeze the round 32 candidate from development scores before scoring independent sets."""
import argparse
import hashlib
import json
from pathlib import Path

from league30_report import report


def select(root):
    models = {
        'recover': root / 'recover/ayu-round32-recover.efzagent',
        'throw': root / 'throw/ayu-round32-throw.efzagent',
        **{name: root / f'round32-{name}.efzagent'
           for name in ('context', 'recovery-context', 'sharp-context')},
    }
    scores = {}
    for name in models:
        result = report(root / 'dev', 'dev', name)
        if (result['all']['wins'] > result['all']['base_wins']
                and 1.2 <= result['all']['presses'] <= 2.1
                and result['all']['defense_presses'] <= 2.2
                and all(result[group]['delta'][0] >= 0 for group in ('target', 'transfer'))):
            scores[name] = min(result[group]['delta'][1] for group in ('target', 'transfer'))
    if not scores:
        raise ValueError('No eligible development candidate')
    winner = max(scores, key=scores.get)
    file = models[winner]
    with (root / 'selection.json').open('x') as out:
        json.dump(dict(arm=winner, scores=scores, file=str(file),
                       sha256=hashlib.sha256(file.read_bytes()).hexdigest()), out, indent=2)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    select(parser.parse_args().root)
