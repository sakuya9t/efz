"""Compare immediate damage credit with credit after the defender can answer."""
import argparse
import json
from pathlib import Path

import numpy as np

from sequence34 import OPTIONS

METRICS = ('early', 'hp', 'wakes', 'close', 'within4', 'within16', 'follow_hit', 'follow_guard')


def load_rows(folder):
    rows = [json.loads(line) for p in sorted(folder.glob('*.jsonl')) for line in p.read_text().splitlines()]
    if not rows:
        raise ValueError(f'No branch trials in {folder}')
    return rows


def objective(r, long):
    if not long:
        return r['early']
    return (r['hp'] + 350*bool(r.get('close')) + 140*bool(r.get('within4'))
            + 200*bool(r.get('follow_guard')) + 300*bool(r.get('follow_hit')))


def fit(rows, long):
    """Shrink small distance groups toward the pooled estimate, retaining fight clustering."""
    model = {}
    for kind, options in OPTIONS.items():
        group = [r for r in rows if r['kind'] == kind]
        values = np.array([[objective(r['options'][o], long) for o in options] for r in group])
        delta = values-values[:, :1]
        fights = np.array([r['fight'] for r in group])
        for where in ('near', 'far'):
            local = np.array([r['context'] == where for r in group], float)
            weights = local + 24/len(group)
            mean = np.average(delta, axis=0, weights=weights)
            residual = (delta-mean)*weights[:, None]
            sums = np.array([residual[fights == f].sum(0) for f in np.unique(fights)])
            se = np.sqrt((sums**2).sum(0))/weights.sum()
            conservative = mean-se
            order = np.argsort(-conservative, kind='stable')
            chosen = []
            for k in order:
                if conservative[k] <= 15 or len(chosen) == 2:
                    break
                if not any(np.array_equal(delta[:, k], delta[:, j]) for j in chosen):
                    chosen.append(k)
            if chosen:
                # Retain a native response on a fifth of these opportunities to preserve variety.
                probs = np.exp((conservative[chosen]-conservative[chosen].max())/120)
                mix = dict(zip([options[k] for k in chosen], (.8*probs/probs.sum()).tolist()))
                mix[options[0]] = .2
            else:
                mix = {options[0]: 1.}
            model[f'{kind}-{where}'] = mix
    return model


def report(rows, models):
    out = {}
    for name, model in models.items():
        for kind, options in OPTIONS.items():
            results, differences, clusters = [], [], []
            for row in rows:
                if row['kind'] != kind:
                    continue
                mix = model[f"{kind}-{row['context']}"]
                arms = row['options']
                av = [sum(p*arms[o].get(k, 0) for o, p in mix.items()) for k in METRICS]
                results.append(av)
                differences.append(av[1]-arms[options[0]]['hp'])
                clusters.append(row['fight'])
            fights = np.unique(clusters)
            groups = [np.array(differences)[np.array(clusters)==f] for f in fights]
            draws = np.random.default_rng(34123).integers(len(groups), size=(5000,len(groups)))
            num = np.array([g.sum() for g in groups])[draws].sum(1)
            den = np.array([len(g) for g in groups])[draws].sum(1)
            out[f'{name}-{kind}'] = dict(n=len(results), means=dict(zip(METRICS,np.mean(results,0))),
                                         gain=float(np.mean(differences)), ci=np.percentile(num/den,[2.5,97.5]).tolist())
    return out


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--train', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--test', type=Path)
    a = p.parse_args()
    train = load_rows(a.train)
    models = {name:fit(train,long) for name,long in [('immediate',False),('sequence',True)]}
    result = dict(models=models)
    if a.test:
        result['test'] = report(load_rows(a.test), models)
    a.out.write_text(json.dumps(result, indent=2))
