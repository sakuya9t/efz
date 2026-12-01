"""Fit post-block choices without access to the defender's future answer."""
import argparse
import json
from pathlib import Path

import numpy as np

from wake_follow35 import OPTIONS

SCRIPTED = ('guard','mash','jump','reversal')


def load(folders):
    return [json.loads(line) for folder in folders for path in sorted(folder.glob('*.jsonl'))
            for line in path.read_text().splitlines()]


def score(out):
    return out['hp'] + {'hit':450,'guard':250,'hurt':-300}.get(out['result'],0)


def fit(rows, answers):
    values=[]
    for r in rows:
        outcomes=[r['answers'][a] for a in answers if a in r['answers']]
        values.append([np.mean([score(v[o])-score(v['native']) for v in outcomes]) for o in OPTIONS])
    values=np.array(values)
    games=np.array([r['game'] for r in rows])
    policy, probe, stats={}, {}, {}
    for ctx,air in [('ground',False),('air',True)]:
        local=np.array([r['air']==air for r in rows])
        weights=local.astype(float)+16/len(rows)
        mean=np.average(values,weights=weights,axis=0)
        residual=(values-mean)*weights[:,None]
        sums=np.array([residual[games==g].sum(0) for g in np.unique(games)])
        se=np.sqrt((sums**2).sum(0))/weights.sum()
        idx=int(np.argmax((mean-se)[1:]))+1
        probe[ctx]=OPTIONS[idx]
        policy[ctx]=OPTIONS[idx] if mean[idx]-se[idx]>0 else 'native'
        stats[ctx]=dict(n=int(local.sum()),gain=mean.round(1).tolist(),se=se.round(1).tolist())
    return policy,probe,stats


def eval_answer(rows, label, policy):
    metric_names=['hp','converted','hit','guard','hurt','started_by_sight','fired']
    values=[]
    for row in rows:
        if label not in row['answers']:
            continue
        outcomes=row['answers'][label]
        opt=policy['air' if row['air'] else 'ground']
        def metrics(v):
            result=v['result']
            conv=result in ('hit','guard')
            return [v['hp'],conv,result=='hit',result=='guard',result=='hurt',
                    conv and v['start']<=11,v['fired']]
        values.append((row['game'], metrics(outcomes['native']),metrics(outcomes[opt])))
    if not values:
        return None
    games=np.array([g for g,_,_ in values])
    base=np.array([v for _,v,_ in values])
    candidate=np.array([v for _,_,v in values])
    diff=candidate-base
    groups=np.unique(games)
    draws=np.random.default_rng(35015).integers(len(groups),size=(5000,len(groups)))
    sums=np.array([diff[games==g].sum(0) for g in groups])
    counts=np.array([(games==g).sum() for g in groups])
    av=sums[draws].sum(1)/counts[draws].sum(1)[:,None]
    return dict(n=len(values),games=len(groups),base=dict(zip(metric_names,base.sum(0).tolist())),
                candidate=dict(zip(metric_names,candidate.sum(0).tolist())),
                hp_gain=round(float(diff[:,0].mean()),1),
                hp_ci=np.percentile(av[:,0],[2.5,97.5]).round(1).tolist(),
                conversion_pp_ci=np.percentile(av[:,1]*100,[2.5,97.5]).round(1).tolist())


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--train',nargs='+',required=True,type=Path)
    p.add_argument('--test',nargs='+',type=Path)
    p.add_argument('--out',required=True,type=Path)
    a=p.parse_args()
    train=load(a.train)
    if not train:
        p.error('No training positions')
    policies,training={},{}
    for name,profiles in [('mixed',SCRIPTED),('natural',('native',))]:
        policy,probe,stats=fit(train,profiles)
        policies[name]=policy
        policies[name+'_probe']=probe
        training[name]=stats
    # If all supported choices abstain, test the best active options as an exploratory arm.
    active='mixed' if any(o!='native' for o in policies['mixed'].values()) else 'mixed_probe'
    result=dict(policies=policies,active=active,training=training,train=len(train))
    if a.test:
        test=load(a.test)
        if set(r['game'] for r in train) & set(r['game'] for r in test):
            raise ValueError('Training and test games overlap')
        result['test']=len(test)
        result['results']={name:{a:eval_answer(test,a,policy) for a in ('native',)+SCRIPTED}
                           for name,policy in policies.items()}
    a.out.write_text(json.dumps(result,indent=2))
