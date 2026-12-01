"""Fit three opportunity-specific choices on one session and evaluate on a later session."""
import argparse
import json
from pathlib import Path

import numpy as np

from initiative_trials33 import OPTIONS


def score(values):
    hp, first, _, _, down = np.moveaxis(values, -1, 0)
    return hp + 300*(first == 2) + 180*(first == 1) + 250*down


def summarize(train, test):
    model, report = {}, {}
    for kind in ('entry', 'guard', 'wake'):
        fit = [r for r in train if r['kind'] == kind]
        ref = [r for r in test if r['kind'] == kind]
        v = np.array([r['values'][:len(OPTIONS)] for r in fit])
        gain = score(v) - score(v)[:, :1]
        best = int(np.argmax(gain.mean(0)))
        # Require a positive lower one-standard-error bound across complete training fights.
        per_fight = np.array([gain[[r['fight'] == f for r in fit], best].sum()
                              for f in sorted({r['fight'] for r in train})])
        se = per_fight.std(ddof=1)*np.sqrt(len(per_fight))/len(fit)
        chosen = best if gain.mean(0)[best] > se else 0
        model[kind] = OPTIONS[chosen]
        values = np.array([r['values'] for r in ref])
        ids = np.array([r['fight'] for r in ref])
        delta = values[:, chosen, 0]-values[:, 0, 0]
        games = sorted({r['fight'] for r in test})
        weights = np.random.default_rng(3302).multinomial(len(games), [1/len(games)]*len(games), 4000)
        sums = np.array([delta[ids == f].sum() for f in games])
        counts = np.array([(ids == f).sum() for f in games])
        totals = weights @ counts
        ci = np.percentile((weights[totals > 0] @ sums)/totals[totals > 0], [2.5, 97.5])
        stats = {}
        for name, arm in [('baseline', 0), ('selected', chosen), ('best_training_arm', best)]:
            hp, first, frame, release, down = values[:, arm].T
            stats[name] = dict(net_hp=round(hp.mean(), 1), contact=int((first>0).sum()),
                               hit=int((first==2).sum()), guarded=int((first==1).sum()),
                               punished=int((first==-1).sum()), close_down=int(down.sum()))
            if kind == 'wake':
                stats[name]['within4'] = int(((first>0) & (frame-release<=4)).sum())
        report[kind] = dict(train=len(fit), test=len(ref), best=OPTIONS[best],
                            gain=round(gain[:, best].mean(), 1), se=round(se, 1),
                            choice=model[kind], hp_diff_ci=ci.tolist(), results=stats)
        if kind == 'wake':
            original = values[:, 0, 1] > 0
            shifted = values[:, len(OPTIONS):, 1] > 0
            report[kind]['rephase'] = dict(base=int(original.sum()),
                gained=((~original[:, None]) & shifted).sum(0).tolist(),
                lost=(original[:, None] & ~shifted).sum(0).tolist(),
                either_recovers=int((~original & shifted.any(1)).sum()))
    return dict(choices=model, results=report)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    for key in ('train', 'test', 'out'):
        p.add_argument('--'+key, type=Path, required=True)
    args = p.parse_args()
    train, test = ([json.loads(line) for line in path.read_text().splitlines()]
                   for path in (args.train, args.test))
    args.out.write_text(json.dumps(summarize(train, test), indent=2))
