"""Train matched round 32 actors on human openings, filtering one arm by eventual conversion."""
import argparse
from collections import defaultdict
import csv
import json
from pathlib import Path

import numpy as np
import torch
from stable_baselines3 import PPO

from efz_env.export import export_agent
from efz_env.history import action_labels, history_features
from initiative33 import DELAY, RISING
from tactics import DOWN, GUARDS, RG

SEED = 34345


def episodes(v):
    """Guarded and damaging openers after a neutral gap. Index conversions within the same round."""
    act = v[:, 50].astype(int)
    guard = np.isin(act, GUARDS)
    normal_guard = guard & ~np.isin(act, RG)
    prior = np.r_[act[0],act[:-1]]
    contact = normal_guard & ((act!=prior) | (v[:,51] < np.r_[v[0,51],v[:-1,51]]))
    hurt = np.r_[False,np.diff(v[:,8])<0]
    hit = ~guard & np.r_[False,np.diff(v[:,40])<0]
    engaged = (guard | np.isin(v[:,18],GUARDS+DOWN) | np.isin(act,DOWN) |
               (v[:,20]>0) | (v[:,52]>0) | (v[:,2]>0) | (v[:,3]>0))
    recent = np.r_[0,np.cumsum(engaged)]
    live = (v[:,2]==0) & (v[:,3]==0)
    moves = (v[:,18]>=200) & ((v[:,18]!=np.r_[v[0,18],v[:-1,18]]) |
                              (v[:,19]<np.r_[v[0,19],v[:-1,19]]))
    result = defaultdict(list)
    for b in np.flatnonzero((contact | hit) & live):
        if b<64 or recent[b]!=recent[b-32] or v[b-52,1]!=v[b,1] or hurt[b]:
            continue
        kind = 'guard' if guard[b] else 'combo'
        limit = min(len(v), b+(97 if kind=='guard' else 385))
        stop = np.flatnonzero(~live[b:limit] | (v[b:limit,1]!=v[b,1]))
        e = b+int(stop[0]) if len(stop) else limit
        if e-b < 32:
            continue
        ok = False
        if kind=='guard':
            move = np.flatnonzero(moves[b+1:e])
            anchor = min(b+32,e-1)
            if len(move):
                start = b+1+int(move[0])
                nxt = np.flatnonzero((contact|hit)[start:e])
                if len(nxt):
                    anchor = start+int(nxt[0])
                    ok = not hurt[b:anchor+1].any()
        else:
            # End at the first wake-up directly following the opening combo. An air tech,
            # Ayu getting hit, or a second fresh combo ends that opportunity.
            ages = np.arange(b+1,e)
            new_combo = (v[ages,30]>0)&(v[ages-1,30]==0)&(ages>b+2)
            lost = np.flatnonzero(hurt[ages] | np.isin(act[ages],(0x9d,0x9e)) | new_combo)
            stop_at = ages[lost[0]] if len(lost) else e
            rises = np.flatnonzero((prior[b+1:stop_at]==RISING)&(act[b+1:stop_at]!=RISING))
            ends = np.flatnonzero((v[ages,30]==0)&(v[ages-1,30]>0))
            anchor = int(ages[ends[0]]) if len(ends) else min(b+64,e-1)
            if len(rises):
                anchor = b+1+int(rises[0])
                nxt = np.flatnonzero((contact|hit)[anchor:min(e,anchor+17)])
                ok = (abs(v[anchor,4])*640<=100 and len(nxt)>0 and
                      not hurt[anchor:anchor+int(nxt[0])+1].any())
        result[kind].append((int(b),int(anchor),bool(ok)))
    return result


def archive_rows(folder):
    with (folder/'matches.csv').open() as f:
        rows = [r for r in csv.DictReader(f) if r['in_sync']=='1' and r['ended']=='ko']
    rng = np.random.default_rng(SEED)
    rng.shuffle(rows)
    return rows[:400]


