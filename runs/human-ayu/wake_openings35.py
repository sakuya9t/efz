"""Count wake-up opportunities, first contact and damage following an ordinary wake-up block."""
import argparse
import csv
import json
from collections import Counter
from pathlib import Path

import numpy as np

from wake_block35 import RISING, GUARDS, RG, THROWN, contact, hurt
from wake_follow35 import DELAY, Follow, WINDOW


def audit(views):
    counts = Counter()
    actions = views[:, 50]
    rises = np.flatnonzero((actions[:-1] == RISING) & (actions[1:] != RISING)) + 1
    for rise in rises:
        if views[rise, 2] or views[rise, 3] or views[rise-1, 1] != views[rise, 1]:
            continue
        counts['rises'] += 1
        distance = 'close' if abs(views[rise, 4])*640 <= 100 else 'far'
        counts[distance] += 1
        for t in range(rise, min(rise+17, len(views))):
            v, w = views[t-1], views[t]
            if w[1] != views[rise, 1] or w[2] or w[3] or hurt(v, w):
                break
            guard = contact(v, w)
            hit = ((w[40] < v[40] and int(w[50]) not in GUARDS)
                   or (int(w[50]) in THROWN and int(v[50]) not in THROWN))
            if not (guard or hit):
                continue
            band = 'early' if t-rise <= 4 else 'late'
            counts[f'{distance}_{band}'] += 1
            counts[f'{band}_'+('hit' if hit else 'recoil' if int(w[50]) in RG else 'guard')] += 1
            if band == 'early' and guard and int(w[50]) not in RG:
                follow = Follow()
                for j in range(t, min(t+WINDOW, len(views)-1)):
                    follow.step(views[j], views[j+1])
                    if follow.result:
                        break
                counts['second_'+(follow.result or 'censored')] += 1
                if follow.result in ('hit', 'guard'):
                    counts['second_started_by_sight'] += int(follow.start <= DELAY)
                    counts['second_connected_by_sight'] += int(follow.age <= DELAY)
                # Count Ayu's first clean hit, stopping on any damage to her (including chip).
                for j in range(t+1, min(t+97, len(views))):
                    a, b = views[j-1], views[j]
                    if a[1] != b[1] or b[2]:
                        break
                    if hurt(a, b):
                        counts['ayu_hurt_first_96'] += 1
                        break
                    if ((b[40] < a[40] and int(b[50]) not in GUARDS)
                            or (int(b[50]) in THROWN and int(a[50]) not in THROWN)):
                        counts['ayu_hit_first_96'] += 1
                        break
                    if b[3]:
                        break
            break
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument('--archive', type=Path)
    source.add_argument('--records', nargs='+', type=Path)
    parser.add_argument('--manifest', type=Path, help='Use the replay sides listed by initiative33')
    parser.add_argument('--games', type=int, default=600)
    args = parser.parse_args()
    if args.manifest:
        if not args.archive:
            parser.error('--manifest requires --archive')
        paths = [args.archive/(stem+'.npz') for stem in json.loads(args.manifest.read_text())['archive']]
    elif args.archive:
        with (args.archive/'matches.csv').open() as f:
            rows = [r for r in csv.DictReader(f) if r['in_sync']=='1' and r['ended']=='ko']
        np.random.default_rng(3501).shuffle(rows)
        paths = [args.archive/f"{r['id']}-{r['side']}.npz" for r in rows[:args.games]]
    else:
        paths = [p for folder in args.records for p in sorted(folder.glob('*.npz'))]
    if not paths:
        parser.error('No recorded games')
    counts = Counter(games=len(paths))
    for path in paths:
        with np.load(path) as game:
            v = game['obs']
            counts.update(audit(v[:,0] if v.ndim == 3 else v))
    print(json.dumps(counts, sort_keys=True))


if __name__ == '__main__':
    main()
