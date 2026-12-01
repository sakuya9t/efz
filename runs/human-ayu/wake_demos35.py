"""Train the same actor on paired 11-frame windows before and after a wake-up block becomes visible."""
import argparse
import csv
import json
from collections import Counter, defaultdict
from pathlib import Path

import numpy as np
import torch
from stable_baselines3 import PPO

from efz_env.export import export_agent
from efz_env.history import action_labels, history_features
from sequence_demos34 import latent
from wake_follow35 import DELAY, Follow, RISING, WINDOW, block_frames

SEED=35071


def sample(archive, games):
    with (archive/'matches.csv').open() as f:
        rows=[r for r in csv.DictReader(f) if r['in_sync']=='1' and r['ended']=='ko']
    rng=np.random.default_rng(SEED)
    rng.shuffle(rows)
    pools=defaultdict(list)
    anchors=[]
    counts=Counter()
    ids=defaultdict(set)
    for row in rows[:games]:
        rid=row['id']
        split='test' if int(rid)%5==0 else 'train'
        with np.load(archive/f"{rid}-{row['side']}.npz") as z:
            v,x=z['obs'],z['input']
        starts=block_frames(v)
        h=history_features(x,16)
        y=action_labels(x)
        def feats(idx):
            return np.concatenate((v[idx-DELAY],h[idx]),axis=1).astype(np.float32)
        if split=='train':
            # Balance ordinary live states with wake-ups that did not get the early block.
            idx=np.flatnonzero((v[:,2]==0)&(v[:,3]==0))
            wake=np.flatnonzero((v[:-1,50]==RISING)&(v[1:,50]!=RISING))+1
            quiet=[b for b in wake if not any(0<=t-b<=4 for t in starts)]
            knock=np.array([int(b)+age for b in quiet for age in range(22)],int)
            for candidates in (idx,knock):
                candidates=candidates[(candidates>=40)&(candidates<len(v))]
                candidates=candidates[(v[candidates-24,1]==v[candidates,1])&(v[candidates,3]==0)]
                if len(candidates):
                    anchors.append(feats(rng.choice(candidates,min(24,len(candidates)),replace=False)))
        for b in starts:
            if b<40 or b+2*DELAY>=len(v) or v[b-24,1]!=v[b+2*DELAY,1] or v[b+2*DELAY,3]:
                continue
            f=Follow()
            for j in range(b,min(b+WINDOW,len(v)-1)):
                f.step(v[j],v[j+1])
                if f.result:
                    break
            if f.result not in ('hit','guard'):
                continue
            ids[split].add(rid)
            counts[split]+=1
            counts[split+'_started_by_sight']+=int(f.start<=DELAY)
            for arm,offset in [('buffer',0),('confirm',DELAY)]:
                idx=np.arange(b+offset,b+offset+DELAY)
                pools[split,arm].append((feats(idx),y[idx]))
    return ({k:tuple(np.concatenate(l) for l in zip(*p)) for k,p in pools.items()},
            np.concatenate(anchors),dict(counts),{s:sorted(v) for s,v in ids.items()})


def train(args):
    torch.set_num_threads(2)
    pools,anchors,counts,ids=sample(args.archive,args.games)
    report=dict(episodes=counts,games={k:len(v) for k,v in ids.items()},arms={})
    if set(ids['test'])&set(ids['train']):
        raise ValueError('Replay ID leakage')
    for arm in ('buffer','confirm'):
        torch.manual_seed(SEED)
        model=PPO.load(args.start/'model.zip',device='cpu')
        policy=model.policy
        policy.set_training_mode(False)
        head=policy.action_net
        ref=latent(policy,anchors)
        obs,y=pools['train',arm]
        x,y=latent(policy,obs),torch.from_numpy(y).long()
        val={}
        for win in ('buffer','confirm'):
            obs,targets=pools['test',win]
            val[win]=(latent(policy,obs),torch.from_numpy(targets).long())
        def validation():
            return {win:round(torch.nn.functional.cross_entropy(head(z),t).item(),5)
                    for win,(z,t) in val.items()}
        with torch.no_grad():
            old=head(ref).log_softmax(1)
            before=validation()
        opt=torch.optim.Adam(head.parameters(),lr=8e-5)
        for _ in range(160):
            i=torch.randint(len(x),(256,))
            j=torch.randint(len(ref),(512,))
            ce=torch.nn.functional.cross_entropy(head(x[i]),y[i])
            drift=torch.nn.functional.kl_div(head(ref[j]).log_softmax(1),old[j],
                                            log_target=True,reduction='batchmean')
            opt.zero_grad()
            (ce+8*drift).backward()
            opt.step()
        with torch.no_grad():
            report['arms'][arm]=dict(before=before,after=validation(),
                                     anchor_kl=torch.nn.functional.kl_div(head(ref).log_softmax(1),old,
                                     log_target=True,reduction='batchmean').item())
        out=args.out/arm
        out.mkdir()
        config=json.loads((args.start/'config.json').read_text())
        config['wake_follow_training']=dict(window=arm,seed=SEED,updates=160,start=args.agent.name)
        (out/'config.json').write_text(json.dumps(config,indent=2))
        model.save(out/'model.zip')
        export_agent(out/'model.zip',out/'pilot.efzagent',name='Ayu',version='round35-'+arm,
                     parts_from=args.agent)
    (args.out/'metrics.json').write_text(json.dumps(report,indent=2))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for k in ('archive','start','agent','out'):
        p.add_argument('--'+k,required=True,type=Path)
    p.add_argument('--games',type=int,default=1100)
    args=p.parse_args()
    args.out.mkdir(exist_ok=False)
    train(args)
