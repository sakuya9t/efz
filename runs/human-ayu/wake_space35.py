"""Try round 33's timed standing B only when the knockdown starts outside 100 pixels."""
import argparse
from collections import deque
from concurrent.futures import ProcessPoolExecutor
import json
from pathlib import Path

from initiative_trials33 import cues, lead_for, script
from league30 import play
from sequence34 import opponent_path
from wake_block35 import RG, RISING, THROWN, contact, hurt
from wake_follow35 import DELAY, Library
from wake_matches35 import Player


class Approach(Player):
    def __init__(self, library, clock, enabled, all_distances=False):
        self.clock, self.enabled, self.all_distances = clock, enabled, all_distances
        super().__init__(library, {})

    def reset(self):
        super().reset()
        self.approach = deque()
        self.age = 99

    def step(self, view, native, counts):
        if self.seen:
            previous = self.seen[-1]
            if previous[50] == RISING and view[50] != RISING and not (view[2] or view[3]):
                counts['wakes'] += 1
                counts['close'] += int(abs(view[4])*640 <= 100)
                self.age = 0
            if self.age <= 16:
                if hurt(previous, view) or view[2] or view[3]:
                    self.age = 99
                elif contact(previous, view) or view[40] < previous[40] or int(view[50]) in THROWN:
                    counts['within4'] += int(self.age <= 4)
                    counts['within16'] += 1
                    result = ('recoil' if int(view[50]) in RG else 'guard') if contact(previous, view) else 'hit'
                    counts['wake_'+result+'16'] += 1
                    counts['wake_'+result+'4'] += int(self.age <= 4)
                    self.age = 99
                self.age += 1
        if len(self.seen) >= DELAY+1:
            previous, seen = self.seen[-DELAY-1], self.seen[-DELAY]
            if cues(seen, previous, False) == 'wake':
                distant = abs(seen[4])*640 > 100
                counts['distant_cue'] += int(distant)
                if self.enabled and (distant or self.all_distances):
                    self.approach = deque(script('mid+0', lead_for('wake', seen, self.clock)))
            if self.approach:
                x = self.approach.popleft()
                counts['approach_changed'] += int(x != native)
                native = x
        return super().step(view, native, counts)


def match(job):
    args, char, seed = job
    path = opponent_path(char, args.generation)
    clock = json.loads(args.clock.read_text())['clock']
    player = Approach(Library(args.library), clock, args.approach or args.all_distances, args.all_distances)
    challenge = .85 if char in ('mishio', 'nagamori') else None
    play((args.data, args.agent, args.out/f'{char}-{seed}.jsonl', char, path.parent.name,
          challenge, seed, 7700), player)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('data','agent','library','clock','out'):
        parser.add_argument('--'+key, type=Path, required=True)
    condition = parser.add_mutually_exclusive_group()
    condition.add_argument('--approach', action='store_true')
    condition.add_argument('--all-distances', action='store_true', help='Round 33 unconditional timing control')
    parser.add_argument('--workers', type=int, default=4)
    parser.add_argument('--seed', type=int, default=35821)
    parser.add_argument('--sets', type=int, default=2)
    parser.add_argument('--generation', default='exploiter16')
    parser.add_argument('--chars', nargs='+', default=['mishio','nagamori','kano','sayuri'])
    args = parser.parse_args()
    args.out.mkdir(exist_ok=False)
    with ProcessPoolExecutor(args.workers) as pool:
        list(pool.map(match, [(args, char, s) for s in range(args.seed,args.seed+args.sets)
                              for char in args.chars]))
