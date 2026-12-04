"""Summarize complete, paired three-match sets and compare all arms to the reference."""
import argparse
import json
from collections import Counter
from pathlib import Path

import numpy as np


def read(paths):
    games = {}
    for path in paths:
        for line in path.read_text().splitlines():
            row = json.loads(line)
            key = (row['char'], row['seed'], row['leg'])
            if key in games:
                raise ValueError(f'Duplicate game {key}')
            games[key] = row
    groups = {k[:2] for k in games}
    expected = {group+(leg,) for group in groups for leg in range(3)}
    if not groups or games.keys() != expected:
        raise ValueError('Expected complete three-match sets')
    return games


def summary(rows):
    total = Counter()
    for r in rows:
        total.update({k: v for k, v in r.items() if isinstance(v, (int, float))})
    result = dict(games=len(rows), wins=total['win'], hp=round(total['net']/len(rows)),
                early_blocks=total['blocks'], hit=total['second_hit'], guard=total['second_guard'],
                hurt=total['second_hurt'], started_by_sight=total['started_by_sight'],
                games_with_block=sum(r.get('blocks', 0)>0 for r in rows),
                uses=total['choice_human_guard'], changed_frames=total['changed_frames'],
                presses_per_s=round(64*total['presses']/total['frames'], 3),
                defense_presses_per_s=(round(64*total['defense_presses']/total['defense_frames'], 3)
                                       if total['defense_frames'] else None))
    if 'wakes' in total:
        result.update({k: total[k] for k in ('wakes','close','within4','within16','distant_cue','approach_changed')})
    if any('wake_hit16' in r or 'wake_guard16' in r or 'wake_recoil16' in r for r in rows):
        result.update({f'wake_{kind}{n}': total[f'wake_{kind}{n}']
                       for kind in ('hit','guard','recoil') for n in (4,16)})
    return result


def compare(reference, candidate):
    if reference.keys() != candidate.keys():
        raise ValueError('Mismatched characters, seeds or legs')
    groups = sorted({k[:2] for k in reference})
    arms = []
    for games in (reference, candidate):
        sums = []
        for group in groups:
            rows = [games[group+(leg,)] for leg in range(3)]
            sums.append([sum(r['net'] for r in rows),sum(r.get('blocks',0) for r in rows),
                         sum(r.get('second_hit',0)+r.get('second_guard',0) for r in rows),
                         sum(r['win'] for r in rows),sum(r.get('wakes',0) for r in rows),
                         sum(r.get('within4',0) for r in rows)])
        arms.append(np.array(sums))
    draws = np.random.default_rng(3511).integers(len(groups), size=(10000,len(groups)))
    base, new = [s[draws].sum(axis=1) for s in arms]
    keep = (new[:,1]>0) & (base[:,1]>0)
    rate = 100*(new[keep,2]/new[keep,1]-base[keep,2]/base[keep,1])
    def interval(values):
        return np.percentile(values, [2.5,97.5]).round(1).tolist() if len(values) else None
    result = dict(hp_gain_ci=interval((new[:,0]-base[:,0])/len(reference)),
                  win_pp_ci=interval(100*(new[:,3]-base[:,3])/len(reference)),
                  conversion_pp_ci=interval(rate))
    keep = (new[:,4]>0) & (base[:,4]>0)
    if keep.any():
        result['within4_pp_ci'] = interval(100*(new[keep,5]/new[keep,4]-base[keep,5]/base[keep,4]))
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('reference', type=Path)
    parser.add_argument('others', nargs='*', type=Path)
    args = parser.parse_args()
    reference = read(sorted(args.reference.glob('*.jsonl')))
    result = {}
    for folder in [args.reference]+args.others:
        data = read(sorted(folder.glob('*.jsonl')))
        rows = list(data.values())
        result[folder.name] = dict(**summary(rows), **compare(reference, data),
            characters={c: summary([r for r in rows if r['char']==c])
                        for c in sorted({r['char'] for r in rows})})
        if len({bool(r['challenge']) for r in rows}) > 1:
            for kind, enabled in [('anti_air', True), ('ordinary', False)]:
                sub = {k:r for k,r in data.items() if bool(r['challenge']) == enabled}
                base = {k:reference[k] for k in sub}
                result[folder.name][kind] = dict(**summary(list(sub.values())), **compare(base, sub))
    print(json.dumps(result, indent=2))
