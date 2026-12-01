"""Fork an ordinary block on wake-up and vary both Ayu's follow-up and the defender's answer."""
import argparse
from collections import deque
from concurrent.futures import ProcessPoolExecutor
import json
from pathlib import Path

import numpy as np

from advantages import invincible_moves
from efz_env.actions import A, BACK, DOWN, UP, encode
from efz_env.export import NativeAgent
from human_approach29 import world
from sequence34 import WARM, opponent_path
from wake_block35 import sim_world
from wake_follow35 import DELAY, Follow, GUARDS, Library, OPTIONS, block_frames, hurt

HORIZON = 144
ANSWERS = ('native','guard','mash','jump','reversal')


def available_moves(moves, v):
    for dirs, button, _, needs, pattern, _ in moves:
        if (needs=='bar' and v[9]<1/3) or (needs=='rf' and max(v[10],v[11])<.5):
            continue
        return [encode(d) for d in dirs[:-1]]+[encode(dirs[-1],button)],pattern
    return None


class Answer:
    """One preselected defensive response followed by the native defender."""
    def __init__(self, kind, lead, crouch, reversal):
        self.kind, self.lead, self.reversal = kind, lead, reversal
        self.guard = BACK | (DOWN if crouch else 0)
        self.fired = False

    def step(self, age, v, native):
        if self.kind=='native' or self.fired or age>=min(70,self.lead+25):
            return native
        if self.kind=='guard':
            return self.guard
        if self.kind=='jump':
            if v[39]:
                self.fired = True
                return native
            return UP|BACK if age >= self.lead-3 else self.guard
        if self.kind=='mash':
            if int(v[18])==0xcc:
                self.fired = True
                return native
            return DOWN|(A if age%2==0 else 0) if age>=self.lead-5 else self.guard
        motion, pattern = self.reversal
        if int(v[18])==pattern:
            self.fired = True
            return native
        # Repeat the whole motion if extending blockstun ate the first reversal attempt.
        start = max(0,self.lead-len(motion))
        if age<start:
            return self.guard
        slot = (age-start)%(len(motion)+3)
        return motion[slot] if slot<len(motion) else self.guard


def release_time(env, state, controls, b, expected):
    env.load_state(0,state)
    for pair in controls[b-WARM:b]:
        env.step(pair[None])
    np.testing.assert_allclose(env.obs[0],expected,atol=1e-6,rtol=0)
    guard = np.array([[DOWN|BACK,DOWN|BACK]],np.uint8)
    for age in range(64):
        if int(env.obs[0,1,18]) not in GUARDS:
            return age
        _,_,done,cut,_ = env.step(guard)
        if done[0] or cut[0]:
            break
    return 64


def run_branch(env, state, agents, views, inputs, b, answer, seq, seed):
    env.load_state(0,state)
    for side,agent in enumerate(agents):
        agent.attach(env,0,side,seed=seed+side)
    agents[0].plan_budget(7700,settle=True,own=27)
    for i in range(b-WARM,b):
        for side,agent in enumerate(agents):
            v=env.obs[0,side]
            agent.step(v,not(v[2] or v[3]))
            agent.played(int(inputs[i,side]))
        env.step(inputs[i:i+1])
    np.testing.assert_allclose(env.obs[0],views[b],rtol=0,atol=1e-6)
    follow = Follow()
    hist = deque(views[b-DELAY-1:b,0],maxlen=DELAY+2)
    pair = np.zeros((1,2),np.uint8)
    aborted = False
    hp = 0
    for age in range(HORIZON):
        v = env.obs[0,0].copy()
        hist.append(v)
        x = agents[0].step(v,True)
        y = agents[1].step(env.obs[0,1],True)
        if age<DELAY:
            x = int(inputs[b+age,0])
        elif age-DELAY<len(seq):
            # Abort on the first newly visible hit, including Ayu being interrupted.
            aborted |= hurt(hist[0],hist[1]) or hist[1][30]>hist[0][30]
            if not aborted:
                x = seq[age-DELAY]
        y = answer.step(age,env.obs[0,1],y)
        agents[0].played(x)
        agents[1].played(y)
        pair[0]=x,y
        _,reward,done,cut,_=env.step(pair)
        hp += round(float(reward[0,0])*9999)
        w=env.obs[0,0]
        follow.step(v,w)
        if done[0] or cut[0] or w[1]!=v[1] or w[3]:
            break
    return dict(hp=hp, result=follow.result or 'none', start=follow.start,
                age=follow.age, fired=answer.fired)


def run_file(job):
    args, path = job
    with np.load(path) as z:
        views, inputs = z['obs'],z['controls']
        header = json.loads(str(z['header'])) if 'header' in z else None
    if header is not None:
        char = header['char']
        make = lambda: sim_world(args.data,char,header['seed'])
    else:
        game = path.stem.split('-')[-1]
        with (args.session/f'fight-{game}.jsonl').open() as f:
            header=json.loads(f.readline())
        if header['players'][0]['name'].lower()!='ayu' or header['mode_name']!='vs human':
            return
        char=header['players'][1]['name'].lower()
        make = lambda: world(args.data,header)
    points = [b for b in block_frames(views[:,0]) if b>=WARM and b+DELAY<len(views)
              and views[b-WARM,0,1]==views[b,0,1]]
    lib=Library(args.library)
    source,branch=make(),make()
    agents=[NativeAgent(args.agent),NativeAgent(opponent_path(char,args.generation))]
    moves=invincible_moves(char)
    current=0
    try:
        with (args.out/(path.stem+'.jsonl')).open('x') as out:
            for b in points:
                while current<b-WARM:
                    source.step(inputs[current:current+1])
                    current+=1
                state=source.save_state(0)
                lead=release_time(branch,state,inputs,b,views[b])
                rev=available_moves(moves,views[b,1])
                seen, recent = views[b,0],inputs[b:b+DELAY,0]
                choices={o:lib.sequence(o,seen,recent) for o in OPTIONS}
                answers={}
                for kind in ANSWERS:
                    if kind=='reversal' and rev is None:
                        continue
                    values={}
                    for opt,seq in choices.items():
                        persona=Answer(kind,lead,bool(inputs[b-1,1]&DOWN),rev)
                        values[opt]=run_branch(branch,state,agents,views,inputs,b,persona,seq,int(b)*37)
                    answers[kind]=values
                f=Follow()
                for t in range(b,min(b+64,len(views)-1)):
                    f.step(views[t,0],views[t+1,0])
                    if f.result:
                        break
                row=dict(game=path.stem,char=char,b=b,air=bool(seen[39]),px=float(abs(seen[4])*640),
                         lead=lead,original=f.result,original_start=f.start,original_age=f.age,
                         answers=answers)
                print(json.dumps(row),file=out,flush=True)
    finally:
        for agent in agents:
            agent.close()
        branch.close()
        source.close()


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for k in ('records','data','agent','library','out'):
        p.add_argument('--'+k,type=Path,required=True)
    p.add_argument('--session',type=Path)
    p.add_argument('--generation',required=True)
    p.add_argument('--workers',type=int,default=4)
    args=p.parse_args()
    files=sorted(args.records.glob('*.npz'))
    if not files:
        p.error('No recorded games')
    args.out.mkdir(exist_ok=False)
    with ProcessPoolExecutor(args.workers) as pool:
        list(pool.map(run_file,[(args,f) for f in files]))
