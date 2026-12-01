"""Regression tests for delayed ender choices and labels for converted human openings."""
from collections import Counter
from pathlib import Path
import sys
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'runs/human-ayu'))
try:
    from sequence34 import DELAY, Outcomes
    from sequence_demos34 import episodes
    from sequence_matches34 import Player
except ImportError as exc:
    raise unittest.SkipTest(str(exc))


class Sequence(unittest.TestCase):
    def test_guard_trigger_waits_for_its_observation(self):
        clock = {'guard': {'default': 27}}
        player = Player(34, clock, {'guard-near': {'bait': 1.0}})
        counts = Counter()
        view = np.zeros(168, np.float32)
        for _ in range(24):
            self.assertEqual(player.step(view, 77, counts), 77)
        view[50] = 150
        for _ in range(DELAY):
            self.assertEqual(player.step(view, 77, counts), 77)
        self.assertNotEqual(player.step(view, 77, counts), 77)
        self.assertEqual(counts['guard:bait'], 1)

    def test_wakeup_guard_needs_a_distinct_followup_move(self):
        v = np.zeros(168, np.float32)
        v[18], v[50] = 200, 0x60
        blocked = v.copy()
        blocked[50] = 150
        stats = Outcomes()
        stats.step(v, blocked)
        stats.step(blocked, blocked)
        self.assertEqual(stats.counts['wake_follow'], 0)
        second = blocked.copy()
        second[18], second[51] = 204, 5
        stats.step(blocked, second)
        stats.step(second, blocked)
        self.assertEqual(stats.counts['wake_follow'], 1)
        self.assertEqual(stats.counts['within4'], 1)

    def test_combo_label_ends_when_defender_techs_or_ayu_is_hit(self):
        v = np.zeros((220,168), np.float32)
        v[:,8] = v[:,40] = 1
        v[80:,40] = .9
        v[80:115,30] = 1/30
        v[80:112,50] = 0x3b
        v[112:142,50] = 0x63
        v[142:162,50] = 0x60
        v[164:175,50] = 150
        self.assertEqual(episodes(v)['combo'][0], (80,162,True))
        for t, col, value in [(130,50,0x9d),(163,8,.8),(150,1,2)]:
            changed = v.copy()
            changed[t,col] = value
            self.assertFalse(episodes(changed)['combo'][0][2])
