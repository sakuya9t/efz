"""Play a learned post-block follow-up through the normal native agent loop."""
import argparse
from collections import deque
from concurrent.futures import ProcessPoolExecutor
import json
from pathlib import Path

from league30 import play
from sequence34 import opponent_path
from wake_block35 import WakeBlock
from wake_follow35 import DELAY, Follow, Library, hurt


class Player:
    def __init__(self, library, choices):
        self.lib, self.choices = library, choices
        self.reset()

    def reset(self):
        self.seen = deque(maxlen=DELAY+2)
        self.inputs = deque(maxlen=DELAY)
        self.cue, self.actual = WakeBlock(), WakeBlock()
        self.follow = None
        self.pending = deque()

    def step(self, v, native, counts):
        if self.seen:
            prev=self.seen[-1]
            if self.follow is not None:
                self.follow.step(prev,v)
                if self.follow.result:
                    counts['second_'+self.follow.result]+=1
                    if self.follow.result in ('hit','guard'):
                        counts['started_by_sight']+=int(self.follow.start<=DELAY)
                    self.follow=None
            if self.actual.step(prev,v):
                counts['blocks']+=1
                self.follow=Follow()
        self.seen.append(v.copy())
        x=native
        if len(self.seen)==DELAY+2:
            old,seen=self.seen[0],self.seen[1]
            if hurt(old,seen) or seen[30]>old[30]:
                self.pending.clear()
            if self.cue.step(old,seen):
                ctx='air' if seen[39] else 'ground'
                opt=self.choices.get(ctx,'native')
                counts['choice_'+opt]+=1
                self.pending=deque(self.lib.sequence(opt,seen,list(self.inputs)))
            if self.pending:
                x=self.pending.popleft()
                counts['changed_frames']+=int(x!=native)
        self.inputs.append(int(x))
        return x


def match(job):
    args,char,seed=job
    path=opponent_path(char,args.generation)
    choices=json.loads(args.fit.read_text())['policies'][args.method] if args.fit else {}
    name=args.method if args.fit else 'base'
    out=args.out/f'{name}-{char}-{seed}.jsonl'
    challenge=.85 if args.anti_air and char in ('mishio','nagamori') else None
    play((args.data,args.agent,out,char,path.parent.name,challenge,seed,7700),
         Player(Library(args.library),choices))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for k in ('data','agent','library','out'):
        p.add_argument('--'+k,type=Path,required=True)
    p.add_argument('--fit',type=Path)
    p.add_argument('--method',default='mixed')
    p.add_argument('--chars',nargs='+',default=['mishio','nagamori','kano','sayuri','ikumi','mizukab'])
    p.add_argument('--generation',default='exploiter16')
    p.add_argument('--anti-air',action='store_true')
    p.add_argument('--seed',type=int,default=35711)
    p.add_argument('--sets',type=int,default=2)
    p.add_argument('--workers',type=int,default=4)
    a=p.parse_args()
    a.out.mkdir(exist_ok=False)
    with ProcessPoolExecutor(a.workers) as pool:
        list(pool.map(match,[(a,c,s) for s in range(a.seed,a.seed+a.sets) for c in a.chars]))
