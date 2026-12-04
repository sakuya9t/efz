"""Branch from recorded forward-jump proposals, fit the round 29 decision and evaluate on unseen players."""
import argparse
from collections import defaultdict, deque
import csv
import json
from pathlib import Path

import numpy as np

from approach29 import Defender, OPTIONS, eligible, features, response, select
from neutral_trials import env_for, IDLE, HERE, DELAY
from efz_env.export import NativeAgent

WARM = 48
HORIZON = 160


def manifest(args):
    archive = args.archive
    with (archive / 'players.csv').open() as f:
        who = {(r['id'], int(r['side'])): r['player'] for r in csv.DictReader(f)}
    with (archive / 'index.csv').open() as f:
        paths = {r['id']: str(archive.joinpath(*r['path'].split('\\'))) for r in csv.DictReader(f)}
    with (archive / 'datasets/ayu/matches.csv').open() as f:
        records = list(csv.DictReader(f))
    rng = np.random.default_rng(2901)
    rng.shuffle(records)
    result = []
    for char in ('mishio', 'nagamori'):
        groups = defaultdict(list)
        for r in records:
            side = int(r['side'])
            player = who.get((r['id'], 1-side))
            if player is not None and r['in_sync']=='1' and r['opponent']==char:
                groups[player].append(dict(id=r['id'], side=side, char=char, file=paths[r['id']],
                                           frames=int(r['frames']), winner=int(r['winner']), player=player))
        people = sorted(groups)
        rng.shuffle(people)
        if len(people) < 4:
            raise ValueError('Need multiple defender identities for both splits')
        for split, players in [('test', people[:max(2,len(people)//3)]),
                               ('train', people[max(2,len(people)//3):])]:
            for i in range(4):
                for player in players:
                    if i < len(groups[player]):
                        result.append(dict(groups[player][i], split=split))
    args.out.write_text(json.dumps(result, indent=2))


def recover(env, record):
    env.play(0, record['file'])
    env.reset()
    obs, inputs = [], []
    while True:
        obs.append(env.obs[0].copy())
        _, _, done, cut, info = env.step(IDLE)
        inputs.append(info['input'][0].copy())
        if done[0] or cut[0]:
            assert done[0] and info['winner'][0]==record['winner'] and info['frame'][0]==record['frames']
            break
    env.play(0, record['file'])
    env.reset()
    return np.stack(obs), np.stack(inputs)


def starts(obs, inputs, side, seed):
    x = inputs[:, side]
    candidates = [i for i in np.flatnonzero((x & 15)==9) if i >= WARM and i+1<len(x)
                  and obs[i-WARM,side,1]==obs[i,side,1] and not any(obs[i,side,[2,3]])
                  and eligible(obs[i-DELAY,side], x[i], x[i-DELAY:i])]
    np.random.default_rng(seed).shuffle(candidates)
    picks = []
    for i in candidates:
        if all(abs(i-j)>=HORIZON for j in picks):
            picks.append(int(i))
        if len(picks)==12:
            break
    return sorted(picks)


def outcome(env, mine, foe, state, side, warm_inputs, tape, proposed, seed, char, probability, option):
    env.load_state(0,state)
    mine.attach(env,0,side,seed=seed)
    foe.attach(env,0,1-side,seed=seed+1)
    opponent = Defender(char, probability, seed+2)
    for pair in warm_inputs:
        v, w = env.obs[0,side], env.obs[0,1-side]
        live = not (v[2] or v[3])
        mine.step(v,live)
        opponent.step(w,foe.step(w,live))
        mine.played(int(pair[side]))
        foe.played(int(pair[1-side]))
        env.step(pair[None,:])
    np.testing.assert_allclose(env.obs[0],tape[-1],atol=1e-6,rtol=0)
    recent = deque(tape[-DELAY-1:-1,side],maxlen=DELAY)
    hp = np.zeros(2)
    for i in range(2*HORIZON):
        v, w = env.obs[0,side], env.obs[0,1-side]
        if i>=HORIZON and not (v[30] or v[62]):
            break
        live = not (v[2] or v[3])
        x = mine.step(v,live)
        y = opponent.step(w,foe.step(w,live))
        x = response(option,i,recent[0], proposed if i==0 else x)
        recent.append(v.copy())
        mine.played(x)
        foe.played(y)
        pair = [x,y] if side==0 else [y,x]
        before = v[[40,8]].copy()
        _, _, done, cut, _ = env.step(np.array([pair],np.uint8))
        now = env.obs[0,side]
        hp += np.maximum(0,np.rint((before-now[[40,8]])*9999))
        if done[0] or cut[0] or now[1]!=tape[-1,side,1]:
            break
    return hp.astype(int).tolist()


def branch(args):
    record = next(r for r in json.loads(args.manifest.read_text()) if r['id']==args.id)
    side, char = record['side'], record['char']
    src, env = env_for(args.data), env_for(args.data)
    views, inputs = recover(src,record)
    mine = NativeAgent(args.agent)
    generation = 'exploiter14' if record['split']=='train' else ('exploiter18' if char=='mishio' else 'exploiter')
    foe = NativeAgent(HERE / char / generation / 'combos.efzagent')
    assert mine.delay==foe.delay==DELAY
    current = 0
    with args.out.open('x') as out:
        for t in starts(views,inputs,side,int(args.id)):
            while current<t-WARM:
                src.step(IDLE)
                current+=1
            state=src.save_state(0)
            for draw, probability in enumerate((.85,.15)):
                seed = 173*t+23*int(args.id)+draw*7649
                results = {opt: outcome(env,mine,foe,state,side,inputs[t-WARM:t],views[t-WARM:t+1],
                                        int(inputs[t,side]),seed,char,probability,opt) for opt in OPTIONS}
                row = dict(id=args.id, char=char, player=record['player'], split=record['split'], frame=t,
                           challenge=probability, x=features(views[t-DELAY,side]), options=results)
                print(json.dumps(row),file=out,flush=True)
    mine.close()
    foe.close()
    env.close()
    src.close()


def fit(args):
    by_char = defaultdict(list)
    for file in sorted(args.samples.glob('*.jsonl')):
        for line in file.read_text().splitlines():
            row = json.loads(line)
            if row['split']=='train':
                by_char[row['char']].append(row)
    model = {}
    for char in ('mishio','nagamori'):
        rows = by_char[char]
        x = np.array([r['x'] for r in rows])
        rewards = np.array([[r['options'][k][0]-r['options'][k][1] for k in OPTIONS] for r in rows])
        # The two responding opponents share a position. Give each position one vote.
        diffs = np.clip(rewards-rewards[:,:1],-3000,3000)
        penalty = np.diag([8.] + [24.]*(x.shape[1]-1))
        model[char] = np.linalg.solve(x.T@x/2 + penalty, x.T@diffs/2).T.tolist()
    args.out.write_text(json.dumps(model,indent=2))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    sub=p.add_subparsers(dest='cmd',required=True)
    for name in ('manifest','branch','fit'):
        s=sub.add_parser(name)
        s.add_argument('--out',type=Path,required=True)
        if name=='manifest':
            s.add_argument('--archive',type=Path,required=True)
        elif name=='branch':
            s.add_argument('--manifest',type=Path,required=True)
            s.add_argument('--id',required=True)
            s.add_argument('--agent',type=Path,required=True)
            s.add_argument('--data',type=Path,required=True)
        else:
            s.add_argument('--samples',type=Path,required=True)
    args=p.parse_args()
    {'manifest':manifest,'branch':branch,'fit':fit}[args.cmd](args)
