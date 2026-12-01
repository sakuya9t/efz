"""Retrieve human follow-ups to wake-up blocks using the delayed contact and Ayu's known inputs."""
import argparse
import csv
import json
from collections import Counter
from pathlib import Path

import numpy as np

from efz_env.actions import A, B, BACK, C, DOWN
from initiative33 import DELAY, RISING
from tactics import GUARDS, RG, THROWN
from wake_block35 import WakeBlock, contact, hurt

WINDOW = 64
OPTIONS = ('native','human_hit','human_guard','cancel','bait')


def block_frames(views):
    act = views[:,50]
    rises = np.flatnonzero((act[:-1]==RISING) & (act[1:]!=RISING))+1
    points = []
    for b in rises:
        tracker = WakeBlock()
        for j in range(b,min(b+5,len(views))):
            if tracker.step(views[j-1],views[j]):
                points.append(j)
                break
    return points


class Follow:
    def __init__(self):
        self.age = 0
        self.start = -1
        self.result = None

    def step(self, v, w):
        if self.result is not None:
            return
        self.age += 1
        if w[18]>=200 and (w[18]!=v[18] or w[19]<v[19]):
            self.start = self.age
        guard = int(w[50]) in GUARDS
        hit = (w[40]<v[40] and not guard) or (int(w[50]) in THROWN and v[50] not in THROWN)
        if hurt(v,w):
            self.result = 'hurt'
        elif hit:
            self.result = 'hit' if self.start >= 0 else 'same_hit'
        elif contact(v,w) and int(w[50]) in RG:
            self.result = 'recoil'
        elif self.start >= 0 and contact(v,w):
            self.result = 'guard'
        elif self.age>=WINDOW or w[1]!=v[1] or w[2] or w[3]:
            self.result = 'none'


def features(v, recent):
    """All move and position features are from the contact frame, 11 frames old."""
    recent = np.asarray(recent, dtype=np.uint8)
    prev = np.r_[recent[0],recent[:-1]]
    return [int(v[18]),int(bool(v[39])),abs(float(v[4]))*640,
            min(60,int(v[19])),float(v[14])*480,int(abs(v[45])>.78),
            int(np.count_nonzero((recent & ~prev) & 0xf0)),int(recent[-1])]


def build(args):
    with (args.archive/'matches.csv').open() as f:
        rows = [r for r in csv.DictReader(f) if r['in_sync']=='1' and r['ended']=='ko']
    rng = np.random.default_rng(3501)
    rng.shuffle(rows)
    bank = {'hit':[], 'guard':[]}
    counts = Counter()
    for row in rows[:args.games]:
        p = args.archive/f"{row['id']}-{row['side']}.npz"
        with np.load(p) as z:
            v, x = z['obs'],z['input']
        for b in block_frames(v):
            counts['blocks'] += 1
            f = Follow()
            for j in range(b,min(b+WINDOW,len(v)-1)):
                f.step(v[j],v[j+1])
                if f.result:
                    break
            if f.result not in bank:
                continue
            counts['converted'] += 1
            counts['move_by_decision'] += int(f.start<=DELAY)
            if f.start<=DELAY or b+DELAY>=len(x):
                continue
            t = b+DELAY
            seq = x[t:min(t+24,b+f.age)]
            if not len(seq) or not np.any((seq & ~x[t-1:t-1+len(seq)]) & 0xf0):
                continue
            bank[f.result].append([features(v[b],x[b:t]),seq.tolist()])
    if not all(bank.values()):
        raise ValueError('Missing hit or guard examples in source replays')
    args.out.write_text(json.dumps(dict(bank=bank,counts=counts,games=min(len(rows),args.games))))


class Library:
    def __init__(self, path):
        bank = json.loads(path.read_text())['bank']
        self.examples = {k:(np.array([f for f,_ in entries]), [s for _,s in entries])
                         for k,entries in bank.items()}

    def sequence(self, opt, seen, recent):
        if opt == 'native':
            return []
        if opt == 'bait':
            return [DOWN|BACK]*12
        if opt == 'cancel':
            # A single button edge for a ground link or normal cancel.
            px = abs(seen[4])*640
            if int(seen[18]) == 0xc9:
                direction, button = DOWN,C
            elif px < 44:
                direction, button = (0,A) if int(seen[18])==0xcc else (DOWN,A)
            else:
                direction, button = 0,B
            return [direction]*(1 if recent[-1] & button else 0)+[direction|button]
        f = features(seen,recent)
        pool,seqs = self.examples[opt.removeprefix('human_')]
        dist = (60*(pool[:,0]!=f[0])+75*(pool[:,1]!=f[1])+np.abs(pool[:,2]-f[2])
                + .6*np.abs(pool[:,3]-f[3])+.5*np.abs(pool[:,4]-f[4])
                + 8*(pool[:,5]!=f[5])+8*np.abs(pool[:,6]-f[6])+5*(pool[:,7]!=f[7]))
        return seqs[int(np.argmin(dist))]


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--archive', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--games', type=int, default=600)
    build(p.parse_args())
