"""Measure the best native continuation available at recorded Ayu hits on identical game copies."""
import argparse
import json
from pathlib import Path

import numpy as np

from approach29 import DELAY
from human_approach29 import world
from efz_env.export import NativeAgent
from efz_env.history import action_labels, history_features


def compare(args):
    with args.fight.open() as f:
        h=json.loads(f.readline())
    with np.load(args.recordings/f"{h['session']}-{h['fight']:03}.npz") as z:
        v,x=z['obs'][:,0],z['controls']
    hits=np.rint(v[:,30].astype(float)*30).astype(int)
    starters=[]
    last_move=-1
    for t in range(1,len(v)-DELAY-1):
        if hits[t]==0:
            last_move=-1
        if hits[t]<=hits[t-1] or v[t,18]==last_move:
            continue
        last_move=int(v[t,18])
        if t>=16 and v[t+DELAY,1]==v[t,1] and not (v[t,2] or v[t,3]):
            starters.append(t)
    rng=np.random.default_rng(4200+h['fight'])
    times=sorted(rng.choice(starters,min(len(starters),args.samples),replace=False))
    labels=action_labels(x[:,0])
    histories=history_features(x[:,0],16)
    env=world(args.data,h)
    agents=[NativeAgent(p) for p in args.agents]
    if args.budget:
        for agent in agents:
            agent.plan_budget(args.budget, settle=True, own=27)
    now=0
    with args.out.open('x') as dest:
        for t in times:
            while now<t:
                env.step(x[now:now+1])
                now+=1
            np.testing.assert_allclose(env.obs[0,0],v[t],atol=1e-6,rtol=0)
            results=[]
            for agent in agents:
                r=agent.plan(env,0,0,int(v[t,18]),labels[t:t+DELAY],histories[t+DELAY],x[t+DELAY-1,0],seed=int(t))
                chosen = -1 if r['chosen'] is None else r['chosen']
                damage = r['dealt'][chosen] if len(r['dealt']) else 0
                results.append(dict(dealt=float(damage),options=len(r['tried']),frames=r['frames'],
                                    outcome=r['outcome'],ms=r['ms']))
            print(json.dumps(dict(frame=int(t),first=bool(hits[t-1]==0),char=h['players'][1]['name'],
                                  starter=int(v[t,18]),options=results)),file=dest)
    for a in agents:a.close()
    env.close()


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for k in ('data','fight','recordings','out'):
        p.add_argument('--'+k,type=Path,required=True)
    p.add_argument('--agents',type=Path,nargs='+',required=True)
    p.add_argument('--budget', type=int, default=0, help='Weighted frame limit per plan, 7700 on the tester machine')
    p.add_argument('--samples',type=int,default=16)
    compare(p.parse_args())
