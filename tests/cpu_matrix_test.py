"""Schedule and reporting tests, plus native matches when EFZ_DIR is set."""
import csv
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import cpu_matrix as matrix


def cli(*args, ok=True):
    proc = subprocess.run([sys.executable, matrix.__file__, *args], capture_output=True, text=True)
    if (proc.returncode == 0) != ok:
        raise AssertionError(proc.stdout + proc.stderr)
    return proc.stdout if ok else proc.stderr


class ScheduleTest(unittest.TestCase):
    def test_paired_round_robin(self):
        groups = [['a', 'b', 'c'], ['d', 'e']]
        chars = ['ayu', 'ikumi']
        games = list(matrix.schedule(groups, chars, 17, 2, False))
        self.assertEqual(len(set(games)), (3 + 1) * 4 * 2 * 2)
        for g, reverse in zip(games[::2], games[1::2]):
            self.assertEqual(reverse, (g.seed, g.p2, g.char2, g.p1, g.char1))
        self.assertEqual({g.seed for g in games}, {17, 18})
        self.assertIn((17, 'a', 'ikumi', 'b', 'ayu'), games)
        self.assertIn((17, 'a', 'ayu', 'b', 'ikumi'), games)
        self.assertIn((17, 'a', 'ayu', 'b', 'ayu'), games)
        self.assertFalse(any(g.p1 == 'a' and g.p2 == 'd' for g in games))

    def test_self_play(self):
        games = list(matrix.schedule([['a']], ['ayu', 'ikumi'], 1, 1, False))
        self.assertEqual(games, [(1, 'a', 'ayu', 'a', 'ikumi'), (1, 'a', 'ikumi', 'a', 'ayu')])
        self.assertEqual(len(list(matrix.schedule([['a']], ['ayu'], 1, 1, True))), 1)

    def test_fixed_agent(self):
        with tempfile.TemporaryDirectory() as root:
            path = Path(root, 'test.efzagent')
            header = b'character=1\nversion=round37\n'
            path.write_bytes(b'EFZAGENT' + (2).to_bytes(4, 'little') +
                             len(header).to_bytes(4, 'little') + header)
            agent = matrix.agent_info(path)
            games = list(matrix.schedule([['rules', 'stock']], ['mai'], 1, 1, False, agent))
            self.assertEqual(games, [(1, 'ayu-round37', 'ayu', 'rules', 'mai'),
                                     (1, 'rules', 'mai', 'ayu-round37', 'ayu'),
                                     (1, 'ayu-round37', 'ayu', 'stock', 'mai'),
                                     (1, 'stock', 'mai', 'ayu-round37', 'ayu')])
            args = ['--dry-run', '--agent', path, '--versions', 'rules+combo', 'stock+combo',
                    'rules', 'stock', '--chars', 'all', '--seeds', '3']
            self.assertIn('528 matches', cli(*args))
            self.assertIn('24 matches', cli(*args, '--mirrors'))

    def test_cli(self):
        self.assertIn('2904 matches', cli('--dry-run', '--chars', 'all', '--seeds', '3'))
        self.assertIn('8 matches', cli('--dry-run', '--mirrors', '--levels', '3', '4'))
        self.assertIn('either', cli('--dry-run', '--versions', 'rules:1', '--levels', '2', ok=False))

    def test_focus(self):
        args = ['--dry-run', '--focus', 'exnanase', '--chars', 'all', '--seeds', '6']
        self.assertIn('264 matches', cli(*args, '--combos'))
        self.assertIn('24 matches', cli(*args, '--versions', 'rules', 'stock', 'stock:3',
                                       '--mirrors'))
        self.assertIn('at least two', cli(*args, '--versions', 'rules', ok=False))
        self.assertIn('one level group', cli(*args, '--levels', '3', '4', ok=False))
        focus = dict(name='rules', char='exnanase')
        self.assertEqual(matrix.pilot_chars('rules', ['ayu'], focus), ['exnanase'])
        self.assertEqual(matrix.pilot_chars('stock', ['ayu'], focus), ['ayu'])

    def test_capped_and_swapped(self):
        row = dict.fromkeys(matrix.FIELDS, '0')
        row.update(p1='a', char1='ayu', p2='b', char2='ikumi', winner='2', damage2='500')
        cap = dict(row, p1='b', char1='ikumi', p2='a', char2='ayu', winner='timeout', damage2='150')
        totals, cells = matrix.summarize([row, cap])
        stats = cells['a', 'b', 'ayu', 'ikumi']
        self.assertEqual(stats, totals['a', 'b'])
        self.assertEqual((stats['matches'], stats['timeouts'], stats['losses']), (2, 1, 1))
        self.assertEqual((stats['damage'], stats['opp_damage']), (150, 500))
        self.assertEqual(matrix.rate(stats), '0.00')
        self.assertEqual(matrix.rate(totals['b', 'a']), '100.00')
        self.assertEqual(matrix.rate(matrix.summarize([cap])[0]['a', 'b']), '')


