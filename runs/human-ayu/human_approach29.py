"""Compare native policies or forward-jump responses against recorded human inputs."""
import argparse
from collections import deque
import json
from pathlib import Path

import numpy as np

from approach29 import DELAY, eligible, response, select
from train_approach29 import WARM
from efz_env import EfzVecEnv
from efz_env.export import NativeAgent
from from_record import seed_for


def world(data, header):
    env = EfzVecEnv(data, 1, num_threads=1, skip_noninteractive=False, rounds_to_win=header['rounds_to_win'],
                    reward_match=0, autoreset='disabled')
    env.set_matches(chars=tuple(p['name'] for p in header['players']), stage=header['stage'],
                    palettes=tuple(p['palette'] for p in header['players']))
    env.seed(0,seed_for(header['rng']))
    env.reset()
    for side in (0,1):
        env.set_gauges(0,side,rf=0)
    return env


def exchange_starts(views):
    """Sample across one game's timeline, including positions under pressure."""
    candidates = [t for t in range(WARM, len(views)) if not any(views[t,0,[2,3,30,62]])
                  and views[t-WARM,0,1] == views[t,0,1] and views[t,0,8] > 0 and views[t,0,40] > 0]
    return [int(group[len(group)//2]) for group in np.array_split(candidates,8) if len(group)]


def first_hit_starts(views):
    """Up to eight new Ayu combos spread over a fight, before the hit is visible to her."""
    hits = views[:, 0, 30]
    frames = np.flatnonzero((hits[1:] > 0) & (hits[:-1] == 0)) + 1
    frames = [t for t in frames if t >= WARM and views[t-WARM, 0, 1] == views[t, 0, 1]
              and not any(views[t, 0, [2, 3]])]
    return [int(group[len(group)//2]) for group in np.array_split(frames, 8) if len(group)]


def compare(args):
    with args.fight.open() as f:
        header = json.loads(f.readline())
    opponent = header['players'][1]['name'].lower()
    if header['players'][0]['name'] != 'ayu':
        raise ValueError('Expected a P1 Ayu fight')
    if not (args.exchanges or args.first_hits) and opponent not in ('mishio','nagamori'):
        raise ValueError('Expected Mishio or Nagamori for the takeoff drill')
    with np.load(args.recordings / f"{header['session']}-{header['fight']:03}.npz") as data:
        views, inputs, final = data['obs'], data['controls'], data['final_obs']
    models = [NativeAgent(p) for p in (args.agents or [])]
    choice_model = json.loads(args.model.read_text()) if args.model else None
    env, branch = world(args.data,header), world(args.data,header)
    current = 0
    if args.first_hits:
        points = first_hit_starts(views)
    elif args.exchanges:
        points = exchange_starts(views)
    else:
        points = [t for t in np.flatnonzero((inputs[:,0] & 15)==9) if t >= WARM
                  and not any(views[t,0,[2,3]]) and views[t-WARM,0,1] == views[t,0,1]
                  and eligible(views[t-DELAY,0], inputs[t,0], inputs[t-DELAY:t,0])]
    with args.out.open('x') as out:
        for t in points:
            while current<t-WARM:
                env.step(inputs[current:current+1])
                current += 1
            state = env.save_state(0)
            options = [('jump', None), (select(choice_model,opponent,views[t-DELAY,0]), None)] if choice_model else [
                (path.stem, agent) for path,agent in zip(args.agents,models)]
            for draw in range(1 if choice_model else args.draws):
                values = []
                for index, (option, agent) in enumerate(options):
                    branch.load_state(0,state)
                    if agent:
                        agent.attach(branch,0,0,seed=int(t)*41+draw*1033)
                    for j in range(t-WARM,t):
                        if agent:
                            v = branch.obs[0,0]
                            agent.step(v,not(v[2] or v[3]))
                            agent.played(int(inputs[j,0]))
                        branch.step(inputs[j:j+1])
                    np.testing.assert_allclose(branch.obs[0],views[t],atol=1e-6,rtol=0)
                    recent = deque(views[t-DELAY:t,0], maxlen=DELAY)
                    hp = 0
                    for j in range(t,min(t+(120 if choice_model else 160),len(views))):
                        pair = inputs[j:j+1].copy()
                        v = branch.obs[0,0]
                        if agent:
                            pair[0,0] = agent.step(v,not(v[2] or v[3]))
                        elif j<t+15:
                            pair[0,0] = response(option,j-t,recent[0],int(pair[0,0]))
                        recent.append(v.copy())
                        _, reward, done, cut, _ = branch.step(pair)
                        if choice_model and index==0:
                            expected = views[j+1] if j+1<len(views) else final
                            np.testing.assert_allclose(branch.obs[0],expected,atol=1e-6,rtol=0)
                        hp += round(float(reward[0,0])*9999)
                        if done[0] or cut[0] or branch.obs[0,0,1]!=views[t,0,1]:
                            break
                    values.append(hp)
                print(json.dumps([int(t),draw,values]),file=out)
    for agent in models:
        agent.close()
    env.close()
    branch.close()


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for key in ('data','fight','recordings','out'):
        p.add_argument('--'+key,type=Path,required=True)
    group=p.add_mutually_exclusive_group(required=True)
    group.add_argument('--agents',type=Path,nargs=2)
    group.add_argument('--model',type=Path)
    p.add_argument('--draws',type=int,default=4)
    positions = p.add_mutually_exclusive_group()
    positions.add_argument('--first-hits', action='store_true', help='Compare the next 160 frames after recorded combo starts')
    positions.add_argument('--exchanges',action='store_true',help='Compare two agents at eight positions across the whole fight')
    args=p.parse_args()
    if args.draws<1:
        p.error('--draws must be positive')
    if (args.first_hits or args.exchanges) and not args.agents:
        p.error('Comparing positions requires two native agents')
    compare(args)
