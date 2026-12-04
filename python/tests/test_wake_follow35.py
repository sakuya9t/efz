"""Check the post-block denominator, second attack and delayed match intervention."""
import sys
import unittest
from collections import Counter
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'runs/human-ayu'))
try:
    from wake_block35 import WakeBlock, contact
    from wake_follow35 import DELAY, Follow, RISING, block_frames
    from wake_matches35 import Player
    from wake_space35 import Approach
    from wake_openings35 import audit
except ImportError as error:
    raise unittest.SkipTest(str(error))


class WakeFollow(unittest.TestCase):
    def view(self, own=0xc9, foe=0):
        v=np.zeros(168,np.float32)
        v[8]=v[40]=1
        v[18],v[50]=own,foe
        return v

    def test_first_contact_only_within_four_frames(self):
        for delay in (0,4,5):
            rise=self.view(foe=RISING)
            v=np.stack([rise]*3+[self.view()]*delay+[self.view(foe=150),self.view(),self.view(foe=150)])
            self.assertEqual(block_frames(v),[3+delay] if delay<=4 else [])
        trigger=WakeBlock()
        got_hit=self.view()
        got_hit[8]=.9
        self.assertFalse(trigger.step(self.view(foe=RISING),got_hit))
        self.assertFalse(trigger.step(got_hit,self.view(foe=150)))

    def test_changing_guard_height_is_not_a_second_impact(self):
        first=self.view(foe=150)
        stance=self.view(own=0xcc,foe=153)
        self.assertFalse(contact(first,stance))
        second=stance.copy()
        second[44]=.1
        follow=Follow()
        follow.step(first,stance)
        self.assertIsNone(follow.result)
        follow.step(stance,second)
        self.assertEqual((follow.result,follow.start),('guard',1))

    def test_second_attack_cannot_trade_or_be_the_original_move(self):
        first=self.view(foe=150)
        second=self.view(foe=0x3b)
        second[40]=.9
        follow=Follow()
        follow.step(first,second)
        self.assertEqual(follow.result,'same_hit')
        second[8]=.8
        second[18]=0xcc
        follow=Follow()
        follow.step(first,second)
        self.assertEqual(follow.result,'hurt')

    def test_reaction_waits_eleven_frames_and_uses_only_played_inputs(self):
        class Library:
            def sequence(self, option, seen, recent):
                self.received=(option,int(seen[50]),list(recent))
                return [211]
        lib=Library()
        player=Player(lib,{'ground':'cancel'})
        counts=Counter()
        for _ in range(24):
            player.step(self.view(foe=RISING),0,counts)
        for i in range(DELAY):
            self.assertEqual(player.step(self.view(foe=150),i,counts),i)
        self.assertEqual(player.step(self.view(foe=150),0,counts),211)
        self.assertEqual(lib.received,('cancel',150,list(range(DELAY))))
        self.assertEqual(counts['blocks'],1)

    def test_approach_uses_distance_at_first_visible_knockdown(self):
        clock = {'wake': {'default': 52}}
        for distance, expected in [(99, False), (101, True)]:
            player = Approach(None, clock, True)
            counts = Counter()
            for _ in range(20):
                player.step(self.view(), 0, counts)
            down = self.view(foe=0x63)
            down[4] = distance/640
            self.assertEqual(player.step(down, 0, counts), 0)
            later = down.copy()
            later[4] = (200-distance)/640
            for _ in range(DELAY-1):
                self.assertEqual(player.step(later, 0, counts), 0)
            self.assertEqual(bool(player.step(later, 0, counts)), expected)
            self.assertEqual(counts['distant_cue'], int(expected))

    def test_opening_and_later_damage_are_scored_separately(self):
        rising = self.view(foe=RISING)
        opener = self.view(foe=150)
        later = self.view(own=0xcc,foe=150)
        later[44] = .1
        impact = self.view(own=0xce,foe=0x3b)
        impact[40] = .9
        totals = audit(np.stack([rising,opener,later,impact]))
        self.assertEqual([totals[k] for k in ('rises','early_guard','second_guard','ayu_hit_first_96')], [1]*4)
