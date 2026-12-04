"""Measure Ayu's wake-up contact and block pressure and calibrate a clock from human Ayu games."""
import argparse
from collections import Counter, defaultdict
import csv
import json
from pathlib import Path

import numpy as np

import tactics

DELAY = 11
LYING, RISING = 0x63, 0x60


def episodes(v):
    """Contiguous live wake-up or guard episodes, including the first frame out."""
    act = v[:, 50].astype(int)
    live = (v[:, 2] == 0) & (v[:, 3] == 0)
    for kind, mask in [('wake', np.isin(act, tactics.DOWN)), ('guard', np.isin(act, tactics.GUARDS))]:
        for b, e in zip(*tactics._runs(mask & live)):
            if e >= len(v) or not live[e] or v[e, 1] != v[b, 1]:
                continue
            if kind == 'wake':
                lying = np.flatnonzero(act[b:e] == LYING)
                if not len(lying) or act[e-1] != RISING:
                    continue
                b += int(lying[0])
            yield kind, int(b), int(e)


def clock_key(kind, v):
    return str(int(v[66] if kind == 'wake' else v[18]))


def load_view(path):
    with np.load(path) as d:
        obs = d['obs']
        if obs.ndim == 2:
            return obs
        return np.concatenate((obs[:, 0], d['final_obs'][None, 0]))


def count(v, samples=None):
    live = (v[:, 2] == 0) & (v[:, 3] == 0)
    me, foe = (tactics.Side(v[:, tactics.OBS], i) for i in (0, 1))
    counter = Counter(frames=int(live.sum()))
    # A new block from open play, after at least 48 live frames without either side
    # guarding, taking a hit, or being down. This excludes continuing blockstrings.
    engaged = (me.guard | foe.guard | me.hitstun | foe.hitstun | np.isin(me.act, tactics.DOWN)
               | np.isin(foe.act, tactics.DOWN) | ~live)
    recent = tactics._prev(tactics._recent(engaged, 47), True)
    counter['open_guards'] = int((foe.contact & ~recent & live).sum())
    combo = (v[:, 30] > 0) & live
    counter['combos'] = int((combo & ~tactics._prev(combo, False)).sum())
    for kind, b, e in episodes(v):
        if samples is not None:
            samples[kind][clock_key(kind, v[b])].append(e-b)
        if kind != 'wake':
            continue
        counter['wakes'] += 1
        # Landing is a movement event; a hitbox can touch before or after it.
        lo, hi = max(b, e-32), min(e+17, len(v))
        landing = np.flatnonzero(me.air[lo:hi-1] & ~me.air[lo+1:hi] & live[lo:hi-1]
                                 & (v[lo+1:hi, 1] == v[e, 1]))
        if len(landing):
            # The landing nearest this wake-up, positive if Ayu lands after the defender rises.
            offsets = landing + lo + 1 - e
            offset = int(min(offsets, key=abs))
            bucket = 'before' if offset < -4 else 'after' if offset > 4 else 'near'
            counter['landing_'+bucket] += 1
        counter['close'] += abs(float(v[e, 4])) * 640 <= 100
        counter['move'] += me.act[e] >= tactics.FIRST_OWN
        # New guard or real HP loss includes damage on the first frame out (and throws).
        for j in range(e, min(len(v), e + 17)):
            if j > e and (v[j-1, 1] != v[e, 1] or not live[j-1]):
                break
            guard = foe.contact[j]
            if me.hp[j] < me.hp[j-1]:
                counter['hit_back'] += 1
                break
            if guard or foe.hp[j] < foe.hp[j-1]:
                counter['within4' if j-e <= 4 else 'within16_only'] += 1
                break
    guards = tactics.pressure(me, foe, v[:, 4], live)
    for g in guards:
        counter['guards'] += 1
        counter['guard_contacts'] += g['contacts']
        counter['adv'] += g['adv'] >= 0
        counter['follow'] += g['next'] in ('guard', 'hit')
        if g['adv'] >= 0:
            counter['adv_follow'] += g['next'] in ('guard', 'hit')
    return counter


def main(args):
    recordings = sorted(args.recordings.glob('*.npz'))
    opponents = Counter()
    live = Counter()
    for path in recordings:
        v = load_view(path)
        opponents[tactics.names()[int(v[0, 66])]] += 1
        live.update(count(v))
    rng = np.random.default_rng(3301)
    with (args.archive / 'matches.csv').open() as f:
        archive = list(csv.DictReader(f))
    samples = {kind: defaultdict(list) for kind in ('wake', 'guard')}
    community = Counter()
    selected = []
    for char, n in sorted(opponents.items()):
        rows = [r for r in archive if r['opponent'] == char and r['in_sync'] == '1' and r['ended'] == 'ko']
        for r in rng.choice(rows, min(4*n, len(rows)), replace=False):
            path = args.archive / f"{r['id']}-{r['side']}.npz"
            selected.append(path.stem)
            community.update(count(load_view(path), samples))
    clock = {}
    for kind, groups in samples.items():
        clock[kind] = {k: round(float(np.median(v))) for k, v in groups.items() if len(v) >= 4}
        clock[kind]['default'] = round(float(np.median([n for g in groups.values() for n in g])))
    args.out.write_text(json.dumps(dict(live=dict(live), community=dict(community), archive=selected,
                                        fights=len(recordings), clock=clock), indent=2, default=int))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('recordings', 'archive', 'out'):
        parser.add_argument('--'+key, type=Path, required=True)
    main(parser.parse_args())
