"""Play locked sequence policies and round 32 in paired three-game sets."""
import argparse
from collections import Counter, deque
from concurrent.futures import ProcessPoolExecutor
import json
from pathlib import Path

import numpy as np

import tactics
from league30 import play
from sequence34 import DELAY, Outcomes, Plan, context, opponent_path, trigger


class Player:
    def __init__(self, seed, clock, model):
        self.rng = np.random.default_rng(seed)
        self.clock, self.model = clock, model
        self.reset()

    def reset(self):
        self.views = deque(maxlen=DELAY+2)
        self.plan = None
        self.events = Outcomes()

    def step(self, view, native, counts):
        if self.views and not (self.views[-1][2] or self.views[-1][3]):
            self.events.step(self.views[-1], view)
            counts.update(self.events.counts)
            self.events.counts.clear()
        self.views.append(view.copy())
        if len(self.views) < DELAY+2:
            return native
        prev, seen = self.views[0], self.views[1]
        if self.plan is None:
            kind = trigger(prev, seen)
            if kind is None or self.model is None:
                return native
            mix = self.model[f'{kind}-{context(seen)}']
            opt = self.rng.choice(list(mix), p=list(mix.values()))
            counts[f'{kind}:{opt}'] += 1
            self.plan = Plan(kind, opt, self.clock)
        val = self.plan.step(prev, seen, native)
        if self.plan.done:
            self.plan = None
        return val



class TracePlayer(Player):
    """Attribute damage to recent pressure, knockdown and air movement within each round."""

    def __init__(self, seed, clock, model):
        self.rounds = []
        super().__init__(seed, clock, model)

    def reset(self):
        super().reset()
        self.rounds.append([])

    def step(self, view, native, counts):
        self.rounds[-1].append(view[tactics.OBS])
        return super().step(view, native, counts)

    def trace(self):
        by_situation = Counter()
        for frames in self.rounds:
            if len(frames) < 2:
                continue
            v = np.asarray(frames)
            me, opp = (tactics.Side(v,i) for i in (0,1))
            live = (v[:,16]==0) & (v[:,17]==0)
            for name, net in tactics.exchanges(me,opp,live):
                by_situation[name] += round(net)
        return dict(by_situation)

def match(job):
    args, char, seed, name, clock, model, agent = job
    path = opponent_path(char, args.generation)
    challenge = .85 if args.anti_air and char in ('mishio', 'nagamori') else None
    dest = args.out/f'{name}-{char}-{seed}.jsonl'
    player = (TracePlayer if args.trace else Player)(seed+12,clock,model)
    play((args.data,agent,dest,char,path.parent.name,challenge,seed,7700), player)
    if args.trace:
        dest.with_suffix('.situations.json').write_text(json.dumps(player.trace()))


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    for k in ('data','agent','clock','out'):
        p.add_argument('--'+k,type=Path,required=True)
    p.add_argument('--fit', type=Path)
    p.add_argument('--checkpoints', type=Path, nargs=2, metavar=('IMMEDIATE','SEQUENCE'),
                   help='two trained native actors to evaluate without the option controller')
    p.add_argument('--methods', choices=('native','immediate','sequence'), nargs='+',
                   default=['native','immediate','sequence'])
    p.add_argument('--chars', nargs='+',default=['mishio','nagamori','sayuri','kano','ikumi','mizukab'])
    p.add_argument('--sets', type=int, default=2)
    p.add_argument('--generation', default='exploiter16')
    p.add_argument('--trace', action='store_true', help='sum HP by the situation at the first hit')
    p.add_argument('--anti-air', action='store_true', help='use the league anti-air challenge for Mishio and Nagamori')
    p.add_argument('--seed', type=int, default=34331)
    p.add_argument('--workers', type=int, default=6)
    a = p.parse_args()
    if set(a.methods)-{'native'} and not (a.fit or a.checkpoints):
        p.error('--fit or --checkpoints supplies the trained methods')
    if a.fit and a.checkpoints:
        p.error('Choose fitted options or native checkpoints')
    a.out.mkdir(exist_ok=False)
    clock = json.loads(a.clock.read_text())['clock']
    models = {'native': None}
    if a.fit:
        models.update(json.loads(a.fit.read_text())['models'])
    actors = dict.fromkeys(a.methods, a.agent)
    if a.checkpoints:
        actors.update(zip(('immediate','sequence'),a.checkpoints))
    jobs = [(a, c, seed, name, clock, models.get(name), actors[name]) for seed in range(a.seed, a.seed+a.sets)
            for c in a.chars for name in a.methods]
    with ProcessPoolExecutor(a.workers) as pool:
        list(pool.map(match, jobs))
