"""Regressions for the round 29 practice defenders and delayed takeoff options."""
import sys
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'runs/human-ayu'))
from approach29 import Defender, eligible, response
from efz_env.actions import A, B, C, UP, DOWN, FORWARD, BACK


class Takeoff(unittest.TestCase):
    def setUp(self):
        self.view = np.zeros(168, np.float32)
        self.view[4] = .08
        self.view[71] = 1
        self.view[46] = -.2

    def test_mishio_waits_for_descent_and_commits_once(self):
        opponent = Defender('mishio', 1, 91)
        for speed in (-1, -.1, 0):
            self.view[48] = speed
            self.assertNotEqual(opponent.step(self.view, FORWARD), B)
        self.view[48] = 1
        self.assertEqual(opponent.step(self.view, FORWARD), B)
        for _ in range(12):
            self.assertNotEqual(opponent.step(self.view, FORWARD), B)
        self.view[71] = 0
        self.assertEqual(opponent.step(self.view, FORWARD), FORWARD)
        self.view[71] = 1
        opponent.step(self.view, FORWARD)
        self.assertEqual(opponent.step(self.view, FORWARD), B)

    def test_nagamori_intercepts_or_guards_for_the_whole_jump(self):
        challenge = Defender('nagamori', 1, 91)
        guard = Defender('nagamori', 0, 91)
        self.assertEqual(challenge.step(self.view, A), UP | FORWARD)
        self.assertEqual(guard.step(self.view, A), BACK)
        self.view[39], self.view[18] = 1, 5
        self.assertEqual(challenge.step(self.view, A), C)
        self.assertEqual(guard.step(self.view, A), BACK)

    def test_takeoff_uses_inputs_and_restores_native_control(self):
        v = self.view
        self.assertTrue(eligible(v, UP | FORWARD, [0]*11))
        self.assertFalse(eligible(v, UP | FORWARD, [UP]+[0]*10))
        self.assertFalse(eligible(v, UP, [0]*11))
        self.assertEqual(response('guard_poke', 0, v, UP | FORWARD), BACK)
        self.assertEqual(response('guard_poke', 12, v, 0), DOWN | A)
        self.assertEqual(response('step_poke', 12, v, 0), DOWN | B)
        v[4] = .5
        self.assertEqual(response('step_poke', 12, v, 0), DOWN | BACK)
        self.assertEqual(response('step_poke', 15, v, C), C)