def collect(folder):
    rng = np.random.default_rng(SEED)
    examples = defaultdict(list)
    meta = []
    anchors = []
    for r in archive_rows(folder):
        stem = f"{r['id']}-{r['side']}"
        split = 'val' if int(r['id'])%5==0 else 'train'
        with np.load(folder/f'{stem}.npz') as z:
            v, control = z['obs'], z['input']
        episodes_by_kind = episodes(v)
        history = history_features(control,16)
        labels = action_labels(control)
        def features(idx):
            return np.concatenate([v[idx-DELAY],history[idx]],1).astype(np.float32)
        idx = np.flatnonzero((v[:,2]==0)&(v[:,3]==0))
        idx = idx[(idx>52) & (v[np.maximum(0,idx-40),1]==v[idx,1])]
        if len(idx) and split=='train':
            anchors.append(features(rng.choice(idx,min(96,len(idx)),replace=False)))
        for kind, eps in episodes_by_kind.items():
            pos = [e for e in eps if e[-1]]
            n = min(8,len(pos))
            if not n:
                continue
            # Exactly the same frame count and opener/ender balance for both arms.
            # Within each pair use identical relative sample offsets.
            plain, positive = [rng.choice(len(g),n,replace=False) for g in (eps,pos)]
            for i,j in zip(plain,positive):
                lead = rng.choice(np.arange(-40,1),12,replace=False)
                tail = rng.choice(np.arange(-24,1),12,replace=False)
                for arm,(begin,end,_) in [('immediate',eps[i]),('sequence',pos[j])]:
                    idx = np.r_[begin+lead,end+tail]
                    examples[split,arm].append((features(idx),labels[idx]))
            meta.append(dict(stem=stem,split=split,kind=kind,opportunities=len(eps),
                             converted=len(pos),used=n))
    pools={k:(np.concatenate([x for x,y in g]),np.concatenate([y for x,y in g]))
           for k,g in examples.items()}
    return pools,np.concatenate(anchors),meta


def latent(policy, x):
    with torch.no_grad():
        return torch.cat([policy.mlp_extractor.forward_actor(policy.pi_features_extractor(batch))
                          for batch in torch.from_numpy(x).split(512)])


def train(args):
    torch.set_num_threads(2)
    pools, anchors, meta = collect(args.archive)
    (args.out/'episodes.json').write_text(json.dumps(meta))
    stats = {}
    for arm in ('immediate','sequence'):
        torch.manual_seed(SEED)
        out = args.out/arm
        out.mkdir()
        model = PPO.load(args.start/'model.zip',device='cpu')
        policy = model.policy
        policy.set_training_mode(False)
        head = policy.action_net
        x,y = pools['train',arm]
        feats = latent(policy,x)
        y = torch.from_numpy(y).long()
        ref = latent(policy,anchors)
        # Validation on the same successful human sequences for both actors.
        xv,yv = pools['val','sequence']
        valid = latent(policy,xv)
        yv = torch.from_numpy(yv).long()
        with torch.no_grad():
            old = head(ref).log_softmax(1)
            before = torch.nn.functional.cross_entropy(head(valid),yv).item()
        opt = torch.optim.Adam(head.parameters(),lr=8e-5)
        for _ in range(220):
            i = torch.randint(len(feats),(512,))
            j = torch.randint(len(ref),(512,))
            loss = torch.nn.functional.cross_entropy(head(feats[i]),y[i])
            drift = torch.nn.functional.kl_div(head(ref[j]).log_softmax(1),old[j],log_target=True,reduction='batchmean')
            opt.zero_grad()
            (loss+6*drift).backward()
            opt.step()
        with torch.no_grad():
            stats[arm]=dict(training=len(feats),validation=len(valid),before=before,
                            after=torch.nn.functional.cross_entropy(head(valid),yv).item(),
                            anchor_kl=torch.nn.functional.kl_div(head(ref).log_softmax(1),old,log_target=True,reduction='batchmean').item())
        config=json.loads((args.start/'config.json').read_text())
        config['sequence_demos']=dict(arm=arm,seed=SEED,steps=220)
        (out/'config.json').write_text(json.dumps(config,indent=2))
        model.save(out/'model.zip')
        export_agent(out/'model.zip',out/'pilot.efzagent',name='Ayu',version='round34-'+arm,parts_from=args.agent)
    (args.out/'metrics.json').write_text(json.dumps(stats,indent=2))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for k in ('archive','start','agent','out'):
        p.add_argument('--'+k,type=Path,required=True)
    a=p.parse_args()
    a.out.mkdir(exist_ok=False)
    train(a)
