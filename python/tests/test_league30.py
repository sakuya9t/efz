"""Regression tests for round 30's paired-set reporting and replay sampling."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'runs/human-ayu'))
from human_approach29 import exchange_starts
from league30 import panel
from league30_report import load, report


class League30(unittest.TestCase):
    def test_all_three_legs_and_paired_seed_intervals(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            for arm in ('base','trial'):
                (root/arm).mkdir()
                for c,gen,prob in panel('dev'):
                    for seed in range(2101,2104):
                        games = [dict(seed=seed, leg=i, char=c, generation=gen, challenge=prob,
                                      win=int(arm=='trial'), net=100*(arm=='trial')+i,
                                      frames=64, presses=2, defense_frames=8, defense_presses=0)
                                 for i in range(3)]
                        if c == 'kano':
                            for game in games:
                                game.pop('defense_frames')
                                game.pop('defense_presses')
                        path = root/arm/f'{c}-{seed}.jsonl'
                        path.write_text(''.join(json.dumps(g)+'\n' for g in games))
            results = report(root,'dev','trial')
            self.assertEqual(results['target']['matches'],18)
            self.assertEqual(results['transfer']['matches'],54)
            self.assertEqual(results['all']['ci95'],[[100,100],[100,100]])
            self.assertEqual(results['all']['presses'],2)
            self.assertIsNone(results['kano']['defense_presses'])
            path.write_text(json.dumps(games[-1]))
            with self.assertRaisesRegex(ValueError,'Incomplete'):
                load(root/'trial','dev')

    def test_exchange_starts_exclude_combos_and_cross_round_warmups(self):
        views = np.zeros((600,2,168),dtype=np.float32)
        views[:,0,[8,40]] = 1
        views[200:300,0,30] = 1
        views[350:,0,1] = 2
        starts = exchange_starts(views)
        self.assertEqual(len(set(starts)),8)
        for t in starts:
            self.assertEqual(views[t,0,30],0)
            self.assertEqual(views[t-48,0,1],views[t,0,1])
