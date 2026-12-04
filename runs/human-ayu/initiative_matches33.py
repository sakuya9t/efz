"""Paired responsive matches for a fitted pressure and okizeme screen."""
import argparse
from collections import deque
from concurrent.futures import ProcessPoolExecutor
import json
from pathlib import Path

from initiative33 import DELAY, RISING
from initiative_trials33 import HORIZON, cues, lead_for, script
from league30 import play
import tactics


class Intervention:
    def __init__(self, clock, choices):
        self.clock = clock
        self.choices = choices
        self.reset()

    def reset(self):
        self.history = deque(maxlen=DELAY+1)
        self.sequence = deque()
        self.since_entry = self.since_exchange = HORIZON
        self.wake_age = None
        self.previous = None
        self.old_seen = None

    def step(self, view, native, counts):
        prev = self.previous
        self.previous = view.copy()
        if prev is not None and not (prev[2] or prev[3]):
            if prev[50] == RISING and view[50] != RISING:
                counts['wakes'] += 1
                self.wake_age = 0
            guard = int(view[50]) in tactics.GUARDS
            contact = guard and (prev[50] != view[50] or prev[51] > view[51])
            if guard and int(prev[50]) not in tactics.GUARDS:
                counts['guards'] += 1
            if self.wake_age is not None:
                if view[8] < prev[8] or self.wake_age > 16:
                    self.wake_age = None
                elif contact or view[40] < prev[40]:
                    counts['within16'] += 1
                    counts['within4'] += self.wake_age <= 4
                    self.wake_age = None
                else:
                    self.wake_age += 1
        self.history.append(self.previous)
        if len(self.history) <= DELAY:
            return native
        # Keep the previous delayed view for edge detection, including the first cue.
        seen = self.history[0]
        old = self.old_seen
        self.old_seen = seen
        if old is None or old[1] != seen[1]:
            return native
        self.since_entry += 1
        self.since_exchange += 1
        if (seen[2] or seen[3] or seen[20] or seen[52] or int(seen[18]) in tactics.DOWN + tactics.GUARDS
                or int(seen[50]) in tactics.DOWN + tactics.GUARDS):
            self.since_exchange = 0
        kind = cues(seen, old, self.since_exchange >= 24 and self.since_entry >= HORIZON)
        if kind == 'entry':
            self.since_entry = 0
        if kind and not self.sequence and self.choices[kind] != 'recorded':
            counts['attempt_'+kind] += 1
            self.sequence.extend(script(self.choices[kind], lead_for(kind, seen, self.clock)))
        return self.sequence.popleft() if self.sequence else native


def run(item):
    job, clock, choices = item
    play(job, Intervention(clock, choices))


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    for k in ('clock', 'agent', 'data', 'out'):
        p.add_argument('--'+k, type=Path, required=True)
    mode = p.add_mutually_exclusive_group(required=True)
    mode.add_argument('--model', type=Path, help='test fitted timing choices against the base policy')
    mode.add_argument('--challenger', type=Path, help='compare two native policies with their own timing')
    p.add_argument('--seed', type=int, default=33121)
    p.add_argument('--workers', type=int, default=4)
    args = p.parse_args()
    args.out.mkdir(exist_ok=False)
    clock = json.loads(args.clock.read_text())['clock']
    choices = (json.loads(args.model.read_text())['choices'] if args.model
               else dict.fromkeys(('entry', 'wake', 'guard'), 'recorded'))
    jobs = []
    for seed in (args.seed, args.seed+1):
        for char in ('mishio', 'nagamori', 'sayuri', 'kano'):
            for name in ('baseline', 'candidate'):
                choice = choices if name == 'candidate' else dict.fromkeys(choices, 'recorded')
                gen = 'exploiter' if char == 'nagamori' else 'exploiter16'
                path = args.challenger if args.challenger and name == 'candidate' else args.agent
                job = (args.data, path, args.out/f'{name}-{char}-{seed}.jsonl',
                       char, gen, None, seed, 7700)
                jobs.append((job, clock, choice))
    with ProcessPoolExecutor(args.workers) as pool:
        list(pool.map(run, jobs))
