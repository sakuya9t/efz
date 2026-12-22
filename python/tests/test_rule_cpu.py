"""The league rules, both from synthetic views and in the training wrapper."""
import os
from pathlib import Path
import sys
import unittest
from unittest import mock

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'runs' / 'human-ayu'))
import rule_cpu as cpu

DATA = os.environ.get('EFZ_DATA') or os.environ.get('EFZ_DIR')


def view(distance=40):
    row = np.zeros(172, np.float32)
    row[1], row[4], row[34], row[66] = 1, distance / 640, 1, 14
    return row


class Decisions(unittest.TestCase):
    def setUp(self):
        # Always exercise a clean checkout, even with local probe files.
        for name in ('frames', 'probes'):
            patch = mock.patch.object(cpu, name, return_value={})
            patch.start()
            self.addCleanup(patch.stop)
        cpu.moves.cache_clear()
        self.addCleanup(cpu.moves.cache_clear)
        self.mind = cpu.Mind('rules-guard', delay=4, seed=1)

    def test_chain_needs_contact_and_stops_on_hit(self):
        v = view(30)
        v[18] = 0xcc
        self.assertEqual(self.mind.step(v), cpu.LOW)
        v[23], v[52] = 1, 1
        self.assertEqual(self.mind.step(v), cpu.INDEX[5, 'A'])
        v[18], v[20] = 0x32, 1
        self.assertEqual(self.mind.step(v), cpu.LOW)
        self.assertFalse(self.mind.script)
        v[14], v[39], v[18] = -.2, 1, 0x47
        self.assertEqual(self.mind.step(v), cpu.INDEX[4, 'A'])
        self.assertEqual(self.mind.step(v), cpu.BACK)

    def test_stop_on_recoil_guard(self):
        v = view(30)
        v[18], v[23], v[50], v[53] = 0xcc, 1, 0xa9, 1
        self.assertEqual(self.mind.step(v), cpu.LOW)
        self.assertFalse(self.mind.script)

    def test_repeated_blocks_draw_a_walk_in_and_throw(self):
        v = view(65)
        v[50] = 3  # crouching
        self.mind.start_round(v)
        self.mind.block_read = 3
        self.assertEqual(self.mind.step(v), cpu.WALK)
        v[4] = 26 / 640
        self.assertEqual(self.mind.step(v), cpu.INDEX[6, 'C'])

    def test_wake_up_timing(self):
        v = view(30)
        v[50], v[52] = 0x60, 1
        self.mind.start_round(v)
        self.mind.rise = 21
        # 14 observed frames + 4 delay + 5 startup = 2 after a 21-frame rise.
        for _ in range(14):
            self.assertEqual(self.mind.step(v), cpu.LOW)
        self.assertEqual(self.mind.step(v), cpu.INDEX[2, 'A'])

    def test_reversal_inputs_use_the_delay_once(self):
        v = view()
        v[18], v[21], v[10] = 0xa8, 1, .6
        self.mind.start_round(v)
        self.mind.counters = [([6, 2, 3], 'C', 2, 'rf', 0xfb, 6)]
        keys = [self.mind.step(v) for _ in range(7)]
        self.assertEqual(keys, [cpu.LOW, cpu.LOW, cpu.WALK, cpu.INDEX[2, ''],
                                cpu.INDEX[3, 'C'], cpu.INDEX[3, ''], cpu.LOW])
        self.assertFalse(cpu.can_pay(view(), 'rf'))

    def test_defend_then_punish_only_in_reach(self):
        v = view(49)
        v[50] = 0xfa
        self.mind.start_round(v)
        move = dict(guard='high', startup=6, reach=85, steps=30)
        self.mind.enemy = {0xfa: move}
        self.assertEqual(self.mind.step(v), cpu.BACK)
        self.mind.their_age = 12
        self.assertIsNone(self.mind.punish(move, 120))
        self.assertEqual(self.mind.step(v), cpu.INDEX[5, 'B'])
        self.mind.their_age = 24
        self.assertIsNone(self.mind.punish(move, 30))

    def test_projectile_and_jump_interrupt_movement(self):
        v = view(180)
        self.mind.start_round(v)
        self.mind.hold_for(cpu.WALK, 7)
        v[120], v[121], v[125] = 1, .1, 1
        self.assertEqual(self.mind.step(v), cpu.LOW)
        v[125] = 0
        v[4], v[46], v[48], v[50], v[71] = .1, -.25, .1, 5, 1
        self.mind.antis = {(4, 5, 1, 5): [([5], 'A', 0xc8)]}
        self.assertEqual(self.mind.step(v), cpu.INDEX[5, 'A'])

    def test_round_clears_script_match_clears_read(self):
        p = cpu.Rules()
        p.batch(2)
        rows = np.stack([view(), view()])
        p(rows, [0, 1])
        first, second = p.minds.values()
        first.block_read = 3
        first.script.append(cpu.JUMP)
        rows[0, 1] = 2
        self.assertNotEqual(p(rows, [0, 1])[0], cpu.JUMP)
        self.assertEqual(first.block_read, 3)
        p.reset([True, False])
        p(rows, [0, 1])
        self.assertIs(p.minds[1], second)
        self.assertEqual(p.minds[0].block_read, 0)

    def test_delayed_eval_matches_training_with_reordered_rows(self):
        train, play = (cpu.Rules(delay=4, seed=42) for _ in range(2))
        train.batch(2)
        play.batch(2)
        rows = [np.stack([view(d), view(-d)]) for d in [130, 90, 55, 25] * 16]
        for t, row in enumerate(rows):
            early = rows[max(t - 4, 0)]
            indices = train(early[::-1], [1, 0])
            np.testing.assert_array_equal(cpu.TABLE.to_bytes(indices[::-1]), play.controls(row, t))


@unittest.skipUnless(DATA, 'needs game data')
class League(unittest.TestCase):
    def test_mixed_slots_delay_and_auto_reset(self):
        try:
            import finetune
            from efz_env.modules import ModularOpponent
        except ImportError as e:
            self.skipTest(str(e))
        with mock.patch.object(sys, 'argv', ['finetune', '--envs', '4', '--vs', 'rules:kano',
                                             '--delay', '11', '--rules-delay', '4',
                                             '--cpu-share', '.25', '--vs-share', '.67']):
            args = finetune.parse()
        args.minutes = 64 / 3840
        player = finetune.their_player('rules', seed=7, delay=args.rules_delay)
        with mock.patch('efz_env.sb3.frozen', return_value=lambda obs: np.zeros(len(obs), int)):
            mirror = ModularOpponent(None, [])
        env = finetune.make_env(args, [mirror], [(player, 'kano')], 12, 4)
        self.addCleanup(env.close)
        np.testing.assert_array_equal(env.opponent_delay, [4, 4, 11, 11])
        env.reset()
        other = finetune.their_agent('rules', 4)
        other.batch(2)
        for step in range(75):
            expected = other.controls(env.env.obs[:2, 1], step)
            env.step_async(np.zeros(4, dtype=int))
            np.testing.assert_array_equal(env._controls[:2, 1], expected)
            _, _, done, _ = env.step_wait()
            if done[:2].any():
                other.reset(done[:2])
        self.assertEqual(player.matches, [1, 1, 0, 0])
        self.assertEqual(set(player.minds), {0, 1})
        player.attach(mock.Mock(env=env.env, on_end=[]))
        self.assertEqual(player.matches, [2, 2, 0, 0])
        self.assertFalse(player.minds)
        mirror.mine = None
        with self.assertRaises(ValueError):
            mirror.attach(env)
