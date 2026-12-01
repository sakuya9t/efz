"""Summarize paired full matches, resampling complete three-game sets for HP uncertainty."""
import argparse
from collections import Counter
import json
from pathlib import Path

import numpy as np


def summary(games):
    total = Counter()
    for g in games:
        total.update({k: v for k, v in g.items() if isinstance(v, (int, float))})
    mins = total['frames']/3840
    result = dict(matches=len(games), wins=total['win'], net_hp=round(total['net']/len(games)),
                wakes=total['wakes'], close=total['close'], within4=total['within4'],
                within16=total['within16'], wakes_min=round(total['wakes']/mins,2),
                close_min=round(total['close']/mins,2), guards_min=round(total['guards']/mins,2),
                follow_hits_min=round(total['follow_hit']/mins,2),
                follow_blocks_min=round(total['follow_guard']/mins,2),
                presses=round(64*total['presses']/total['frames'],2),
                defending=round(64*total['defense_presses']/max(1,total['defense_frames']),2))
    if any('wake_hit16' in g or 'neutral_guard' in g for g in games):
        result.update(neutral_guards_min=round(total['neutral_guard']/mins,2),
                      neutral_hits_min=round(total['neutral_hit']/mins,2),
                      wake_follow=total['wake_follow'], wake_hits=total['wake_hit16'])
    return result


def compare(reference, candidate):
    key = lambda g:(g['char'],g['seed'],g['leg'])
    a, b = ({key(g):g for g in games} for games in (reference,candidate))
    if a.keys() != b.keys() or len(a) != len(reference) or len(b) != len(candidate):
        raise ValueError('Mismatched or duplicate match keys')
    seeds = sorted({k[:2] for k in a})
    draws = np.random.default_rng(34331).integers(len(seeds),size=(10000,len(seeds)))
    def totals(rows, key):
        return np.array([sum(rows[c,s,i].get(key,0) for i in range(3)) for c,s in seeds])

    diffs = (totals(b,'net')-totals(a,'net'))/3
    out = dict(net_hp=round(float(diffs.mean())),
               ci=np.rint(np.percentile(diffs[draws].mean(1),[2.5,97.5])).astype(int).tolist())
    metrics = [('close_min','close','frames',3840),('within4_pp','within4','wakes',100)]
    if any('neutral_guard' in g for g in reference+candidate):
        metrics.append(('neutral_guards_min','neutral_guard','frames',3840))
    for name, key, denominator, scale in metrics:
        rates = []
        for rows in (a,b):
            num,den = totals(rows,key),totals(rows,denominator)
            rates.append(scale*num[draws].sum(1)/np.maximum(1,den[draws].sum(1)))
        out[name+'_ci'] = np.round(np.percentile(rates[1]-rates[0],[2.5,97.5]),2).tolist()
    return out


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--matches', type=Path, nargs='+', required=True)
    p.add_argument('--out', type=Path, required=True)
    a = p.parse_args()
    groups = {}
    out = {}
    for method in ('native','immediate','sequence'):
        games = [json.loads(l) for folder in a.matches for path in sorted(folder.glob(method+'-*.jsonl'))
                 for l in path.read_text().splitlines()]
        groups[method] = games
        if games:
            out[method] = {'all':summary(games)}
            for c in sorted({g['char'] for g in games}):
                out[method][c] = summary([g for g in games if g['char']==c])
    for name in ('immediate','native'):
        if groups[name] and groups['sequence']:
            out['sequence_minus_'+name] = compare(groups[name],groups['sequence'])
    a.out.write_text(json.dumps(out,indent=2))
