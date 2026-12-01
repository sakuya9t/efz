"""Collect natural blocked wake-ups and identify the delayed cue shared by drill and match play."""
import argparse
from concurrent.futures import ProcessPoolExecutor
import json
from pathlib import Path

import numpy as np

from efz_env.export import NativeAgent
from initiative33 import RISING
from neutral_trials import env_for
from sequence34 import opponent_path
from tactics import GUARDS, RG, THROWN


def contact(v, w):
    if int(w[50]) not in GUARDS:
        return False
    # Stance can change inside an existing guard without a new impact.
    return (int(v[50]) not in GUARDS or w[44] > v[44] or w[55] > v[55]
            or w[51] < v[51] or (int(w[50]) in RG and int(v[50]) not in RG))


def hurt(v, w):
    return w[8] < v[8] or int(w[18]) in THROWN or 0x32 <= w[18] < 0x60


class WakeBlock:
    """Only the first ordinary guard at wake-up +0..4 before either side takes a hit."""
    def __init__(self):
        self.age = 99

    def step(self, v, w):
        if v[2] or v[3] or w[2] or w[3] or v[1] != w[1]:
            self.age = 99
            return False
        self.age = 0 if int(v[50]) == RISING and w[50] != RISING else self.age+1
        if self.age > 4:
            return False
        guarded = contact(v,w)
        damaged = w[40] < v[40] or int(w[50]) in THROWN
        eligible = guarded and int(w[50]) not in RG and not hurt(v,w)
        if guarded or damaged or hurt(v,w):
            self.age = 99
        return eligible


def sim_world(data, char, seed):
    env = env_for(data)
    env.set_matches(chars=('ayu', char))
    env.seed(0, seed)
    env.reset()
    return env


def record(job):
    args, char, seed = job
    env = sim_world(args.data, char, seed)
    players = [NativeAgent(args.agent),NativeAgent(opponent_path(char,args.generation))]
    try:
        for side, player in enumerate(players):
            player.attach(env,0,side,seed=seed+side)
        players[0].plan_budget(7700,settle=True,own=27)
        views, inputs = [], []
        for _ in range(60000):
            v = env.obs[0].copy()
            views.append(v)
            pair = np.array([[p.step(v[i],not(v[i,2] or v[i,3])) for i,p in enumerate(players)]],np.uint8)
            for i,p in enumerate(players):
                p.played(int(pair[0,i]))
            inputs.append(pair[0])
            _,_,done,cut,_ = env.step(pair)
            if cut[0]:
                raise ValueError('Truncated match')
            if done[0]:
                break
        else:
            raise ValueError('Match never ended')
        np.savez_compressed(args.out/f'{char}-{seed}.npz', obs=np.stack(views),controls=np.stack(inputs),
                            header=json.dumps(dict(char=char,seed=seed,generation=args.generation)))
    finally:
        for p in players:
            p.close()
        env.close()


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for k in ('data','agent','out'):
        p.add_argument('--'+k,required=True,type=Path)
    p.add_argument('--generation',required=True)
    p.add_argument('--chars',nargs='+',default=['mishio','nagamori','kano','sayuri'])
    p.add_argument('--seed',type=int,required=True)
    p.add_argument('--seeds',type=int,default=6)
    p.add_argument('--workers',type=int,default=6)
    a=p.parse_args()
    a.out.mkdir(exist_ok=False)
    with ProcessPoolExecutor(a.workers) as pool:
        list(pool.map(record, [(a,c,s) for s in range(a.seed,a.seed+a.seeds) for c in a.chars]))
