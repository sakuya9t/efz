"""Teach profitable grounded attacks from community replays while anchoring the deployed actor."""
import argparse
import csv
import json
from collections import defaultdict
from pathlib import Path

import numpy as np
import torch
from stable_baselines3 import PPO

from approach29 import DELAY, GROUND_FREE
from efz_env.history import action_labels, history_features
from efz_env.export import export_agent, unpack_agent

OMITTED = {'ikumi','makoto','mayu','nayukib'}
SEED = 3131


def sample(dataset, omitted_only=False):
    rng = np.random.default_rng(SEED)
    by_char = defaultdict(list)
    with (dataset/'matches.csv').open() as f:
        for r in csv.DictReader(f):
            c = r['opponent'].lower()
            if r['in_sync']=='1' and (c in OMITTED)==omitted_only and r['ended']=='ko':
                by_char[c].append(r)
    xs, ys, anchors, ids = [], [], [], []
    for c,records in sorted(by_char.items()):
        rng.shuffle(records)
        for r in records[:24]:
            stem = f"{r['id']}-{r['side']}"
            with np.load(dataset/f'{stem}.npz') as z:
                v,controls=z['obs'].astype(np.float32),z['input']
            t=np.arange(32,len(v)-65)
            if not len(t):
                continue
            seen = t-DELAY
            same = (v[t-16,1]==v[t,1]) & (v[t,2]==0) & (v[t,3]==0)
            neutral = (same & (v[t,52]==0) & (v[t,30]==0) & (v[seen,39]==0) &
                       np.isin(v[seen,18],GROUND_FREE) & (np.abs(v[seen,4])*640<=200))
            labels = action_labels(controls)
            # A newly pressed attack from neutral, followed by Ayu's grounded move and first damage.
            candidates = t[neutral & (labels[t]>=9) & (v[t,39]==0) & np.isin(v[t,18],GROUND_FREE)]
            good=[]
            for j in candidates:
                if v[j+1,18]<200 or v[j+1,39] or v[j+1,1]!=v[j,1]:
                    continue
                horizon=v[j+1:j+65]
                hit=np.flatnonzero((horizon[:,8]!=v[j,8]) | (horizon[:,40]!=v[j,40]))
                if not len(hit):
                    continue
                first=hit[0]
                if (horizon[first,1]==v[j,1] and horizon[first,40]<v[j,40] and
                        horizon[first,8]>=v[j,8] and not np.any(horizon[:first+1,39])):
                    good.append(j)
            h=history_features(controls,16)
            def inputs(indices):
                return np.concatenate([v[indices-DELAY],h[indices]],axis=1)
            anchors.append(inputs(rng.choice(t[same],min(64,int(same.sum())),replace=False)))
            if good:
                picks=rng.choice(good,min(16,len(good)),replace=False)
                xs.append(inputs(picks))
                ys.extend(labels[picks])
            ids.append([stem,c,len(good)])
    return np.concatenate(xs),np.asarray(ys),np.concatenate(anchors),ids


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--agent',type=Path,required=True)
    p.add_argument('--dataset',type=Path,required=True)
    p.add_argument('--out',type=Path,required=True)
    p.add_argument('--conditional',action='store_true',help='Learn which attack to press while preserving attack timing')
    args=p.parse_args()
    args.out.mkdir(parents=True,exist_ok=False)
    x,y,anchors,ids=sample(args.dataset)
    (args.out/'sources.json').write_text(json.dumps(ids))
    torch.set_num_threads(1)
    torch.manual_seed(SEED)
    source=args.out/'source'
    unpack_agent(args.agent,source)
    model=PPO.load(source/'model.zip',device='cpu')
    policy=model.policy
    policy.set_training_mode(False)
    def latent(x):
        with torch.no_grad():
            return torch.cat([policy.mlp_extractor.forward_actor(policy.pi_features_extractor(t))
                              for t in torch.from_numpy(x).split(512)])
    feats,ref=latent(x),latent(anchors)
    head=policy.action_net
    with torch.no_grad():
        old=head(ref).log_softmax(1)
        attack_probability = head(feats).softmax(1)[:,9:].sum(1)
    labels=torch.from_numpy(y).long()
    opt=torch.optim.Adam(head.parameters(),lr=8e-5)
    def nll():
        return float(torch.nn.functional.cross_entropy(head(feats),labels).detach())
    before=nll()
    for _ in range(180):
        i=torch.randint(len(feats),(256,))
        j=torch.randint(len(ref),(512,))
        logits = head(feats[i])
        if args.conditional:
            loss=torch.nn.functional.cross_entropy(logits[:,9:],labels[i]-9)
            attack_logit=torch.logsumexp(logits[:,9:],1)-torch.logsumexp(logits[:,:9],1)
            loss=loss+6*torch.nn.functional.binary_cross_entropy_with_logits(attack_logit,attack_probability[i])
        else:
            loss=torch.nn.functional.cross_entropy(logits,labels[i])
        drift=torch.nn.functional.kl_div(head(ref[j]).log_softmax(1),old[j],log_target=True,reduction='batchmean')
        opt.zero_grad()
        (loss+6*drift).backward()
        opt.step()
    with torch.no_grad():
        kl=torch.nn.functional.kl_div(head(ref).log_softmax(1),old,log_target=True,reduction='batchmean').item()
    config=json.loads((source/'config.json').read_text())
    config['ground_replay_training']=dict(source=args.agent.name,seed=SEED,iterations=180,
                                         lr=8e-5,anchor_weight=6,conditional=args.conditional,
                                         omitted_characters=sorted(OMITTED))
    (args.out/'config.json').write_text(json.dumps(config,indent=2))
    model.save(args.out/'model.zip')
    version = 'round31c' if args.conditional else 'round31g'
    check=export_agent(args.out/'model.zip', args.out/f'ayu-{version}.efzagent', name='Ayu',
                       version=version,parts_from=args.agent)
    print(json.dumps(dict(replays=len(ids),characters=len(set(row[1] for row in ids)), examples=len(y),
                          anchors=len(anchors),nll_before=before,nll_after=nll(),anchor_kl=kl,export=check)))


if __name__=='__main__':
    main()