BUILD = Path(os.environ.get('EFZ_MATRIX_BUILD', matrix.ROOT / 'build/headless'))


@unittest.skipUnless(os.getenv('EFZ_DIR') and (BUILD / ('efz-cpu-matrix' + matrix.EXT)).is_file(),
                     'needs game data and the matrix build')
class NativeTest(unittest.TestCase):
    def test_focus_outside_opponent_list(self):
        with tempfile.TemporaryDirectory() as root:
            args = ['--build', BUILD, '--focus', 'exnanase', '--chars', 'ayu', 'mai',
                    '--versions', 'rules', 'stock', 'stock:3', '--max-frames', '30', '--out', root]
            cli(*args)
            with Path(root, 'matches.csv').open(newline='') as f:
                rows = list(csv.DictReader(f))
            self.assertEqual(len(rows), 8)
            for i, row in enumerate(rows):
                side = str(i % 2 + 1)
                self.assertEqual((row['p'+side], row['char'+side]), ('rules:4', 'exnanase'))
            with Path(root, 'win_rates.csv').open(newline='') as f:
                rates = list(csv.reader(f))
            self.assertEqual(rates[0], ['cpu_character', 'stock:4', 'stock:3'])
            self.assertEqual([r[0] for r in rates[1:]], ['all', 'ayu', 'mai'])
            self.assertIn('Resuming after 8 matches', cli(*args, '--resume'))

    @unittest.skipUnless(os.getenv('EFZ_MATRIX_AGENT'), 'set EFZ_MATRIX_AGENT to a fixed-character file')
    def test_agent(self):
        with tempfile.TemporaryDirectory() as root:
            path = Path(os.environ['EFZ_MATRIX_AGENT'])
            agent = matrix.agent_info(path)
            cli('--build', BUILD, '--agent', path, '--chars', 'mai', '--versions', 'stock',
                '--max-frames', '30', '--out', root)
            with Path(root, 'matches.csv').open(newline='') as f:
                rows = list(csv.DictReader(f))
            self.assertEqual(len(rows), 2)
            for side, row in zip(('1', '2'), rows):
                self.assertEqual(row['p'+side], agent['name'])
                self.assertEqual(row['char'+side], agent['char'])
                self.assertEqual(row['winner'], 'timeout')

    def test_parallel_and_resume(self):
        with tempfile.TemporaryDirectory() as root:
            single, parallel = Path(root, 'one'), Path(root, 'two')
            args = ['--build', BUILD, '--rounds', '1', '--seed', '42']
            cli(*args, '--out', single)
            cli(*args, '--out', parallel, '-j', '2')
            raw = parallel / 'matches.csv'
            expected = (single / 'matches.csv').read_bytes()
            self.assertEqual(raw.read_bytes(), expected)
            raw.write_bytes(b''.join(expected.splitlines(keepends=True)[:4]))
            self.assertIn('after 3 matches', cli(*args, '--out', parallel, '--resume'))
            self.assertEqual(raw.read_bytes(), expected)
            self.assertIn('configuration', cli(*args, '--out', parallel, '--resume',
                                               '--seeds', '2', ok=False))
            self.assertNotIn('__MATRIX_DATA__', (parallel / 'report.html').read_text(encoding='utf-8'))

    def test_snapshot_and_cap(self):
        with tempfile.TemporaryDirectory() as root:
            path = Path(root, 'previous' + matrix.EXT)
            cli('--build', BUILD, '--save-version', path)
            cli('--build', BUILD, '--versions', 'rules', 'old', '--load', f'old={path}',
                '--out', root, '--max-frames', '2', '--chars', 'ayu')
            with Path(root, 'matches.csv').open(newline='') as f:
                self.assertEqual([(r['winner'], r['frames']) for r in csv.DictReader(f)],
                                 [('timeout', '2')] * 2)


if __name__ == '__main__':
    unittest.main()
