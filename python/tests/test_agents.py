"""Agent files (efz_env.export, port/agent/policy.h): a model written as one plays as the
model does, run by the library as the game runs it; its modules and where they came from
are in its header, and a module the library doesn't play is refused by name; a chooser in
it says what the chooser does; a pack goes in whole, each of its files accounted for; its
routes are planned as runs/human-ayu/redteam.py's planner plans them (port/agent/routes.h),
replanning as round 15b's does. Needs the efz_env library and stable-baselines3; the
matches played need the game's data ($EFZ_DATA) too."""

import json
import os
import sys
import tempfile
import unittest

try:
    import numpy as np
    import gymnasium
    import stable_baselines3  # noqa: F401
    import torch as th
except ImportError:
    raise unittest.SkipTest('needs numpy, gymnasium, stable-baselines3 and torch')

import struct
import zipfile

from efz_env.export import (NativeAgent, export_agent, export_pack, read_header, sample_views,
                            sha256, torch_log_probs)

DATA = os.environ.get('EFZ_DATA') or os.environ.get('EFZ_DIR')
OBS_DIM = 168


class Spaces(gymnasium.Env):
    """Only the spaces, for making a model to export."""

    def __init__(self, width):
        self.observation_space = gymnasium.spaces.Box(-np.inf, np.inf, (width,), np.float32)
        self.action_space = gymnasium.spaces.Discrete(45)

    def reset(self, seed=None, options=None):
        return np.zeros(self.observation_space.shape, np.float32), {}

    def step(self, action):
        return np.zeros(self.observation_space.shape, np.float32), 0.0, True, False, {}


def make_model(folder, efz=True, history=2, delay=3, frame_skip=1, seed=0, view=None):
    """A model of random weights, saved with its config.json; its path. view: the game's
    view it is made on (None: the 168 before the characters' gauges, with no word of it
    in its settings, as every model made before them)."""
    from stable_baselines3 import PPO
    from efz_env.policy import EfzPolicy, policy_kwargs
    th.manual_seed(seed)
    width = (view or OBS_DIM) + 6 * history
    if efz:
        model = PPO(EfzPolicy, Spaces(width), policy_kwargs=policy_kwargs(width=64), device='cpu',
                    n_steps=64, batch_size=64)
        rng = np.random.default_rng(seed)
        model.policy.set_scale(rng.normal(size=width), rng.uniform(0.5, 2, width))
        with th.no_grad():  # embeddings that matter
            for p in model.policy.parameters():
                p.add_(th.randn_like(p) * 0.3)
    else:  # SB3's MlpPolicy: tanh, no embeddings
        model = PPO('MlpPolicy', Spaces(width), device='cpu', n_steps=64, batch_size=64,
                    policy_kwargs=dict(net_arch=dict(pi=[32, 32], vf=[32, 32])))
    path = os.path.join(folder, 'model.zip')
    model.save(path)
    with open(os.path.join(folder, 'config.json'), 'w') as f:
        json.dump(dict(frame_skip=frame_skip, history=history, delay=delay,
                       chars=['ayu', None], **({'view': view} if view else {})), f)
    return path, model


class Export(unittest.TestCase):
    def test_the_view_with_the_gauges(self):
        """A model made on the game's view of 172 (the characters' own gauges after the
        168 before them) is a file that says so (view, policy:2) and plays as its model;
        one made on the 168 has neither, and its input history is where the game keeps
        it, after the whole view: the same inputs for a view whatever the gauges are."""
        from efz_env import _native
        from efz_env.agent import load_config
        from efz_env.history import VIEW, VIEW_BEFORE, as_model, model_input, view_of
        self.assertEqual((_native.OBS_DIM, VIEW, VIEW_BEFORE), (172, 172, 168))
        self.assertEqual([view_of(w) for w in (168, 172, 168 + 96, 172 + 96, 100)], [168, 172, 168, 172, 168])
        v, h = np.arange(172.0), -np.arange(1.0, 13.0)
        np.testing.assert_array_equal(model_input(v, h, 168), v[:168])  # no history: all of its view
        np.testing.assert_array_equal(model_input(v, h, 168 + 12), np.concatenate([v[:168], h]))
        np.testing.assert_array_equal(model_input(v, h, 172 + 12), np.concatenate([v, h]))
        row = np.concatenate([v, h])[None]
        np.testing.assert_array_equal(as_model(row, 168 + 12)[0], np.concatenate([v[:168], h]))
        np.testing.assert_array_equal(as_model(row, 172 + 12)[0], row[0])
        # (a row that is the model's already is left: a planner that has put its row
        # together and calls a frozen opponent's predictor with it)
        for width in (168, 168 + 12, 172 + 12):
            np.testing.assert_array_equal(as_model(as_model(row, width), width), as_model(row, width))
        np.testing.assert_array_equal(as_model(model_input(v, np.zeros(96), 168 + 96)[None], 168 + 96)[0, :168], v[:168])
        for efz in (True, False):
            with tempfile.TemporaryDirectory() as folder:
                path, model = make_model(folder, efz=efz, view=VIEW)
                out = os.path.join(folder, 'agent.efzagent')
                self.assertLess(export_agent(path, out)['policy'], 1e-4)
                keys = read_header(out)[1]
                self.assertEqual((int(keys['view']), keys['modules']), (172, 'policy:2'))
                self.assertEqual(load_config(out)['view'], 172)  # (unpacked: its view with it)
                rewrite(out, keys={'modules': 'policy:1'})  # its view named, and not policy:2
                with self.assertRaisesRegex(RuntimeError, 'policy:2'):
                    NativeAgent(out)
                rewrite(out, keys={'modules': 'policy:2'})
                agent = NativeAgent(out)
                self.assertEqual(agent.width, 172 + 12)
                # The gauges are its to see: two views that differ in them alone.
                rng = np.random.default_rng(1)
                a = rng.random(172).astype(np.float32)
                a[[2, 3]] = 0
                b = a.copy()
                b[168:] = 5.0
                self.assertFalse(np.allclose(agent.log_probs(np.concatenate([a, np.zeros(12, np.float32)])[None]),
                                             agent.log_probs(np.concatenate([b, np.zeros(12, np.float32)])[None])))
                agent.close()
            with tempfile.TemporaryDirectory() as folder:
                path, model = make_model(folder, efz=efz)
                out = os.path.join(folder, 'agent.efzagent')
                self.assertLess(export_agent(path, out)['policy'], 1e-4)
                keys = read_header(out)[1]
                self.assertNotIn('view', keys)
                self.assertEqual(keys['modules'], 'policy:1')
                # Played by the game on its view of 172: what the gauges are changes nothing,
                # and the inputs it played are seen (its history is not where the gauges are).
                rng = np.random.default_rng(2)
                views = rng.random((40, 172)).astype(np.float32)
                views[:, [2, 3]] = 0
                other = views.copy()
                other[:, 168:] = 7.0
                plays = []
                for vs in (views, other, views[:, :168]):
                    agent = NativeAgent(out, deterministic=True)
                    plays.append([agent.step(x) for x in vs])
                    agent.close()
                self.assertEqual(plays[0], plays[1])
                self.assertEqual(plays[0], plays[2])  # (a recorded view of 168: the same)
                self.assertGreater(len(set(plays[0])), 1)
                # The same model as an opponent in training (efz_env.sb3.frozen) and as
                # efz_env.agent.Agent: rows of the environment (the 172, then the input
                # history) are its 168 and the history, whatever the gauges are.
                from efz_env.agent import Agent
                from efz_env.sb3 import frozen
                hist = rng.integers(-1, 2, (40, 12)).astype(np.float32)
                want = model.predict(np.concatenate([views[:, :168], hist], 1), deterministic=True)[0]
                for rows in (views, other):
                    got = frozen(model, deterministic=True)(np.concatenate([rows, hist], 1))
                    np.testing.assert_array_equal(got, want)
                player = Agent(path, n=40, deterministic=True, delay=0)
                self.assertEqual(player.base, 168)
                seen = player.view(other)
                self.assertEqual(seen.shape[1], 168 + 12)
                np.testing.assert_array_equal(seen[:, :168], other[:, :168])
                np.testing.assert_array_equal(seen[:, 168:], 0)  # (its own inputs so far: none)

    def check(self, efz):
        with tempfile.TemporaryDirectory() as folder:
            path, model = make_model(folder, efz=efz)
            out = os.path.join(folder, 'agent.efzagent')
            check = export_agent(path, out)
            self.assertLess(check['policy'], 1e-4)
            self.assertIsNone(check['chooser'])
            agent = NativeAgent(out)
            self.assertEqual((agent.format, agent.modules), (2, 'policy:1'))
            self.assertEqual((agent.width, agent.actions), (OBS_DIM + 12, 45))
            self.assertEqual((agent.frame_skip, agent.history, agent.delay), (1, 2, 3))
            self.assertEqual(agent.character, 1)  # ayu
            self.assertEqual(agent.name, os.path.basename(folder))
            views = sample_views(agent.width, 64, seed=5)
            np.testing.assert_allclose(agent.log_probs(views), torch_log_probs(model.policy, views),
                                       atol=1e-4)
            agent.close()

    def test_efz_policy(self):
        self.check(True)

    def test_mlp_policy(self):
        self.check(False)

    def test_refuses_what_isnt_one(self):
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, 'x.efzagent')
            with open(path, 'wb') as f:
                f.write(b'not an agent')
            with self.assertRaisesRegex(RuntimeError, 'not an agent file'):
                NativeAgent(path)


def rewrite(path, fmt=None, keys=None):
    """An agent file's format and header keys changed (keys: {key: value, None to drop})."""
    with open(path, 'rb') as f:
        data = f.read()
    old_fmt, size = struct.unpack_from('<II', data, 8)
    lines = [l for l in data[16:16 + size].decode().split('\n') if l]
    kv = dict(l.split('=', 1) for l in lines)
    for k, v in (keys or {}).items():
        if v is None:
            kv.pop(k, None)
        else:
            kv[k] = v
    text = ''.join(f'{k}={v}\n' for k, v in kv.items()).encode()
    with open(path, 'wb') as f:
        f.write(data[:8] + struct.pack('<II', old_fmt if fmt is None else fmt, len(text)) + text +
                data[16 + size:])


def random_routes(rng, starters, per=16, delay=5, victims=('mai', 'akane'), marks_to=()):
    """Routes of random actions for the starters (and some for none of them), each with a
    damage and join points (at random steps, of the moves in marks_to); half landed on
    the first victim, kept for it, half on the second."""
    library = []
    for starter in list(starters) + [9999]:
        for k in range(per):
            n = int(rng.integers(delay + 1, 160))
            acts = np.where(rng.random(n) < 0.6, rng.integers(0, 45, n), 0)
            marks = [[0, int(starter), 0.0, 0]]
            for move in marks_to:
                if rng.random() < 0.5 and n > 8:
                    marks.append([int(rng.integers(2, n - 1)), int(move),
                                  float(rng.integers(0, 2000)) / 10, int(rng.integers(1, 5))])
            marks = [marks[0]] + sorted(marks[1:])
            library.append(dict(starter=starter, actions=acts.astype(np.int64),
                                opponent=victims[k % 2], damage=float(rng.integers(100, 4000)),
                                kept_for='victim' if k % 3 else 'overall', marks=marks))
    return library


def fake_chooser(model, routes, path, seed=0, hidden=16):
    """A chooser.pt as combo_net.py train-chooser saves one: a copy of the agent's features
    (changed a little) and a head of random weights, for `routes` combos."""
    import copy
    th.manual_seed(seed)
    ext = copy.deepcopy(model.policy.pi_features_extractor)
    with th.no_grad():
        for p in ext.parameters():
            p.add_(th.randn_like(p) * 0.1)
    dim = ext.features_dim
    head = th.nn.Sequential(th.nn.Linear(dim, hidden), th.nn.ReLU(), th.nn.Linear(hidden, hidden),
                            th.nn.ReLU(), th.nn.Linear(hidden, len(routes) + 1))
    with th.no_grad():
        head[4].weight.mul_(3)
    state = {f'features.{k}': v for k, v in ext.state_dict().items()}
    state.update({f'head.{k}': v for k, v in head.state_dict().items()})
    th.save(dict(routes=len(routes), hidden=hidden, state=state), path)

    def values(views):
        with th.no_grad():
            return head(ext(th.as_tensor(np.asarray(views, np.float32)))).numpy() * 1000
    return values


class FileFormat(unittest.TestCase):
    def test_header(self):
        # What it is made of and where it came from.
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, version='v7', check=False)
            fmt, keys, tensors = read_header(out)
            self.assertEqual(fmt, 2)
            self.assertEqual(keys['modules'], 'policy:1')
            self.assertEqual(keys['version'], 'v7')
            self.assertEqual(keys['source.model'], f'model.zip sha256:{sha256(path)}')
            self.assertTrue(keys['exporter'].startswith('efz_env.export'))
            self.assertIn('action.weight', tensors)
            agent = NativeAgent(out)
            self.assertEqual(agent.version, 'v7')
            agent.close()

    def test_format_1_read_and_modules_checked(self):
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False)
            rewrite(out, fmt=1, keys={'modules': None})
            agent = NativeAgent(out)
            self.assertEqual((agent.format, agent.modules), (1, 'policy:1'))
            agent.close()
            rewrite(out, fmt=2, keys={'modules': 'policy:1,oki:1'})
            with self.assertRaisesRegex(RuntimeError, 'oki:1.*a newer game'):
                NativeAgent(out)
            rewrite(out, keys={'modules': 'policy:3'})
            with self.assertRaisesRegex(RuntimeError, 'policy:3'):
                NativeAgent(out)
            rewrite(out, fmt=3, keys={'modules': 'policy:1'})
            with self.assertRaisesRegex(RuntimeError, 'format 3'):
                NativeAgent(out)


class Chooser(unittest.TestCase):
    """A chooser in the file: what it says is the chooser's, and its pick combo_net.py's
    NetPlanner's (the routes of the starter, those long enough from the offset, the first
    per_start; the one it says deals the most, if 200 HP more than its own play)."""

    def test_same_values_and_picks(self):
        rng = np.random.default_rng(3)
        with tempfile.TemporaryDirectory() as folder:
            path, model = make_model(folder, history=4, delay=5, seed=1)
            routes = random_routes(rng, [3, 7, 11], per=20)
            chooser = os.path.join(folder, 'chooser.pt')
            values = fake_chooser(model, routes, chooser)
            out = os.path.join(folder, 'agent.efzagent')
            check = export_agent(path, out, library=routes, chooser=chooser)
            self.assertLess(check['chooser'], 0.05)
            agent = NativeAgent(out)
            self.assertTrue(agent.chooser)
            self.assertEqual(agent.modules, 'policy:1,routes:1,chooser:1')
            from efz_env.vec import character_names
            names = character_names()
            views = sample_views(agent.width, 200, seed=8)
            views[:, 66] = rng.choice([names.index('mai'), names.index('akane'), 3], len(views))
            theirs = values(views)
            picks = 0
            for v, want in zip(views, theirs):
                starter = int(rng.choice([3, 7, 11, 5]))
                offset = int(rng.integers(0, 40))
                got, said = agent.choose(v, starter, offset)
                np.testing.assert_allclose(said, want, atol=0.05)
                # (kept per victim: those landed on the opponent it sees first)
                victim = names[int(round(float(v[66])))]
                order = [k for k, m in enumerate(routes) if m['starter'] == starter]
                order = ([k for k in order if routes[k]['opponent'] == victim] +
                         [k for k in order if routes[k]['opponent'] != victim])
                pool = [k for k in order if len(routes[k]['actions']) > offset][:12]
                best = max(pool, key=lambda k: (said[k], -k)) if pool else None
                expect = best if best is not None and said[best] > said[-1] + 200 else None
                self.assertEqual(got, expect)
                picks += got is not None
            self.assertGreater(picks, 10)
            agent.close()

    def test_refuses_another_librarys(self):
        rng = np.random.default_rng(4)
        with tempfile.TemporaryDirectory() as folder:
            path, model = make_model(folder, history=4, delay=5, seed=1)
            routes = random_routes(rng, [3], per=8)
            chooser = os.path.join(folder, 'chooser.pt')
            fake_chooser(model, routes[:-1], chooser)
            with self.assertRaisesRegex(ValueError, 'library'):
                export_agent(path, os.path.join(folder, 'a.efzagent'), library=routes,
                             chooser=chooser)


def write_library(path, rng, starters, per=10):
    """A combo library as combo_library.py writes one (meta, inputs{k}: control bytes),
    with its join points beside it; the combos as load_routes reads them."""
    from efz_env.export import load_routes
    meta, arrays, marks = [], {}, {}
    k = 0
    for starter in starters:
        for j in range(per):
            n = int(rng.integers(10, 90))
            arrays[f'inputs{k}'] = rng.choice([0, 0x01, 0x02, 0x10, 0x20, 0x40], n).astype(np.uint8)
            meta.append(dict(starter=int(starter), damage=float(rng.integers(100, 3000)), prev=0,
                             opponent='mai' if j % 2 else 'akane', kept_for='overall',
                             id=k, side=0, start=0, end=n))
            marks[str(k)] = [[0, int(starter), 0.0, 0]] + (
                [[int(rng.integers(3, n - 1)), int(rng.choice(starters)), 150.0, 2]] if j % 2 else [])
            k += 1
    np.savez(path, meta=json.dumps(meta), **arrays)
    with open(os.path.splitext(path)[0] + '.marks.json', 'w') as f:
        json.dump(marks, f)
    return load_routes(path)


class Pack(unittest.TestCase):
    """A pack in one file: its model, library, join points and chooser carried; its code,
    notes, launcher and the chooser's training record not needed; anything else stops the
    export unless dropped; where each part came from recorded."""

    def make(self, folder, extra=()):
        rng = np.random.default_rng(6)
        root = os.path.join(folder, 'src', 'tmp', 'round9')
        os.makedirs(os.path.join(root, 'agent-x'))
        path, model = make_model(os.path.join(root, 'agent-x'), history=4, delay=5, seed=2)
        os.rename(path, os.path.join(root, 'agent-x', 'avg.zip'))
        routes = write_library(os.path.join(root, 'lib.npz'), rng, [3, 7])
        os.makedirs(os.path.join(root, 'chooser9'))
        fake_chooser(model, routes, os.path.join(root, 'chooser9', 'chooser.pt'))
        files = {'tmp/round9/chooser9/combo_net.json': '{}', 'tmp/round9/README.md': 'notes',
                 'tmp/round9/play.sh': '#!/bin/sh', 'runs/human-ayu/combo_support.py': '#'}
        files.update(extra)
        pack = os.path.join(folder, 'efz-round9-pack.zip')
        with zipfile.ZipFile(pack, 'w') as z:
            for base, _, names in os.walk(os.path.join(folder, 'src')):
                for n in names:
                    full = os.path.join(base, n)
                    z.write(full, os.path.relpath(full, os.path.join(folder, 'src')).replace(os.sep, '/'))
            for n, text in files.items():
                z.writestr(n, text)
        return pack, routes

    def test_all_of_it(self):
        with tempfile.TemporaryDirectory() as folder:
            pack, routes = self.make(folder)
            out, check, fate = export_pack(pack, log=lambda *a: None)
            self.assertEqual(os.path.basename(out), 'agent-x-round9.efzagent')
            self.assertLess(check['policy'], 1e-4)
            self.assertLess(check['chooser'], 0.05)
            self.assertEqual(check['routes'], len(routes))
            self.assertGreater(check['pool'], len(routes))  # joined at their marks
            self.assertTrue(fate['tmp/round9/lib.marks.json'].startswith('in the file'))
            self.assertTrue(fate['tmp/round9/chooser9/chooser.pt'].startswith('in the file'))
            self.assertTrue(fate['runs/human-ayu/combo_support.py'].startswith('not needed'))
            _, keys, _ = read_header(out)
            self.assertEqual(keys['modules'], 'policy:1,routes:1,chooser:1')
            self.assertEqual(keys['version'], 'round9')
            self.assertEqual((keys['route_replan'], keys['route_per_start']), ('1', '24'))
            self.assertEqual(keys['source.pack'], f'efz-round9-pack.zip sha256:{sha256(pack)}')
            with zipfile.ZipFile(pack) as z:
                self.assertEqual(keys['source.chooser'], 'tmp/round9/chooser9/chooser.pt sha256:' +
                                 sha256(z.read('tmp/round9/chooser9/chooser.pt')))
            agent = NativeAgent(out)
            self.assertEqual((agent.replan, agent.chooser, agent.version), (True, True, 'round9'))
            agent.close()
            # Without its join points: planned once, as round 15's packs.
            out, _, _ = export_pack(pack, os.path.join(folder, 'once.efzagent'), drop=['marks'],
                                    check=False, log=lambda *a: None)
            _, keys, _ = read_header(out)
            self.assertEqual((keys['route_replan'], keys['route_per_start']), ('0', '12'))
            self.assertIn('marks', keys['dropped'])
            out, _, _ = export_pack(pack, os.path.join(folder, 'plain.efzagent'), drop=['routes'],
                                    check=False, log=lambda *a: None)
            self.assertEqual(read_header(out)[1]['modules'], 'policy:1')

    def test_its_manifest(self):
        # An agent.json (efz_env.modules's) says how it plays; a module of another kind
        # stops the export unless dropped, its files with it.
        with tempfile.TemporaryDirectory() as folder:
            manifest = dict(format=1, model='agent-x/avg.zip', modules=[
                dict(kind='routes', code='combo_support',
                     files=dict(library='lib.npz', chooser='chooser9/chooser.pt'),
                     options=dict(replan=False, per_start=10)),
                dict(kind='oki', code='okizeme', files=dict(model='bc.zip'), options={})])
            pack, _ = self.make(folder, extra={'tmp/round9/agent.json': json.dumps(manifest),
                                               'tmp/round9/bc.zip': 'x'})
            with self.assertRaisesRegex(ValueError, "'oki'"):
                export_pack(pack, check=False, log=lambda *a: None)
            out, _, fate = export_pack(pack, drop=['oki'], check=False, log=lambda *a: None)
            self.assertEqual(fate['tmp/round9/bc.zip'], 'left out (dropped)')
            self.assertTrue(fate['tmp/round9/agent.json'].startswith('not needed'))
            _, keys, _ = read_header(out)
            self.assertEqual(keys['modules'], 'policy:1,routes:1,chooser:1')
            self.assertEqual((keys['route_replan'], keys['route_per_start']), ('0', '10'))

    def test_what_it_cant_carry(self):
        with tempfile.TemporaryDirectory() as folder:
            pack, _ = self.make(folder, extra={'tmp/round9/okizeme.bin': 'x'})
            with self.assertRaisesRegex(ValueError, 'okizeme.bin'):
                export_pack(pack, check=False, log=lambda *a: None)
            out, _, fate = export_pack(pack, drop=['tmp/round9/okizeme.bin'], check=False,
                                       log=lambda *a: None)
            self.assertEqual(fate['tmp/round9/okizeme.bin'], 'left out (dropped)')
            self.assertIn('okizeme.bin', read_header(out)[1]['dropped'])


@unittest.skipIf(not DATA or not os.path.isdir(DATA or ''), 'no game data: set EFZ_DATA')
class PlaysAsTheModel(unittest.TestCase):
    def play(self, frame_skip):
        # The exported agent beside efz_env.agent.Agent, both choosing their likeliest
        # action, on the views of a match against the CPU that the exported one plays,
        # stepped as play.py's HumanMatch steps an agent: the same decisions.
        from efz_env import EfzVecEnv
        from efz_env.agent import Agent
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=4, delay=5, frame_skip=frame_skip, seed=2)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False)
            native = NativeAgent(out, deterministic=True)
            agent = Agent(path, deterministic=True)
            env = EfzVecEnv(DATA, 1, num_threads=1, frame_skip=1, skip_noninteractive=False,
                            autoreset='disabled', max_frames=0)
            env.set_matches(chars=('ayu', 'mai'), stage=0, cpu=(False, True))
            names = env.observation_names
            intro, over = names.index('intro'), names.index('round_over')
            env.reset(seed=1)
            native.reset()
            agent.reset()
            controls = np.zeros((1, 2), np.uint8)
            held, decisions = 0, 0
            for _ in range(1500):
                obs = env.obs[0, 0].copy()
                actionable = obs[intro] == 0 and obs[over] == 0
                controls[0, 0] = native.step(obs, actionable)
                if held == 0 and actionable:
                    self.assertEqual(native.last_action, agent(obs))
                    held, decisions = frame_skip, decisions + 1
                held = max(0, held - 1)
                _, _, term, trunc, _ = env.step(controls)
                if term[0] or trunc[0]:
                    break
            self.assertGreater(decisions, 1500 // frame_skip // 2)
            env.close()
            native.close()

    def test_external_inputs_update_what_the_agent_remembers(self):
        from efz_env.agent import Agent
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=4, delay=5, frame_skip=1, seed=2)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False)
            native = NativeAgent(out, deterministic=True)
            reference = Agent(path, deterministic=True)
            rng = np.random.default_rng(19)
            for _ in range(200):
                obs = rng.normal(size=168).astype(np.float32)
                obs[[18, 50, 34, 66]] = 0
                native.step(obs)
                self.assertEqual(native.last_action, reference.decide(obs[None])[0])
                actual = rng.choice(reference.table.table)
                reference.observe([actual])
                native.played(actual)
            native.close()

    def test_every_frame(self):
        self.play(1)

    def test_frame_skip(self):
        self.play(3)


RUNS = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),
                    'runs', 'human-ayu')


@unittest.skipIf(not DATA or not os.path.isdir(DATA or ''), 'no game data: set EFZ_DATA')
class PlansAsRedteam(unittest.TestCase):
    """At each hit of a match, the game's planner (efz_env_agent_plan) and redteam.py's, as
    combo_support.py's _live_worker runs it for play.py --assist, on the same game: the
    same routes tried, the same damage from each, the same choice, the same view expected;
    and the game left as it was."""

    HISTORY, DELAY = 4, 5

    def script(self, f):
        return 0x10 if f % 7 == 0 else 0x01  # forward, and A now and then

    def hits(self, env, frames=2400, again=False):
        """The match played by the script: at each of player 1's hits (its combo counter
        from 0; again: also each new move's hit in a combo), the frame, the state, the
        starter, its input history and whether it is a combo's first."""
        from efz_env.history import InputHistory
        env.reset(seed=4)
        hist = InputHistory((1,), self.HISTORY)
        controls = np.zeros((1, 2), np.uint8)
        out, prev_hits, planned = [], 0, None
        for f in range(frames):
            obs = env.obs[0, 0].copy()
            hits = int(round(float(obs[30]) * 30))
            move = int(round(float(obs[18])))
            if hits == 0:
                planned = None
            if (hits > 0 and prev_hits == 0) or (again and hits > prev_hits and move != planned):
                out.append(dict(frame=f, state=env.save_state(0), starter=move,
                                hist=hist.buf[0].copy(), prev=int(hist.prev[0]), obs=obs,
                                first=prev_hits == 0))
                planned = move
            prev_hits = hits
            controls[0, 0] = self.script(f)
            hist.push(controls[:, 0])
            _, _, term, trunc, _ = env.step(controls)
            if term[0] or trunc[0]:
                break
        return out

    def test_same_plans(self):
        self.same_plans()

    def test_same_plans_by_ending(self):
        """The same with a knockdown at a combo's end worth HP (redteam.Planner's ending,
        the file's route_ending): the copies' victim recovering in the air when it can."""
        import inspect
        sys.path.insert(0, RUNS)
        try:
            import redteam
        except ImportError as e:
            self.skipTest(f'runs/human-ayu: {e}')
        if 'ending' not in inspect.signature(redteam.Planner).parameters:
            self.skipTest("runs/human-ayu's redteam.py plans by damage alone")
        self.same_plans(ending=3000)

    def same_plans(self, ending=0):
        sys.path.insert(0, RUNS)
        try:
            import redteam
            from combo_support import sampler
        except ImportError as e:
            self.skipTest(f'runs/human-ayu: {e}')
        from stable_baselines3 import PPO
        from efz_env import ActionTable, EfzVecEnv
        from efz_env.actions import BACK
        from efz_env.history import InputHistory
        table = ActionTable().table
        env = EfzVecEnv(DATA, 1, num_threads=1, frame_skip=1, skip_noninteractive=False,
                        autoreset='disabled', max_frames=0)
        env.set_matches(chars=('ayu', 'mai'), stage=0, cpu=(False, False))
        hits = self.hits(env)
        self.assertGreater(len(hits), 2)
        # A library of random routes for the starters seen, and some for none of them; half
        # landed on mai, kept for that victim (theirs first), half on akane.
        rng = np.random.default_rng(9)
        library = []
        for starter in sorted({h['starter'] for h in hits}) + [9999]:
            for k in range(16):
                n = int(rng.integers(self.DELAY + 1, 160))
                acts = np.where(rng.random(n) < 0.6, rng.integers(0, 45, n), 0)
                library.append(dict(starter=starter, actions=acts.astype(np.int64),
                                    opponent='mai' if k % 2 else 'akane',
                                    kept_for='victim' if k % 3 else 'overall'))
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False, library=library, ending=ending)
            native = NativeAgent(out, deterministic=True)
            self.assertEqual(native.routes, len(library))
            model = PPO.load(path, device='cpu')
            planner = redteam.Planner(DATA, library, model, per_start=12, history=self.HISTORY,
                                      **(dict(ending=ending) if ending else {}))
            policy = sampler(model, deterministic=True)
            sim = planner.sim
            pre = np.zeros((sim.num_envs, 2), np.uint8)
            index = {id(m): i for i, m in enumerate(library)}
            compared = routes_chosen = 0
            for h in hits[:8]:
                env.load_state(0, h['state'])
                actions = rng.integers(0, 45, self.DELAY)
                hist = InputHistory((1,), self.HISTORY)
                hist.buf[0], hist.prev[0] = h['hist'], h['prev']
                for a in actions:
                    hist.push(table[np.array([a])])
                mine = native.plan(env, 0, 0, h['starter'], actions, hist.buf[0], int(hist.prev[0]))
                self.assertEqual(env.save_state(0), h['state'])  # the game as it was
                # _live_worker's steps, then the planner's.
                sim.load_state(0, h['state'])
                seen = [sim.obs[0, 0].copy()]
                for a in actions:
                    pre[0, 0], pre[0, 1] = table[a], BACK
                    seen.insert(0, sim.step(pre)[0][0, 0].copy())
                chosen, best, own = planner.plan(sim.save_state(0), 0, h['starter'],
                                                 hist.buf[0].copy(), int(hist.prev[0]),
                                                 offset=self.DELAY, seen=np.stack(seen),
                                                 policy=policy)
                theirs = planner.last
                self.assertEqual(mine['outcome'], 'planned')
                self.assertEqual(mine['tried'],
                                 [(index[id(m)], 0) for m in theirs['picked']] + [('own', 0)])
                np.testing.assert_array_equal(mine['dealt'], theirs['dealt'].astype(np.float32))
                np.testing.assert_array_equal(mine['expected'][1:], seen[0][1:])
                want = None if chosen is None else next(
                    j for j, m in enumerate(theirs['picked'])
                    if np.array_equal(m['actions'][self.DELAY:], chosen))
                self.assertEqual(mine['chosen'], want)
                compared += 1
                routes_chosen += want is not None
            self.assertGreater(compared, 2)
            if ending:  # the endings told apart, and a choice of them made by it somewhere
                self.assertEqual(planner.endings['plans'], compared)
                self.assertGreater(planner.endings['changed'], 0, planner.endings)
            native.close()
        env.close()

    def test_a_plan_out_of_time_settles(self):
        """efz_env_agent_plan_budget: a plan that may not take the work it needs is chosen
        from the options played by then (its own play first: what it goes on with), each
        worth what the whole plan found it worth; dropped whole if so asked, or if not
        even that one was played; and with no limit again it is the whole plan."""
        from efz_env import EfzVecEnv
        from efz_env.history import InputHistory
        from efz_env import ActionTable
        table = ActionTable().table
        env = EfzVecEnv(DATA, 1, num_threads=1, frame_skip=1, skip_noninteractive=False,
                        autoreset='disabled', max_frames=0)
        env.set_matches(chars=('ayu', 'mai'), stage=0, cpu=(False, False))
        hits = self.hits(env)
        rng = np.random.default_rng(9)
        library = random_routes(rng, sorted({h['starter'] for h in hits}), per=12,
                                delay=self.DELAY)
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False, library=library)
            native = NativeAgent(out, deterministic=True)
            settled = 0
            for h in hits[:8]:
                env.load_state(0, h['state'])
                actions = rng.integers(0, 45, self.DELAY)
                hist = InputHistory((1,), self.HISTORY)
                hist.buf[0], hist.prev[0] = h['hist'], h['prev']
                for a in actions:
                    hist.push(table[np.array([a])])
                args = (env, 0, 0, h['starter'], actions, hist.buf[0], int(hist.prev[0]))
                native.plan_budget(0)
                whole = native.plan(*args)
                self.assertEqual(whole['outcome'], 'planned')
                if len(whole['tried']) < 3:
                    continue
                own = float(whole['dealt'][-1])
                native.plan_budget(whole['frames'] // 2, settle=True, own=1)
                part = native.plan(*args)
                self.assertEqual(env.save_state(0), h['state'])
                self.assertEqual(part['outcome'], 'settled')
                self.assertEqual(part['tried'], whole['tried'])
                self.assertLess(part['frames'], whole['frames'])
                if part['chosen'] is not None:  # a route played to its end, worth more than its own play
                    j = part['chosen']
                    self.assertEqual(float(part['dealt'][j]), float(whole['dealt'][j]))
                    self.assertGreater(float(part['dealt'][j]), own)
                self.assertEqual(float(part['dealt'][-1]), own)  # its own play was played first
                settled += 1
                native.plan_budget(whole['frames'] // 2, settle=False, own=1)
                self.assertEqual(native.plan(*args)['outcome'], 'none')
                native.plan_budget(self.DELAY + 1, settle=True, own=1)
                self.assertEqual(native.plan(*args)['outcome'], 'none')
                native.plan_budget(0)
                again = native.plan(*args)
                self.assertEqual((again['outcome'], again['chosen']), ('planned', whole['chosen']))
                np.testing.assert_array_equal(again['dealt'], whole['dealt'])
            self.assertGreater(settled, 1)
            native.close()
        env.close()

    def test_a_settled_plan_lets_go_of_a_route_that_deals_nothing(self):
        """A plan chosen from the options played by its due time takes a route only if it
        still deals something there (or more than its own play, where that was played):
        the rest of the route it is on, played first and dealing nothing (a combo's last
        hit: what the recording went on to press), is let go for its own play. Held on to,
        it kept the okizeme from being planned until the combo counter cleared."""
        from efz_env import ActionTable, EfzVecEnv
        from efz_env.history import InputHistory
        actions_of = ActionTable()
        table = actions_of.table
        idle = next(k for k, a in enumerate(actions_of.actions) if a == (5, ''))
        env = EfzVecEnv(DATA, 1, num_threads=1, frame_skip=1, skip_noninteractive=False,
                        autoreset='disabled', max_frames=0)
        env.set_matches(chars=('ayu', 'mai'), stage=0, cpu=(False, False))
        hits = self.hits(env, again=True)
        starters = sorted({h['starter'] for h in hits})
        rng = np.random.default_rng(13)
        library = random_routes(rng, starters, per=12, delay=self.DELAY, marks_to=starters)
        for route in library:  # routes that press nothing: none deals more than the hit's own
            route['actions'] = np.full_like(route['actions'], idle)
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False, library=library, replan=True)
            native = NativeAgent(out, deterministic=True)
            let_go = settled = 0
            for h in hits[:16]:
                env.load_state(0, h['state'])
                actions = np.full(self.DELAY, idle)
                hist = InputHistory((1,), self.HISTORY)
                hist.buf[0], hist.prev[0] = h['hist'], h['prev']
                for a in actions:
                    hist.push(table[np.array([a])])
                args = (env, 0, 0, h['starter'], actions, hist.buf[0], int(hist.prev[0]))
                extra = np.full(60, idle)  # the rest of a route that presses nothing more
                native.plan_budget(0)
                whole = native.plan(*args, extra=extra)
                if whole['outcome'] != 'planned' or len(whole['tried']) < 4:
                    continue
                kept = whole['tried'].index(('extra', 0))
                for share in (8, 4, 2):
                    native.plan_budget(max(self.DELAY + 2, whole['frames'] // share), settle=True, own=1)
                    part = native.plan(*args, extra=extra)
                    if part['outcome'] != 'settled':
                        continue
                    settled += 1
                    j = part['chosen']
                    if j is not None:  # only a route that deals something from here
                        self.assertGreater(float(part['dealt'][j]), 0.0)
                    if float(whole['dealt'][kept]) == 0:  # (played first: always among them)
                        self.assertIsNone(j)
                        let_go += 1
            native.plan_budget(0)
            self.assertGreater(settled, 2)
            self.assertGreater(let_go, 0, 'no settled plan whose kept route dealt nothing')
            native.close()
        env.close()

    def test_context_routes_keep_a_legacy_option_and_retrieve_the_closest(self):
        from pathlib import Path
        from efz_env import EfzVecEnv
        from efz_env.export import _tensor, read_agent
        env = EfzVecEnv(DATA, 1, num_threads=1, frame_skip=1, skip_noninteractive=False,
                        autoreset='disabled', max_frames=0)
        self.addCleanup(env.close)
        env.set_matches(chars=('ayu', 'mai'), stage=0, cpu=(False, False))
        hit = self.hits(env)[0]
        env.load_state(0, hit['state'])
        args = (env, 0, 0, hit['starter'], [0] * self.DELAY, hit['hist'], hit['prev'])
        with tempfile.TemporaryDirectory() as folder:
            model, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY)
            path = Path(folder) / 'routes.efzagent'
            lib = random_routes(np.random.default_rng(42), [hit['starter']], per=6,
                                delay=self.DELAY, victims=('mai', 'mai'))
            export_agent(model, path, check=False, library=lib, replan=True, per_start=2)
            base = NativeAgent(path)
            old = base.plan(*args)
            base.close()
            self.assertEqual(len(old['tried']), 3)
            _, _, tensors = read_agent(path)
            ids = tensors['routes.pool.route']
            row = next(i for i, k in enumerate(ids) if lib[k]['starter'] == hit['starter']
                       and (k, 0) not in old['tried'])
            features = [4, 14, 46, 16, 48, 45, 10, 11, 9, 31, 18, 50, 19, 23]
            context = np.full((len(ids), len(features) + 1), 1000., np.float32)
            context[:, -1] = 0
            context[row, :-1] = old['expected'][features]
            rewrite(path, keys={'modules': 'policy:1,routes:2', 'route_context_keep': '1',
                                'source.route_records': 'matches.csv sha256:example'})
            with self.assertRaisesRegex(RuntimeError, 'route contexts'):
                NativeAgent(path)
            data = path.read_bytes()
            offset = 16 + struct.unpack_from('<I', data, 12)[0]
            count, = struct.unpack_from('<I', data, offset)

            def write_context(rows):
                path.write_bytes(data[:offset] + struct.pack('<I', count + 1) + data[offset+4:] +
                                 _tensor('routes.pool.context', rows))

            write_context(context[:-1])
            with self.assertRaisesRegex(RuntimeError, 'invalid recorded route contexts'):
                NativeAgent(path)
            write_context(context)
            carried = Path(folder) / 'carried.efzagent'
            export_agent(model, carried, check=False, parts_from=path)
            for candidate in (path, carried):
                agent = NativeAgent(candidate)
                self.assertEqual(agent.modules, 'policy:1,routes:2')
                self.assertEqual(read_header(candidate)[1]['source.route_records'],
                                 'matches.csv sha256:example')
                self.assertEqual(agent.plan(*args)['tried'],
                                 [old['tried'][0], (ids[row], 0), ('own', 0)])
                agent.close()
            rewrite(path, keys={'modules': 'policy:1,routes:1'})
            with self.assertRaisesRegex(RuntimeError, 'route contexts'):
                NativeAgent(path)

    def test_a_route_from_the_step_after_the_hit(self):
        """route_confirm: a file's routes begin that many steps after its hit instead of
        its delay (an opponent's setting: export_agent's confirm). Played from a hit, the
        plan it makes is the one efz_env_agent_plan makes from the inputs it played until
        then, and the route's first input is played on the step the plan is for; with
        confirm the agent's delay it is the file without the setting."""
        from efz_env import ActionTable, EfzVecEnv
        from efz_env.actions import BACK
        from efz_env.history import InputHistory
        table = ActionTable().table
        env = EfzVecEnv(DATA, 1, num_threads=1, frame_skip=1, skip_noninteractive=False,
                        autoreset='disabled', max_frames=0)
        env.set_matches(chars=('ayu', 'mai'), stage=0, cpu=(False, False))
        hits = self.hits(env)
        rng = np.random.default_rng(9)
        library = random_routes(rng, sorted({h['starter'] for h in hits}), per=12, delay=self.DELAY)
        steps = self.DELAY + 6

        def played(path, h):
            """The agent's actions and control bytes from the hit, the opponent holding back."""
            native = NativeAgent(path, deterministic=True)
            env.load_state(0, h['state'])
            native.attach(env, 0, 0, seed=0)
            actions, controls = [], np.zeros((1, 2), np.uint8)
            for _ in range(steps):
                controls[0] = native.step(env.obs[0, 0].copy(), True), BACK
                actions.append(native.last_action)
                env.step(controls)
            stats = native.stats()
            native.attach(None)
            native.close()
            return actions, stats

        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            files = {}
            for name, confirm in (('plain', None), ('whole', self.DELAY), ('one', 1), ('three', 3)):
                files[name] = os.path.join(folder, name + '.efzagent')
                export_agent(path, files[name], check=False, library=library, confirm=confirm)
            self.assertNotIn('route_confirm', read_header(files['plain'])[1])
            self.assertEqual(read_header(files['one'])[1]['route_confirm'], '1')
            with self.assertRaises(ValueError):
                export_agent(path, files['plain'] + '.bad', check=False, library=library,
                             confirm=self.DELAY + 1)
            with self.assertRaises(ValueError):  # (a file without routes)
                export_agent(path, files['plain'] + '.bad', check=False, confirm=1)
            routed = dict(plain=0, one=0, three=0)
            for h in hits[:10]:
                acts = {name: played(files[name], h) for name in files}
                self.assertEqual(acts['whole'][0], acts['plain'][0])
                for name, lead in (('plain', self.DELAY), ('one', 1), ('three', 3)):
                    mine, stats = acts[name]
                    self.assertGreaterEqual(stats['route_plans'], 1, name)
                    # The plan from the inputs it played until its route was to begin.
                    hist = InputHistory((1,), self.HISTORY)
                    for a in mine[:lead]:
                        hist.push(table[np.array([a])])
                    env.load_state(0, h['state'])
                    ref = NativeAgent(files[name], deterministic=True)
                    plan = ref.plan(env, 0, 0, h['starter'], np.array(mine[:lead]), hist.buf[0],
                                    int(hist.prev[0]))
                    ref.close()
                    self.assertEqual(plan['outcome'], 'planned')
                    if plan['chosen'] is None:
                        continue
                    k, at = plan['tried'][plan['chosen']]
                    self.assertEqual(mine[lead], int(library[k]['actions'][at + lead]), (name, h['frame']))
                    routed[name] += 1
            for name, n in routed.items():
                self.assertGreater(n, 0, name)
        env.close()

    def test_same_replans(self):
        """Round 15b's planner, planning again at each new move's hit: the routes joined
        where that move hit in them (their marks), the rest of the route it is on one more
        option (extra), a plan made late (the routes that much further in)."""
        import inspect
        sys.path.insert(0, RUNS)
        try:
            import redteam
            from combo_support import sampler
        except ImportError as e:
            self.skipTest(f'runs/human-ayu: {e}')
        if 'replan' not in inspect.signature(redteam.Planner).parameters:
            self.skipTest("runs/human-ayu's redteam.py plans once (round 15b's replanning isn't "
                          "in this checkout)")
        from stable_baselines3 import PPO
        from efz_env import ActionTable, EfzVecEnv
        from efz_env.actions import BACK
        from efz_env.export import replan_pool
        from efz_env.history import InputHistory
        table = ActionTable().table
        env = EfzVecEnv(DATA, 1, num_threads=1, frame_skip=1, skip_noninteractive=False,
                        autoreset='disabled', max_frames=0)
        env.set_matches(chars=('ayu', 'mai'), stage=0, cpu=(False, False))
        hits = self.hits(env, again=True)
        starters = sorted({h['starter'] for h in hits})
        rng = np.random.default_rng(11)
        library = random_routes(rng, starters, per=12, delay=self.DELAY, marks_to=starters)
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False, library=library, replan=True)
            native = NativeAgent(out, deterministic=True)
            model = PPO.load(path, device='cpu')
            planner = redteam.Planner(DATA, library, model, per_start=24, history=self.HISTORY,
                                      replan=True)
            mine_pool = replan_pool(library)
            self.assertEqual(native.pool, sum(len(v) for v in mine_pool.values()))
            for starter, entries in planner.by_starter.items():
                self.assertEqual([(m['actions'].tobytes(), m.get('joined', 0)) for m in entries],
                                 [(library[k]['actions'][at:].tobytes(), at)
                                  for k, at, _ in mine_pool[starter]])
            policy = sampler(model, deterministic=True)
            sim = planner.sim
            pre = np.zeros((sim.num_envs, 2), np.uint8)
            compared = 0
            for n, h in enumerate(hits[:12]):
                late = 2 if n % 3 == 2 else 0
                extra = None if h['first'] else rng.integers(0, 45, int(rng.integers(10, 80)))
                env.load_state(0, h['state'])
                actions = rng.integers(0, 45, self.DELAY)
                hist = InputHistory((1,), self.HISTORY)
                hist.buf[0], hist.prev[0] = h['hist'], h['prev']
                for a in actions:
                    hist.push(table[np.array([a])])
                mine = native.plan(env, 0, 0, h['starter'], actions, hist.buf[0],
                                   int(hist.prev[0]), late=late, extra=extra)
                sim.load_state(0, h['state'])
                seen = [sim.obs[0, 0].copy()]
                for a in actions:
                    pre[0, 0], pre[0, 1] = table[a], BACK
                    seen.insert(0, sim.step(pre)[0][0, 0].copy())
                offset = self.DELAY + late
                chosen, _, _ = planner.plan(sim.save_state(0), 0, h['starter'],
                                            hist.buf[0].copy(), int(hist.prev[0]),
                                            offset=offset, seen=np.stack(seen), policy=policy,
                                            extra=extra)
                theirs = planner.last
                self.assertEqual(mine['outcome'], 'planned')
                got = [library[k]['actions'][at:].tobytes() for k, at in mine['tried']
                       if k not in ('own', 'extra')]
                self.assertEqual(got, [m['actions'].tobytes() for m in theirs['picked']])
                dealt = list(theirs['dealt'][:-1]) + ([theirs['kept']] if extra is not None else [])
                np.testing.assert_array_equal(mine['dealt'],
                                              np.array(dealt + [theirs['dealt'][-1]], np.float32))
                if chosen is None:
                    self.assertIsNone(mine['chosen'])
                else:
                    k, at = mine['tried'][mine['chosen']]
                    np.testing.assert_array_equal(
                        extra if k == 'extra' else library[k]['actions'][at + offset:], chosen)
                compared += 1
            self.assertGreater(compared, 4)
            native.close()
        env.close()


@unittest.skipIf(not DATA or not os.path.isdir(DATA or ''), 'no game data: set EFZ_DATA')
class OkizemeAsOkiplan(unittest.TestCase):
    """The game's planned okizeme (port/agent/mix.h: the module okiplan:1) against
    runs/human-ayu/okiplan.py: the same counts of the opponent from the same views, and at
    a knockdown the same options, worth against each answer, and mix."""

    HISTORY, DELAY = 4, 5

    def setUp(self):
        sys.path.insert(0, RUNS)
        if not os.path.exists(os.path.join(RUNS, 'motions.json')):  # (made on each machine)
            self.skipTest('no runs/human-ayu/motions.json: python runs/human-ayu/motions.py '
                          'makes it')
        try:
            import okiplan
            import oki_library
            self.okiplan, self.answers = okiplan, oki_library.answers()
        except ImportError as e:
            self.skipTest(f'runs/human-ayu: {e}')
        if not hasattr(okiplan.OkiPlanner, 'wake_schedule'):
            self.skipTest("runs/human-ayu's okiplan.py has no scheduled reversal")

    def match(self, steps, seed=0, envs=8):
        """Random play, ayu against mai: yields (the environment, its views) a step."""
        from efz_env import ActionTable, EfzVecEnv
        table = ActionTable()
        env = EfzVecEnv(DATA, envs, frame_skip=1, rounds_to_win=2, max_frames=0, seed=3,
                        autoreset='disabled', skip_noninteractive=False)
        env.set_matches(chars=('ayu', 'mai'))
        obs = env.reset()
        rng = np.random.default_rng(seed)
        a = np.zeros((envs, 2), np.uint8)
        try:
            for _ in range(steps):
                a[:, 0] = table.table[rng.integers(len(table), size=envs)]
                a[:, 1] = table.table[rng.integers(len(table), size=envs)]
                obs, _, term, trunc, _ = env.step(a)
                yield env, obs, term | trunc
        finally:
            env.close()

    def library(self, air, rng):
        """Entries of every kind that can be played from a knockdown wherever it is."""
        lib = []
        for k, cls in enumerate(['ground low', 'jump high', 'fly high', 'throw', 'ground mid',
                                 'dash high', 'ground low', 'jump high']):
            n = 110 + 3 * k
            lib.append(dict(actions=rng.integers(0, 45, n).astype(np.int64),
                            dist=np.full(n, 20 * k, np.int16), air=np.full(n, air), rise=85 + k,
                            move_at=84, cls=cls, opponent='mai' if k % 2 else 'akane',
                            corner=bool(k % 3 == 0)))
        lib.append(dict(lib[0], opponent='mai'))  # (the same inputs: tried once)
        return lib

    def test_the_same_counts(self):
        from efz_env.memory import K, Memory
        names = ['w_n', 'w_move', 'w_inv', 'w_jump', 'w_back', 'p_n', 'p_move', 'p_inv',
                 'p_jump', 'p_back', 'g_n', 'g_crouch']
        from efz_env.vec import character_names
        chars = character_names()
        inv = {str(chars.index(c)): acts for c, acts in self.answers['invincible'].items()}
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            lib = self.library(False, np.random.default_rng(1))
            export_agent(path, out, check=False, okiplan=dict(library=lib, answers=self.answers))
            native = NativeAgent(out)
            self.assertEqual(native.oki, len(lib))
            self.assertIn('okiplan:1', native.modules)
            memory = Memory(1, invincible=inv)
            native.counts(mode=1)
            seen = 0
            for step, (env, obs, over) in enumerate(self.match(9000, envs=1)):
                view = obs[0, 0]
                memory.update(view[None])
                mine, shares = native.counts(view)
                if step % 250 == 0 or over[0]:
                    theirs = np.array([memory.c[0, K[n]] for n in names])
                    np.testing.assert_array_equal(mine, theirs, err_msg=f'step {step}')
                    np.testing.assert_allclose(shares, self.okiplan.belief(memory.c[0], 6.0, 6.0),
                                               rtol=1e-12)
                    seen = max(seen, int((theirs > 0).sum()))
                if over[0]:
                    break
            self.assertGreaterEqual(seen, 6, 'too little happened in the match to tell')
            memory.end(np.array([True]), new_set=np.array([False]))  # the same opponent again
            mine, _ = native.counts(mode=2)
            np.testing.assert_allclose(mine, [memory.c[0, K[n]] for n in names], rtol=1e-6)
            native.close()

    def test_played_in_a_match(self):
        """The game's player with its planner, in a match (NativeAgent.attach): at its
        opponent's knockdowns plans are asked for and made from where the game then is
        (none elsewhere), and what is drawn is played."""
        from efz_env import ActionTable, EfzVecEnv
        table = ActionTable()
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            lib = self.library(False, np.random.default_rng(2)) + \
                self.library(True, np.random.default_rng(3))
            export_agent(path, out, check=False,
                         okiplan=dict(library=lib, answers=self.answers, per_plan=3, window=20,
                                      tolerance=400, think=4, skip=0.05))
            native = NativeAgent(out, seed=5)
            env = EfzVecEnv(DATA, 1, frame_skip=1, rounds_to_win=2, max_frames=0, seed=3,
                            autoreset='disabled')
            rng = np.random.default_rng(0)
            a = np.zeros((1, 2), np.uint8)
            total = {}
            for match in range(6):
                env.set_matches(chars=('ayu', 'mai'))
                obs = env.reset()
                native.attach(env, 0, 0, seed=match) if match == 0 else native.reset(match)
                for _ in range(20000):
                    live = obs[0, 0, 2] == 0 and obs[0, 0, 3] == 0
                    a[0, 0] = native.step(obs[0, 0], live)
                    a[0, 1] = table.table[rng.integers(9)]  # (it only moves)
                    obs, _, term, trunc, _ = env.step(a)
                    if term[0] or trunc[0]:
                        break
                for k, v in native.stats().items():
                    total[k] = total.get(k, 0) + v
                if total['oki_plans'] >= 3:
                    break
            self.assertGreaterEqual(total['oki_plans'], 1, total)
            self.assertEqual(total['oki_elsewhere'], 0, total)
            self.assertEqual(total['oki_late'], 0, total)
            self.assertEqual(total['oki_asked'], total['oki_plans'] + total['oki_nothing'] +
                             total['oki_apart'], total)
            self.assertGreater(total['oki_frames'], 0)
            native.attach(None)
            native.close()
            env.close()

    def test_played_in_a_match_from_the_knockdowns_first_frames(self):
        """okiplan:4's settings (the options re-timed to touch as the riser gets up, a
        guarded touch's worth, the frames the planner works in played as the library's
        nearest entry or a walk in): the plans are made from where the game is once those
        frames were played, as the plain planner's are (none elsewhere: what the planner
        played on its copy before the plan is what the player then pressed)."""
        from efz_env import ActionTable, EfzVecEnv
        table = ActionTable()
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            lib = self.library(False, np.random.default_rng(2)) + \
                self.library(True, np.random.default_rng(3))
            export_agent(path, out, check=False,
                         okiplan=dict(library=lib, answers=self.answers, per_plan=3, window=20,
                                      tolerance=400, think=4, skip=0.05, meaty=1, touch=150.0,
                                      walk=70, lead=1, ready=1))
            native = NativeAgent(out, seed=5)
            self.assertIn('okiplan:4', native.modules)
            env = EfzVecEnv(DATA, 1, frame_skip=1, rounds_to_win=2, max_frames=0, seed=3,
                            autoreset='disabled')
            rng = np.random.default_rng(0)
            a = np.zeros((1, 2), np.uint8)
            total = {}
            for match in range(6):
                env.set_matches(chars=('ayu', 'mai'))
                obs = env.reset()
                native.attach(env, 0, 0, seed=match) if match == 0 else native.reset(match)
                for _ in range(20000):
                    live = obs[0, 0, 2] == 0 and obs[0, 0, 3] == 0
                    a[0, 0] = native.step(obs[0, 0], live)
                    a[0, 1] = table.table[rng.integers(9)]  # (it only moves)
                    obs, _, term, trunc, _ = env.step(a)
                    if term[0] or trunc[0]:
                        break
                for k, v in native.stats().items():
                    total[k] = total.get(k, 0) + v
                if total['oki_plans'] >= 3:
                    break
            self.assertGreaterEqual(total['oki_plans'], 1, total)
            self.assertEqual(total['oki_elsewhere'], 0, total)
            self.assertEqual(total['oki_late'], 0, total)
            self.assertEqual(total['oki_asked'], total['oki_plans'] + total['oki_nothing'] +
                             total['oki_apart'], total)
            native.attach(None)
            native.close()
            env.close()

    def test_settings_on_a_carried_okizeme(self):
        # The planner's settings alone, for the planned okizeme another file carries: the
        # library as it is, the keys set (and the module's version by what the file uses).
        from efz_env.export import read_agent
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            first, second, third = (os.path.join(folder, f'{k}.efzagent') for k in 'abc')
            lib = self.library(False, np.random.default_rng(0))
            export_agent(path, first, check=False,
                         okiplan=dict(library=lib, answers=self.answers, per_plan=5))
            _, keys, tensors = read_agent(first)
            self.assertIn('okiplan:1', keys['modules'])
            self.assertNotIn('oki_out', keys)
            export_agent(path, second, check=False, parts_from=first, okiplan=dict(out=1, window=33))
            _, again, carried = read_agent(second)
            self.assertIn('okiplan:3', again['modules'])
            self.assertEqual((int(again['oki_out']), int(again['oki_window'])), (1, 33))
            self.assertEqual(again['oki_per_plan'], keys['oki_per_plan'])
            for name in tensors:
                if name.startswith('oki.'):
                    np.testing.assert_array_equal(tensors[name], carried[name], err_msg=name)
            export_agent(path, third, check=False, parts_from=second, okiplan=dict(out=0))
            _, back, _ = read_agent(third)
            self.assertIn('okiplan:1', back['modules'])
            self.assertNotIn('oki_out', back)
            self.assertEqual(int(back['oki_window']), 33)
            with self.assertRaises(ValueError):  # (no okizeme to set them on)
                export_agent(path, third, check=False, okiplan=dict(out=1))
            with self.assertRaises(ValueError):
                export_agent(path, third, check=False, parts_from=second, okiplan=dict(nope=1))

    def test_the_same_plans(self):
        from efz_env.modules import sampler
        okiplan = self.okiplan
        found = []
        was = np.zeros(8, bool)
        for env, obs, over in self.match(30000):
            down = np.isin(np.round(obs[:, 0, okiplan.OPP_ACT]), [0x62]) & ~over
            for e in np.flatnonzero(down & ~was):
                found.append((env.save_state(int(e)), obs[e, 0].copy()))
            was = down
            if len(found) >= 6 or over.all():
                break
        self.assertGreaterEqual(len(found), 3, 'too few knockdowns in the random play')
        rng = np.random.default_rng(5)
        compared = 0
        skipped = 0
        from efz_env.memory import K
        # (doubt, skip, and okiplan:2's: sight, the riser's guard by what it saw that many
        # steps ago; bait, a reversal that came out and missed counted as its punish)
        # okiplan:3's: out, a cornered riser's jump answer forward (over the agent)
        for doubt, skip, sight, bait, way in ((0.0, 0.0, 0, 0.0, 0), (0.3, 0.0, 0, 0.0, 0),
                                              (0.3, 0.12, 0, 0.0, 0), (0.0, 0.12, 0, 0.0, 0),
                                              (0.0, 0.0, 6, 0.0, 0), (0.0, 0.0, 0, 500.0, 0),
                                              (0.3, 0.12, 3, 700.0, 0), (0.0, 0.0, 0, 0.0, 1),
                                              (0.3, 0.12, 3, 700.0, 1)):
            with tempfile.TemporaryDirectory() as folder:
                path, model = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
                out = os.path.join(folder, 'agent.efzagent')
                policy = sampler(model, deterministic=True)
                for state, view in found:
                    air = bool(view[okiplan.SELF_AIR] > 0)
                    lib = self.library(air, np.random.default_rng(compared))
                    options = dict(per_plan=5, per_class=2, window=40, wait=30, tolerance=400,
                                   doubt=doubt, skip=skip, sight=sight, bait=bait, out=way)
                    export_agent(path, out, check=False,
                                 okiplan=dict(library=lib, answers=self.answers, **options))
                    native = NativeAgent(out, deterministic=True)
                    # (a file that uses neither is one the first version's game loads)
                    self.assertIn('okiplan:3' if way else 'okiplan:2' if sight or bait
                                  else 'okiplan:1', native.modules)
                    np.testing.assert_allclose(
                        native.counts(mode=1)[1],
                        okiplan.belief(np.zeros(len(K)), 6.0, 6.0, sight=bool(sight)), rtol=1e-12)
                    planner = okiplan.OkiPlanner(DATA, lib, OBS_DIM + 6 * self.HISTORY, self.DELAY,
                                                 history=self.HISTORY, after='guard', **options)
                    seen = np.repeat(view[None], self.DELAY + 1, 0) + \
                        rng.normal(0, 0.01, (self.DELAY + 1, len(view))).astype(np.float32)
                    hist = rng.integers(0, 2, (self.HISTORY, 6)).astype(np.float32)
                    shares = rng.dirichlet(np.ones(5))
                    env = planner.one
                    env.load_state(0, state)
                    mine = native.oki_plan(env, 0, 0, hist, 0x10, shares, seen=seen)
                    self.assertEqual(env.save_state(0), state)  # the game as it was
                    planner.plan(state, 0, hist, 0x10, seen, policy, shares)
                    theirs = planner.last
                    if theirs is None:
                        self.assertEqual(mine['outcome'], 'nothing')
                    else:
                        self.assertEqual(mine['outcome'], 'planned')
                        self.assertEqual(mine['lead'], theirs['lead'])
                        self.assertEqual(mine['entries'], theirs['entries'])
                        kinds = [lib[k]['cls'] for k in theirs['entries']] + ['wait', 'own']
                        self.assertEqual(theirs['kinds'], kinds)
                        self.assertEqual(len(mine['kinds']), len(kinds))
                        self.assertEqual(mine['kinds'][-2:], ['wait', 'own'])
                        # (an answer with a share under skip: not played here, not counted there)
                        counted = shares >= skip
                        skipped += int((~counted).sum())
                        np.testing.assert_array_equal(mine['worth'][:, counted],
                                                      theirs['worth'][:, counted])
                        np.testing.assert_array_equal(mine['first'][:, counted],
                                                      theirs['first'][:, counted])
                        self.assertFalse(mine['worth'][:, ~counted].any())
                        np.testing.assert_allclose(mine['expected'], theirs['expected'], rtol=1e-9,
                                                   atol=1e-6)
                        np.testing.assert_allclose(mine['mix'], theirs['mix'], atol=1e-4)  # (2,000 rounds' sums)
                        self.assertEqual(len(theirs['entries']), 5)
                        # (something happened on the copies: not every worth is 0)
                        self.assertGreater(float(np.abs(theirs['worth']).max()), 0)
                        compared += 1
                    native.close()
                    for e in (planner.one, planner.sim):
                        e.close()
        self.assertGreaterEqual(compared, 4)
        self.assertGreater(skipped, 0)


@unittest.skipIf(not DATA or not os.path.isdir(DATA or ''), 'no game data: set EFZ_DATA')
class PressureAsPressplan(unittest.TestCase):
    """The game's planned pressure (mix.h's BeginPress: the module pressplan:1) against
    runs/human-ayu/pressplan.py's live plan: from the step a move touches a guard, the
    same wait, the same view expected, the same options, worth and mix."""

    HISTORY, DELAY = 4, 5

    def setUp(self):
        sys.path.insert(0, RUNS)
        if not os.path.exists(os.path.join(RUNS, 'motions.json')):  # (made on each machine)
            self.skipTest('no runs/human-ayu/motions.json: python runs/human-ayu/motions.py '
                          'makes it')
        try:
            import okiplan
            import pressplan
            import pressure_library
            self.okiplan, self.pressplan = okiplan, pressplan
            self.answers = pressure_library.answers()
        except ImportError as e:
            self.skipTest(f'runs/human-ayu: {e}')
        if not hasattr(pressplan, 'live_plan'):
            self.skipTest("runs/human-ayu's pressplan.py has no live plan")

    def contacts(self, want=6):
        """States on the step a move of player 1's touches player 2's guard: ayu walks in
        and presses, mai holds a crouching guard."""
        from efz_env import EfzVecEnv
        from efz_env.actions import encode
        okiplan = self.okiplan
        env = EfzVecEnv(DATA, 1, frame_skip=1, rounds_to_win=2, max_frames=0, seed=3,
                        autoreset='disabled', skip_noninteractive=False)
        env.set_matches(chars=('ayu', 'mai'))
        obs = env.reset()
        a = np.zeros((1, 2), np.uint8)
        guards = set(self.pressplan.GUARDS.tolist())
        found, was = [], (-1, 0)
        for t in range(6000):
            close = abs(float(obs[0, 0, okiplan.DX])) * 640 < 36
            button = 'AB'[(t // 60) % 2]
            a[0, 0] = encode(2, button) if close and t % 14 == 0 else encode(5) if close else encode(6)
            a[0, 1] = encode(1)
            obs, _, term, trunc, _ = env.step(a)
            if term[0] or trunc[0]:
                break
            act, frame = int(round(float(obs[0, 0, 50]))), int(round(float(obs[0, 0, 51])))
            if act in guards and (was[0] not in guards or act != was[0] or frame < was[1]):
                found.append((env.save_state(0), obs[0, 0].copy()))
                if len(found) >= want:
                    break
            was = (act, frame)
        env.close()
        return found

    def library(self, rng):
        lib = []
        for k, cls in enumerate(['ground low', 'throw', 'dash high', 'none: hold', 'ground mid',
                                 'jump high', 'ground low', 'throw']):
            lib.append(dict(actions=rng.integers(0, 45, 30 + k).astype(np.int64), cls=cls,
                            adv=int(rng.integers(-6, 8)), distance=20 + 6 * k,
                            opponent='mai' if k % 2 else 'akane', corner=bool(k % 3 == 0)))
        lib.append(dict(lib[0], opponent='mai'))
        return lib

    def test_played_in_a_match(self):
        """The game's player with its planner, in a match against a guarding opponent
        (NativeAgent.attach): plans asked for at its guarded moves, made from where the
        game then is or dropped for a reason, and counted."""
        from efz_env import EfzVecEnv
        from efz_env.actions import encode
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False,
                         pressplan=dict(library=self.library(np.random.default_rng(2)),
                                        answers=self.answers, per_plan=3, window=20,
                                        tolerance=400, slack=40))
            native = NativeAgent(out, seed=5)
            env = EfzVecEnv(DATA, 1, frame_skip=1, rounds_to_win=2, max_frames=0, seed=3,
                            autoreset='disabled')
            a = np.zeros((1, 2), np.uint8)
            total = {}
            for match in range(4):
                env.set_matches(chars=('ayu', 'mai'))
                obs = env.reset()
                native.attach(env, 0, 0, seed=match) if match == 0 else native.reset(match)
                for t in range(20000):
                    live = obs[0, 0, 2] == 0 and obs[0, 0, 3] == 0
                    a[0, 0] = native.step(obs[0, 0], live)
                    # (it walks in and holds a crouching guard)
                    a[0, 1] = encode(6) if abs(float(obs[0, 0, 4])) * 640 > 60 else encode(1)
                    obs, _, term, trunc, _ = env.step(a)
                    if term[0] or trunc[0]:
                        break
                for k, v in native.stats().items():
                    total[k] = total.get(k, 0) + v
                if total['press_plans'] >= 3:
                    break
            self.assertGreaterEqual(total['press_asked'], 3, total)
            self.assertGreaterEqual(total['press_plans'], 1, total)
            self.assertEqual(total['press_late'], 0, total)
            self.assertEqual(total['press_asked'], total['press_plans'] + total['press_nothing'] +
                             total['press_apart'] + total['press_elsewhere'], total)
            native.attach(None)
            native.close()
            env.close()

    def test_the_same_plans(self):
        from efz_env.modules import sampler
        okiplan, pressplan = self.okiplan, self.pressplan
        found = self.contacts()
        self.assertGreaterEqual(len(found), 3, 'too few guarded moves in the script')
        rng = np.random.default_rng(7)
        compared = nothing = 0
        # (doubt, skip, and pressplan:2's sight: the guard by sight, okiplan's)
        for doubt, skip, sight in ((0.3, 0.05, 0), (0.0, 0.0, 0), (0.3, 0.12, 0), (0.0, 0.0, 5),
                                   (0.3, 0.05, 2)):
            with tempfile.TemporaryDirectory() as folder:
                path, model = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
                out = os.path.join(folder, 'agent.efzagent')
                policy = sampler(model, deterministic=True)
                for n, (state, view) in enumerate(found):
                    lib = self.library(np.random.default_rng(n))
                    options = dict(per_plan=4, per_class=2, window=30, wait=10, tolerance=400,
                                   slack=40, doubt=doubt, skip=skip, sight=sight)
                    export_agent(path, out, check=False,
                                 pressplan=dict(library=lib, answers=self.answers, **options))
                    native = NativeAgent(out, deterministic=True)
                    self.assertEqual(native.press, len(lib))
                    self.assertIn('pressplan:2' if sight else 'pressplan:1', native.modules)
                    planner = pressplan.PressPlanner(DATA, lib, OBS_DIM + 6 * self.HISTORY,
                                                     self.DELAY, history=self.HISTORY,
                                                     after='guard', **options)
                    actions = rng.integers(0, 45, self.DELAY) if n % 2 else \
                        np.full(self.DELAY, okiplan.NEUTRAL)
                    hist = rng.integers(0, 2, (self.HISTORY, 6)).astype(np.float32)
                    shares = rng.dirichlet(np.ones(5))
                    hold = 0x06  # (it holds a crouching guard: encode(1))
                    env = planner.one
                    env.load_state(0, state)
                    seen = np.repeat(env.obs[0, 0][None], self.DELAY + 1, 0)
                    mine = native.press_plan(env, 0, 0, actions, hist, 0x10, shares, hold)
                    self.assertEqual(env.save_state(0), state)  # the game as it was
                    got = pressplan.live_plan(planner, state, 0, hist, 0x10, seen, policy, shares,
                                              rest=actions)
                    if got is None:
                        self.assertEqual(mine['outcome'], 'nothing')
                        nothing += 1
                    else:
                        theirs = planner.last
                        self.assertEqual(mine['outcome'], 'planned')
                        waited = len(got[0]) - self.DELAY
                        counted = shares >= skip
                        self.assertEqual(mine['adv'], theirs['adv'])
                        self.assertEqual(mine['lead'], theirs['lead'])
                        np.testing.assert_array_equal(mine['view'][1:], got[2][1:])
                        self.assertEqual(mine['entries'], theirs['entries'])
                        np.testing.assert_array_equal(mine['worth'][:, counted],
                                                      theirs['worth'][:, counted])
                        np.testing.assert_allclose(mine['mix'], theirs['mix'], atol=1e-4)  # (2,000 rounds' sums)
                        # What it drew: the wait until it is free, then that option's inputs.
                        c, k = mine['chosen'], len(theirs['entries'])
                        want = (lib[theirs['entries'][c]]['actions'] if c < k else
                                np.full(theirs['lead'] + options['wait'], okiplan.CROUCH_GUARD)
                                if c == k else np.zeros(0, int))
                        self.assertEqual(mine['waited'], mine['option'].size - len(want))
                        np.testing.assert_array_equal(mine['option'][mine['waited']:], want)
                        self.assertTrue((mine['option'][:mine['waited']] == okiplan.CROUCH_GUARD).all())
                        # (the Python plan's own draw: the same wait before whatever it drew)
                        self.assertGreaterEqual(waited, mine['waited'])
                        compared += 1
                    native.close()
                    for e in (planner.one, planner.sim):
                        e.close()
        self.assertGreaterEqual(compared, 4, (compared, nothing))


@unittest.skipIf(not DATA or not os.path.isdir(DATA or ''), 'no game data: set EFZ_DATA')
class CatchAsAirplan(unittest.TestCase):
    """The game's catch (mix.h's BeginThrow: the module airthrow:1) against
    runs/human-ayu/airplan.py's live_throw: from the step an opponent's air recovery
    begins, the same view expected, the same steps of the recovery left, and the same air
    throw that catches inside it (or none)."""

    HISTORY, DELAY = 4, 5

    def setUp(self):
        sys.path.insert(0, RUNS)
        try:
            import airplan
            import okiplan
            self.airplan, self.okiplan = airplan, okiplan
        except ImportError as e:
            self.skipTest(f'runs/human-ayu: {e}')
        if not hasattr(airplan, 'live_throw'):
            self.skipTest("runs/human-ayu's airplan.py has no live throw")

    def recoveries(self, want=12, steps=6000):
        """States on the step player 2 recovers in the air out of a hit of player 1's:
        ayu presses and jumps at random, mai jumps about pressing a button every other
        step (which is also how a recovery is pressed)."""
        from efz_env import EfzVecEnv
        from efz_env.actions import encode
        okiplan = self.okiplan
        n = 8
        env = EfzVecEnv(DATA, n, frame_skip=1, rounds_to_win=2, max_frames=0, seed=3,
                        autoreset='disabled', skip_noninteractive=False)
        env.set_matches(chars=('ayu', 'mai'))
        obs = env.reset()
        rng = np.random.default_rng(5)
        table = okiplan.TABLE.table
        mine = [okiplan.INDEX[x] for x in ((5, 'A'), (5, 'B'), (9, ''), (9, 'A'), (9, 'B'),
                                           (8, 'B'), (6, ''), (5, 'C'), (2, 'B'), (6, ''))]
        a = np.zeros((n, 2), np.uint8)
        was, hold, cur = np.zeros(n, int), np.zeros(n, int), np.zeros(n, int)
        found = []
        for t in range(steps):
            for i in range(n):
                if hold[i] <= 0:
                    cur[i], hold[i] = mine[rng.integers(0, len(mine))], rng.integers(2, 10)
                hold[i] -= 1
            a[:, 0] = table[cur]
            d = (7, 8, 9, 9)[(t // 40) % 4]
            a[:, 1] = encode(d, 'A') if t % 2 == 0 else encode(d)
            obs, _, term, trunc, _ = env.step(a)
            act = np.round(obs[:, 0, 50]).astype(int)
            for i in range(n):
                if act[i] in (0x9d, 0x9e) and 0x32 <= was[i] < 0x60 and not (term[i] or trunc[i]):
                    found.append((env.save_state(i), obs[i, 0].copy()))
            was = act
            if len(found) >= want or (term | trunc).all():
                break
        env.close()
        return found

    def test_the_same_throws(self):
        from efz_env.modules import sampler
        airplan, okiplan = self.airplan, self.okiplan
        found = self.recoveries()
        self.assertGreaterEqual(len(found), 6, 'too few air recoveries in the script')
        rng = np.random.default_rng(7)
        caught = none = 0
        with tempfile.TemporaryDirectory() as folder:
            path, model = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False, airthrow={})
            native = NativeAgent(out, deterministic=True)
            self.assertIn('airthrow:1', native.modules)
            self.assertTrue(native.airthrow)
            policy = sampler(model, deterministic=True)
            planner = airplan.AirPlanner(DATA, [], OBS_DIM + 6 * self.HISTORY, self.DELAY,
                                         history=self.HISTORY)
            env = planner.one
            for n, (state, view) in enumerate(found):
                actions = rng.integers(0, 45, self.DELAY) if n % 3 == 2 else \
                    np.full(self.DELAY, okiplan.NEUTRAL if n % 3 else airplan.FORWARD)
                hist = rng.integers(0, 2, (self.HISTORY, 6)).astype(np.float32)
                env.load_state(0, state)
                seen = np.repeat(env.obs[0, 0][None], self.DELAY + 1, 0)
                mine = native.throw_plan(env, 0, 0, actions, hist, 0x10)
                self.assertEqual(env.save_state(0), state)  # the game as it was
                got = airplan.live_throw(planner, state, 0, hist, 0x10, seen, policy, rest=actions)
                if got is None:
                    self.assertEqual(mine['outcome'], 2, mine)
                    self.assertEqual(mine['option'].size, 0)
                    none += 1
                else:
                    self.assertEqual(mine['outcome'], 1, mine)
                    self.assertEqual(got[1], self.DELAY)
                    np.testing.assert_array_equal(mine['view'][1:], got[2][1:])
                    np.testing.assert_array_equal(mine['option'], got[0][self.DELAY:])
                    self.assertEqual(mine['lead'], planner.last['lead'])
                    self.assertEqual(mine['caught'], planner.last['caught'])
                    self.assertEqual(mine['tried'], planner.last['tried'])
                    caught += 1
            native.close()
            for e in (planner.one, planner.sim):
                e.close()
        self.assertGreaterEqual(caught, 2, (caught, none))
        self.assertGreaterEqual(none, 1, (caught, none))

    def test_out_of_reach_nothing_is_planned(self):
        airplan = self.airplan
        found = self.recoveries(want=2)
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False, airthrow=dict(near=1))
            native = NativeAgent(out, deterministic=True)
            planner = airplan.AirPlanner(DATA, [], OBS_DIM + 6 * self.HISTORY, self.DELAY,
                                         history=self.HISTORY)
            env = planner.one
            state, view = found[0]
            env.load_state(0, state)
            hist = np.zeros((self.HISTORY, 6), np.float32)
            actions = np.full(self.DELAY, self.okiplan.NEUTRAL)
            if abs(float(view[4])) * 640 > 1:
                self.assertEqual(native.throw_plan(env, 0, 0, actions, hist, 0, near=1)['outcome'], 2)
            native.close()
            for e in (planner.one, planner.sim):
                e.close()

    def test_played_in_a_match(self):
        """The game's player with the catch, in matches against an opponent that jumps
        about and recovers (NativeAgent.attach): each recovery out of its hits is planned
        from or dropped for a reason, and counted."""
        from efz_env import EfzVecEnv
        from efz_env.actions import encode
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False, airthrow={})
            native = NativeAgent(out, seed=5)
            env = EfzVecEnv(DATA, 1, frame_skip=1, rounds_to_win=2, max_frames=0, seed=3,
                            autoreset='disabled')
            a = np.zeros((1, 2), np.uint8)
            total = {}
            for match in range(6):
                env.set_matches(chars=('ayu', 'mai'))
                obs = env.reset()
                native.attach(env, 0, 0, seed=match) if match == 0 else native.reset(match)
                for t in range(20000):
                    live = obs[0, 0, 2] == 0 and obs[0, 0, 3] == 0
                    a[0, 0] = native.step(obs[0, 0], live)
                    d = (7, 8, 9, 9)[(t // 40) % 4]
                    a[0, 1] = encode(d, 'A') if t % 2 == 0 else encode(d)
                    obs, _, term, trunc, _ = env.step(a)
                    if term[0] or trunc[0]:
                        break
                for k, v in native.stats().items():
                    total[k] = total.get(k, 0) + v
                if total['air_asked'] >= 3:
                    break
            self.assertGreaterEqual(total['air_asked'], 1, total)
            self.assertEqual(total['air_late'], 0, total)
            self.assertEqual(total['air_asked'], total['air_plans'] + total['air_nothing'] +
                             total['air_apart'] + total['air_elsewhere'], total)
            self.assertEqual(total['air_plans'], total['air_played'], total)
            native.attach(None)
            native.close()
            env.close()


@unittest.skipUnless(DATA, 'the game data (EFZ_DATA)')
class NativeAsOpponent(unittest.TestCase):
    """An agent file played by the game's code as a training environment's opponent
    (runs/human-ayu/native_agent.py's NativeOpponent, finetune.py --vs-native): player 2
    of its matches is the file's player, attached to each of them."""

    HISTORY, DELAY = 4, 5

    def setUp(self):
        sys.path.insert(0, RUNS)
        try:
            import native_agent
            self.native_agent = native_agent
        except ImportError as e:
            self.skipTest(f'runs/human-ayu: {e}')
        if not hasattr(native_agent, 'NativeOpponent'):
            self.skipTest("runs/human-ayu's native_agent.py has no opponent")

    def played(self, path, threads, steps=400, n=3):
        """Player 2's control bytes over `steps` steps of n matches, of which the file
        plays the first two; and the file's own steps for them, asked again."""
        from efz_env.sb3 import EfzSB3VecEnv, mixture
        opp = self.native_agent.NativeOpponent(path, deterministic=True, seed=4, threads=threads)
        idle = lambda obs: np.zeros(len(obs), np.int64)
        assignment = np.array([0, 0, 1])
        env = EfzSB3VecEnv(DATA, n, opponent=mixture([opp, idle], assignment),
                           chars=[('ayu', 'mai')] * n, frame_skip=1, history=self.HISTORY,
                           delay=self.DELAY, max_frames=0, seed=3)
        opp.mine = assignment == 0
        opp.attach(env)
        self.assertEqual(sorted(opp.agents), [0, 1])
        rng = np.random.default_rng(1)
        env.reset()
        out = []
        for _ in range(steps):
            env.step_async(rng.integers(0, env.action_space.n, n))
            out.append(env._controls[:, 1].copy())
            env.step_wait()
        env.close()
        opp.close()
        return np.array(out)

    def test_the_file_plays_its_matches(self):
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False)
            a = self.played(out, 1)
            # Its own matches: bytes of its own, more than one kind; the other match is
            # the mixture's other member's (action 0: nothing pressed).
            self.assertGreater(len(np.unique(a[:, :2])), 3)
            self.assertTrue((a[:, 2] == a[0, 2]).all())
            # The same play again, and on threads.
            np.testing.assert_array_equal(a, self.played(out, 1))
            np.testing.assert_array_equal(a, self.played(out, 3))

    def test_as_a_free_player(self):
        """Without planners in the file, the attached player's bytes are the ones the
        file's player gives for the same views (the game as it is, delayed by itself)."""
        from efz_env import EfzVecEnv
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False)
            from efz_env.sb3 import EfzSB3VecEnv, mixture
            opp = self.native_agent.NativeOpponent(out, deterministic=True, seed=4)
            env = EfzSB3VecEnv(DATA, 1, opponent=mixture([opp], np.zeros(1, int)),
                               chars=[('ayu', 'mai')], frame_skip=1, history=self.HISTORY,
                               delay=self.DELAY, max_frames=0, seed=3)
            opp.attach(env)
            twin = NativeAgent(out, deterministic=True, seed=4)
            rng = np.random.default_rng(1)
            env.reset()
            for t in range(300):
                o = env.env.obs[0, 1].copy()
                want = twin.step(o[:OBS_DIM], o[2] == 0 and o[3] == 0)
                env.step_async(rng.integers(0, env.action_space.n, 1))
                self.assertEqual(int(env._controls[0, 1]), want, t)
                env.step_wait()
            env.close()
            opp.close()
            twin.close()

    def test_an_input_written_over_its_own_is_the_one_it_remembers(self):
        """Where another hook writes the match's byte after the file's player chose its
        own (the scripted advantages: an anti-air, a reversal), the player's input history
        holds the byte that was sent: its bytes from then on are those of a player told
        so step by step (NativeAgent.played), in training's matches; and an evaluation's
        players are told the same way (NativePlayers.sent)."""
        from efz_env.sb3 import EfzSB3VecEnv, mixture
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False)
            opp = self.native_agent.NativeOpponent(out, deterministic=True, seed=4)
            env = EfzSB3VecEnv(DATA, 1, opponent=mixture([opp], np.zeros(1, int)),
                               chars=[('ayu', 'mai')], frame_skip=1, history=self.HISTORY,
                               delay=self.DELAY, max_frames=0, seed=3)
            opp.attach(env)
            forced = {t: int(env.table.table[1 + t % 7]) for t in range(40, 120, 3)}
            now = [0]

            class Scripted:
                order = 1

                def __call__(self, bytes_):
                    if now[0] in forced:
                        bytes_[0] = forced[now[0]]
            env.opponent_controls.append(Scripted())
            told, played = [], opp.agents[0].played
            opp.agents[0].played = lambda b: (told.append((now[0], b)), played(b))[1]
            twin = NativeAgent(out, deterministic=True, seed=4)
            rng = np.random.default_rng(1)
            env.reset()
            changed = 0
            for t in range(300):
                now[0] = t
                o = env.env.obs[0, 1].copy()
                want = twin.step(o[:OBS_DIM], o[2] == 0 and o[3] == 0)
                if t in forced:
                    changed += want != forced[t]
                    want = forced[t]
                    twin.played(want)
                env.step_async(rng.integers(0, env.action_space.n, 1))
                self.assertEqual(int(env._controls[0, 1]), want, t)
                env.step_wait()
            self.assertGreater(changed, 5)
            self.assertEqual(told, [(t, b) for t, b in sorted(forced.items())
                                    if (t, b) in told])
            self.assertEqual(len(told), changed)
            env.close()
            opp.close()
            twin.close()

        class Recorder:
            def played(self, byte):
                told.append(byte)
        players = self.native_agent.NativePlayers('(no file)')
        players.agents = [Recorder(), Recorder()]
        del told[:]
        players.sent(1, np.uint8(0x21))
        self.assertEqual(told, [0x21])

    def test_the_whole_view_reaches_the_player(self):
        """The file's player is given the game's whole view, the characters' own gauges
        too, in training's matches and in an evaluation's: of a view cut to the 168 before
        them an Ikumi's gauge reads empty, and a plan made on a copy of the game is then
        never where the game is (her routes and okizeme dropped, and those of any file
        that plays against her)."""
        from efz_env import _native
        from efz_env.sb3 import EfzSB3VecEnv, mixture
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'agent.efzagent')
            export_agent(path, out, check=False)
            opp = self.native_agent.NativeOpponent(out, deterministic=True, seed=4)
            env = EfzSB3VecEnv(DATA, 1, opponent=mixture([opp], np.zeros(1, int)),
                               chars=[('ayu', 'ikumi')], frame_skip=1, history=self.HISTORY,
                               delay=self.DELAY, max_frames=0, seed=3)
            opp.attach(env)
            seen, step = [], opp.agents[0].step
            opp.agents[0].step = lambda view, actionable: (seen.append(np.array(view)),
                                                           step(view, actionable))[1]
            env.reset()
            want = env.env.obs[0, 1, :_native.OBS_DIM].copy()
            env.step_async(np.zeros(1, np.int64))
            env.step_wait()
            np.testing.assert_array_equal(seen[0], want)
            env.close()
            opp.close()

        class Recorder:
            def step(self, view, actionable):
                seen.append(np.array(view))
                return 0
        players = self.native_agent.NativePlayers('(no file)')
        players.agents = [Recorder()]
        row = np.arange(_native.OBS_DIM + 6 * self.HISTORY, dtype=np.float32)[None]
        players.controls(row, 0)
        np.testing.assert_array_equal(seen[-1], row[0, :_native.OBS_DIM])


@unittest.skipUnless(DATA, 'the game data (EFZ_DATA)')
class FromKeptMoments(unittest.TestCase):
    """Matches begun from kept moments (EfzSB3VecEnv.keep_moment and begin_from;
    runs/human-ayu/moments.py, finetune.py --moments)."""

    HISTORY, DELAY = 4, 5

    def env(self, n, **more):
        from efz_env.sb3 import EfzSB3VecEnv
        idle = lambda obs: np.zeros(len(obs), np.int64)
        return EfzSB3VecEnv(DATA, n, opponent=idle, chars=[('ayu', 'mai')] * n, frame_skip=1,
                            history=self.HISTORY, delay=self.DELAY, seed=3, **more)

    def test_a_match_goes_on_from_one_as_it_did(self):
        """The game, the views and the inputs are the moment's: another environment that
        begins from it and is given the same inputs shows what the first one showed."""
        env = self.env(2, max_frames=0)
        rng = np.random.default_rng(1)
        env.reset()
        for _ in range(260):
            env.step(rng.integers(0, env.action_space.n, 2))
        m = env.keep_moment(0)
        view = env._view[0].copy()
        played = rng.integers(0, env.action_space.n, 60)
        want = [env.step(np.array([a, 0]))[0][0] for a in played]
        env.begin_from(1, m)
        np.testing.assert_array_equal(env._view[1], view)
        self.assertEqual(int(env._length[1]), 0)
        got = [env.step(np.array([0, a]))[0][1] for a in played]
        np.testing.assert_array_equal(np.array(got), np.array(want))
        env.close()

    def test_a_share_of_the_matches_plays_from_them(self):
        sys.path.insert(0, RUNS)
        try:
            import moments
        except ImportError as e:
            self.skipTest(f'runs/human-ayu: {e}')
        n, limit = 4, 30
        env = self.env(n, max_frames=0)
        kept = moments.Moments({'mai': 0.5}, near=0, far=640, limit=limit, size=6, keep=1.0,
                               hp=0, ready=2, seed=1)
        drill = kept.attach(env, ['mai', 'mai', 'mai', None])
        self.assertEqual(int(drill.sum()), 2)  # (of the three watched; never the fourth)
        self.assertFalse(drill[3])
        rng = np.random.default_rng(2)
        obs = env.reset()
        width = env.env.obs_dim
        ends, length, first = [], np.zeros(n, int), []
        # (a reward on each match's last step, to see it kept: the game's own array, as it
        # is before the next match begins)
        env.on_end.append(lambda ended: env.env.reward.__setitem__((ended, 0), 0.25))
        total, before, rewards = np.zeros(n), [], []
        for _ in range(700):
            obs, reward, done, infos = env.step(rng.integers(0, env.action_space.n, n))
            length += 1
            total += reward
            for i in np.flatnonzero(done):
                ends.append((int(i), infos[i].get('moment'), int(length[i]), infos[i]))
                length[i] = 0
                if infos[i].get('moment') == 'limit':
                    rewards.append((float(reward[i]), float(total[i]), infos[i]['episode']['r']))
                total[i] = 0
                if kept.begun[i]:
                    first.append(obs[i, :width].copy())
                    before.append(float(kept.before[i]))
        self.assertFalse([e for e in ends if not drill[e[0]]])  # (the others play whole matches)
        self.assertEqual(sum(e[1] == 'left' for e in ends), 2)  # (theirs, once there were two)
        limits = [e for e in ends if e[1] == 'limit']
        self.assertGreater(len(limits), 20)
        for i, _, steps, info in limits:
            self.assertEqual(steps, limit)
            self.assertTrue(info['TimeLimit.truncated'])
            self.assertEqual(info['terminal_observation'].shape, obs[i].shape)
        # Its last step's reward is the learner's, and its return is its own steps' (the
        # moment's game had one already).
        self.assertTrue(any(abs(b) > 0.01 for b in before))
        for last, summed, said in rewards:
            self.assertEqual(last, 0.25)
            self.assertAlmostEqual(said, summed - 0.25, places=4)
        # Each begins with a kept moment's view of then (the reaction time holds).
        views = [m['seen'][0, self.DELAY] for m in kept.pools['mai']]
        self.assertEqual(len(views), 6)
        shown = sum(any(np.array_equal(f, v) for v in views) for f in first[-6:])
        self.assertGreater(shown, 0)  # (but for the moments replaced since)
        got = kept.take()['mai']
        self.assertEqual(got['played'], len(limits))
        self.assertEqual(got['limit'], len(limits))
        self.assertEqual(got['steps'], limit)
        self.assertEqual(got['left'], 2)
        self.assertEqual(got['pool'], 6)
        self.assertGreaterEqual(got['seen'], got['kept'])
        self.assertEqual(kept.take()['mai']['played'], 0)
        env.close()


class RiseAsRisePy(unittest.TestCase):
    """The game's guard on rising (policy.h's Rise: the module rise:1) against
    runs/human-ayu/rise.py's with guard=true, carry=true: from the same views, the guard
    held by sight on the same steps, and the same read of the match's attacker."""

    HISTORY, DELAY = 4, 5
    LYING, HIT = 0x62, 0x3b

    def setUp(self):
        sys.path.insert(0, RUNS)
        try:
            import rise
            from efz_env import modules
            self.rise, self.modules = rise, modules
        except ImportError as e:
            self.skipTest(f'runs/human-ayu: {e}')

    def views(self, script):
        """script: (steps, its own action, the attacker's distance in pixels, the attacker
        in the air, the attacker's action, its own HP lost on the first of them)."""
        rise, out, hp = self.rise, [], 1.0
        for steps, act, dx, air, opp, lost in script:
            for k in range(steps):
                hp -= (lost if k == 0 else 0) / rise.HP
                v = np.zeros(OBS_DIM, np.float32)
                v[rise.SELF_ACT], v[rise.DX], v[rise.OPP_AIR] = act, dx / rise.PIXELS, float(air)
                v[rise.OPP_ACT], v[rise.SELF_HP], v[rise.OPP_HP] = opp, hp, 1.0
                out.append(v)
        return out

    def played(self, native, views):
        return [native.step(v) for v in views]

    def twin(self, views, **options):
        """rise.py's module over the views as the agent sees them (DELAY late)."""
        m = self.modules.REGISTRY['rise'](None, 'batch', {}, dict(guard=True, carry=True, **options),
                                          None)
        m.batch(1)
        self.feed(m, views)
        return m

    def feed(self, m, views):
        for t in range(len(views)):
            v = views[max(0, t - self.DELAY)]
            ctx = self.modules.Context(v, v, hist=np.zeros((self.HISTORY, 6), np.float32), policy=None)
            m.watch(0, ctx)
            m.act(0, ctx)

    def test_the_guard_held_by_sight(self):
        rise = self.rise
        # Up; down with the attacker far; then near on the ground, then in the air; up.
        script = [(8, 0, 400, False, 0, 0), (6, self.LYING, 400, False, 0, 0),
                  (6, self.LYING, 100, False, 0, 0), (7, self.LYING, 100, True, 0, 0),
                  (5, self.LYING, 100, False, 0, 0), (30, 0, 100, False, 0, 0)]
        views = self.views(script)
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            plain, out = os.path.join(folder, 'plain.efzagent'), os.path.join(folder, 'rise.efzagent')
            export_agent(path, plain, check=False)
            export_agent(path, out, check=False, rise=dict(low=-1.0, high=0.0, near=130))  # (always guarded)
            self.assertNotIn('rise', read_header(plain)[1]['modules'])
            with self.assertRaises(ValueError):
                export_agent(path, out + '.bad', check=False, rise=dict(nothing=1))
            native, base = NativeAgent(out, deterministic=True), NativeAgent(plain, deterministic=True)
            self.assertIn('rise:1', native.modules)
            self.assertTrue(native.rise)
            got, own = self.played(native, views), self.played(base, views)
            stats = native.stats()
            native.close()
            base.close()
        # What it sees is DELAY steps late: down from step 8 + DELAY, the attacker on it
        # from 14 + DELAY, in the air from 20 + DELAY to 27 + DELAY, up at 32 + DELAY.
        d = self.DELAY
        self.assertEqual(got[:14 + d], own[:14 + d])  # its own play until the attacker is on it
        for t in range(14 + d, 32 + d):
            air = 20 + d <= t < 27 + d
            self.assertIn(got[t], (0x02,) if air else (0x02, 0x06), t)
        self.assertTrue(any(got[t] == 0x06 for t in range(14 + d, 20 + d)))
        self.assertEqual((stats['rise_knockdowns'], stats['rise_met'], stats['rise_guarded'],
                          stats['rise_steps'], stats['rise_stood']), (1, 1, 1, 18, 7))
        # The attacker far and not in a move: its own play throughout.
        far = self.views([(8, 0, 400, False, 0, 0), (20, self.LYING, 400, False, 0, 0),
                          (20, 0, 400, False, 0, 0)])
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            plain, out = os.path.join(folder, 'plain.efzagent'), os.path.join(folder, 'rise.efzagent')
            export_agent(path, plain, check=False)
            export_agent(path, out, check=False, rise=dict(low=-1.0, high=0.0, near=130))
            native, base = NativeAgent(out, deterministic=True), NativeAgent(plain, deterministic=True)
            self.assertEqual(self.played(native, far), self.played(base, far))
            self.assertEqual(native.stats()['rise_met'], 0)
            native.close()
            base.close()

    def test_the_guard_under_a_landing(self):
        """land: under an attacker seen in the air the standing guard only until its
        landing, predicted from the view, has passed; sight: chosen from a view fewer
        steps old. The game's and rise.py's, step by step."""
        rise = self.rise
        d = self.DELAY
        # Lying with the attacker near; it jumps at step 10 and lands at step 10 + n, by
        # the arithmetic steps_to_land takes; the agent lies on to the end.
        ys, y, vy, g = [], -1.0, -4.0, 0.3
        while y < 0:
            ys.append((y / 240, vy / 20))
            y, vy = y + 2.478 * vy + 2.037 * g, vy + g
        n = len(ys)
        self.assertGreater(n, 2 * d)
        views = self.views([(10 + n + 3 * d, self.LYING, 100, False, 0, 0)])
        for k, (y, vy) in enumerate(ys):
            views[10 + k][rise.OPP_AIR], views[10 + k][rise.OPP_Y], views[10 + k][rise.OPP_VY] = 1, y, vy
        for sight in (0, 3):
            lag = sight or d
            with tempfile.TemporaryDirectory() as folder:
                path, _ = make_model(folder, history=self.HISTORY, delay=d, seed=3)
                out = os.path.join(folder, 'rise.efzagent')
                export_agent(path, out, check=False,
                             rise=dict(low=-1.0, high=0.0, near=130, land=1, sight=sight))
                native = NativeAgent(out, deterministic=True)
                got = self.played(native, views)
                stats = native.stats()
                native.close()
            # The game: a standing guard from when it sees the jump to the landing's step,
            # a crouching one from the step after, though it sees the attacker in the air
            # for `lag` steps more.
            for t in range(10 + lag, 10 + n + lag):
                self.assertEqual(got[t], 0x02 if t <= 10 + n else 0x06, (sight, t))
            self.assertEqual(stats['rise_landed'], lag - 1)
            # rise.py's, from the same views.
            m = self.modules.REGISTRY['rise'](None, 'batch', {}, dict(
                guard=True, plain=True, carry=True, low=-1.0, high=0.0, near=130, land=True,
                sight=sight), None)
            m.batch(1)
            theirs = []
            for t in range(len(views)):
                seen = [views[max(0, t - k)] for k in range(d + 1)]
                ctx = self.modules.Context(seen[d], seen[0], seen=seen,
                                           hist=np.zeros((self.HISTORY, 6), np.float32))
                m.watch(0, ctx)
                theirs.append(m.act(0, ctx))
            byte = {rise.STAND_GUARD: 0x02, rise.CROUCH_GUARD: 0x06}
            for t in range(10 + lag, 10 + n + lag):
                self.assertEqual(byte[theirs[t]], got[t], (sight, t))
            self.assertEqual(m.stats()['landed'], lag - 1)

    def test_a_move_recoil_guarded(self):
        """recoil: from where it sees its move recoil-guarded, nothing held until
        recoil_press steps after the recoil guard (but for the press in a kept chain's
        place, where its inputs were steady) and then the guard by sight, through the
        opponent's string, until it sees the opponent free for the gap or the steps run
        out. The game's and rise.py's, step by step."""
        from efz_env.history import InputHistory
        rise = self.rise
        d = self.DELAY
        MOVE, RG, COUNTER, GUARD = 0xcc, 0xa8, 0xfa, 0x97
        lead = [(8, 0, 100, False, 0, 0), (6, MOVE, 60, False, 0, 0), (10, MOVE, 60, False, RG, 0)]
        at, idle = 14, 3  # the recoil guard's step (seen d later); the press recoil_press = d + idle after it
        byte = {rise.IDLE: 0x00, rise.STAND_GUARD: 0x02, rise.CROUCH_GUARD: 0x06,
                rise.PRESS_A: 0x10, rise.PRESS_2A: 0x14}

        def both(script, **options):
            """(the game's bytes, its own play's, its counts, rise.py's actions, its counts)."""
            views = self.views(script)
            # (every recoil guard answered, unless a case says otherwise)
            options = dict(dict(recoil=60, recoil_press=d + idle, recoil_low=-1.0, recoil_high=0.0), **options)
            with tempfile.TemporaryDirectory() as folder:
                path, _ = make_model(folder, history=self.HISTORY, delay=d, seed=3)
                plain, out = os.path.join(folder, 'plain.efzagent'), os.path.join(folder, 'rise.efzagent')
                export_agent(path, plain, check=False)
                export_agent(path, out, check=False, rise=dict(low=2.0, high=3.0, **options))  # (no rising guarded)
                native, base = NativeAgent(out, deterministic=True), NativeAgent(plain, deterministic=True)
                got, own = self.played(native, views), self.played(base, views)
                stats = native.stats()
                native.close()
                base.close()
            m = self.modules.REGISTRY['rise'](None, 'batch', {}, dict(
                guard=True, plain=True, carry=True, low=2.0, high=3.0, **options), None)
            m.batch(1)
            hist, theirs = InputHistory((1,), frames=self.HISTORY), []
            for t in range(len(views)):  # (its inputs as the game's agent played them)
                seen = [views[max(0, t - k)] for k in range(d + 1)]
                ctx = self.modules.Context(seen[d], seen[0], seen=seen, hist=hist.buf[0].copy())
                m.watch(0, ctx)
                theirs.append(m.act(0, ctx))
                hist.push(np.array([got[t]], np.uint8))
            counts = dict(m.stats(), chance=m.recoil_chance(0))
            return got, own, stats, theirs, counts

        def steady(got):
            """Its last HISTORY inputs before it sees the recoil guard hold one direction."""
            return len({b & 0x0f for b in got[at + d - self.HISTORY:at + d]}) == 1

        cases = dict(
            # the counter touches its guard at step 40 for 4 steps, then the opponent is
            # free: the guard goes on until the gap's 8th such step, 51
            guarded=(lead + [(10, 0, 60, False, RG, 0), (6, 0, 60, False, COUNTER, 0),
                             (4, GUARD, 60, False, COUNTER, 0), (30, 0, 60, False, 0, 0)], 51, {}),
            # ... its own play's again from the guard it sees touched
            let=(lead + [(10, 0, 60, False, RG, 0), (6, 0, 60, False, COUNTER, 0),
                         (4, GUARD, 60, False, COUNTER, 0), (30, 0, 60, False, 0, 0)], 40, dict(recoil_let=1)),
            # the opponent lets the chance go: free from step 34, the gap's 8th at 41
            quiet=(lead + [(10, 0, 60, False, RG, 0), (40, 0, 60, False, 0, 0)], 41, {}),
            # the steps run out
            capped=(lead + [(10, 0, 60, False, RG, 0), (40, 0, 60, False, COUNTER, 0)], 14 + 12,
                    dict(recoil=12)),
            # a jump after the recoil guard: the standing guard under it
            jump=(lead + [(10, 0, 60, False, RG, 0), (12, 0, 60, True, 0, 0),
                          (4, GUARD, 60, False, COUNTER, 0), (30, 0, 60, False, 0, 0)], 57, {}),
        )
        pressed = set()
        for name, (script, end, more) in cases.items():
            for clear in (dict(recoil_steady=0), {}):  # the press whatever its inputs were; only if steady
                got, own, stats, theirs, counts = both(script, **dict(more, **clear))
                press = 0x14 if clear or steady(got) else 0x00  # (2A after a 2A)
                pressed.add(press)
                self.assertEqual(got[:at + d], own[:at + d], name)  # its own play until it sees it
                self.assertEqual(got[at + d:at + d + idle], [0x00, press, 0x00], name)
                for t in range(at + d + idle, end + d):
                    air = name == 'jump' and 34 + d <= t < 46 + d
                    self.assertEqual(got[t], 0x02 if air else 0x06, (name, t))
                steps = end - at
                self.assertEqual((stats['rise_recoils'], stats['rise_recoil_steps'],
                                  stats['rise_recoil_cleared']), (1, steps, int(press != 0)), name)
                for t in range(len(got)):
                    if at + d <= t < end + d:
                        self.assertEqual(byte[theirs[t]], got[t], (name, t))
                    else:
                        self.assertIsNone(theirs[t], (name, t))
                self.assertEqual((counts['recoils'], counts['recoil_steps'], counts['recoil_cleared']),
                                 (1, steps, int(press != 0)), name)
        self.assertIn(0x14, pressed)
        # A special recoil-guarded, or the option off: no press. A 5B: an A, standing.
        for move, clear, press in ((0xfa, 1, 0x00), (MOVE, 0, 0x00), (0xc9, 1, 0x10)):
            script = [(8, 0, 100, False, 0, 0), (6, move, 60, False, 0, 0),
                      (10, move, 60, False, RG, 0), (40, 0, 60, False, RG, 0)]
            got, own, stats, theirs, counts = both(script, recoil_clear=clear, recoil_steady=0)
            self.assertEqual(got[at + d:at + d + 4], [0x00, press, 0x00, 0x06], hex(move))
            self.assertEqual([byte[x] for x in theirs[at + d:at + d + 4]], got[at + d:at + d + 4], hex(move))
        # A recoil guard far away (its projectile's), or without a move of its own seen: nothing.
        for script in ([(8, 0, 400, False, 0, 0), (6, MOVE, 400, False, 0, 0), (10, MOVE, 400, False, RG, 0),
                        (30, 0, 400, False, 0, 0)],
                       [(14, 0, 60, False, 0, 0), (10, 0, 60, False, RG, 0), (30, 0, 60, False, 0, 0)]):
            got, own, stats, theirs, counts = both(script)
            self.assertEqual(got, own)
            self.assertEqual((stats['rise_recoils'], counts['recoils']), (0, 0))
            self.assertTrue(all(x is None for x in theirs))
        # An opponent read as one whose recoil guards carry no threat: its own play.
        got, own, stats, theirs, counts = both(cases['quiet'][0], recoil_low=2.0, recoil_high=3.0)
        self.assertEqual(got, own)
        self.assertEqual((stats['rise_recoils'], stats['rise_recoil_answered'], counts['recoils'],
                          counts['recoil_answered']), (1, 0, 1, 0))
        # The read: a recoil guard followed by a move of the opponent's within recoil_soon
        # steps, and one that is not; over the prior (0.6, as 2): (1.2 + 1) / 4 = 0.55,
        # which answers (0.55 - 0.3) / 0.3 of the next.
        script = (lead + [(10, 0, 60, False, RG, 0), (6, 0, 60, False, COUNTER, 0), (60, 0, 300, False, 0, 0),
                          (6, MOVE, 60, False, 0, 0), (10, MOVE, 60, False, RG, 0), (60, 0, 60, False, 0, 0)])
        got, own, stats, theirs, counts = both(script, recoil_low=0.3, recoil_high=0.6)
        self.assertEqual((stats['rise_recoils'], counts['recoils']), (2, 2))
        self.assertAlmostEqual(counts['chance'], (0.55 - 0.3) / 0.3, places=6)
        self.assertEqual(stats['rise_recoil_chance'], round(1000 * counts['chance']))
        # What follows its own recoil guard: the guard on, then the punish's inputs, the
        # last of them recoil_punish_at steps after the recoil guard it sees d late.
        punish = dict(recoil_punish='0x1,0x4,0x5,0x25', recoil_punish_at=d + 6)  # (623B; 3 steps of guard)
        mine = [(8, 0, 40, False, 0, 0), (10, 0xa9, 40, False, COUNTER, 0), (40, 0, 40, False, 0, 0)]
        got, own, stats, theirs, counts = both(mine, **punish)
        self.assertEqual(got[:8 + d], own[:8 + d])
        self.assertEqual(got[8 + d:8 + d + 7], [0x06, 0x06, 0x06, 0x01, 0x04, 0x05, 0x25])
        table = [int(b) for b in rise.TABLE.table]
        self.assertEqual([table[x] for x in theirs[8 + d:8 + d + 7]], got[8 + d:8 + d + 7])
        self.assertTrue(all(x is None for x in theirs[:8 + d] + theirs[8 + d + 7:]))
        self.assertEqual((stats['rise_recoil_punished'], counts['recoil_punished']), (1, 1))
        # ... not at a distance, under an opponent in the air, against one in no move, or without the option.
        for script, more in (([(8, 0, 60, False, 0, 0), (10, 0xa9, 60, False, COUNTER, 0), (40, 0, 60, False, 0, 0)], punish),
                             ([(8, 0, 40, False, 0, 0), (10, 0xa9, 40, True, COUNTER, 0), (40, 0, 40, False, 0, 0)], punish),
                             ([(8, 0, 40, False, 0, 0), (10, 0xa9, 40, False, 0, 0), (40, 0, 40, False, 0, 0)], punish),
                             (mine, {})):
            got, own, stats, theirs, counts = both(script, **more)
            self.assertEqual(got, own)
            self.assertEqual((stats['rise_recoil_punished'], counts['recoil_punished']), (0, 0))
        with tempfile.TemporaryDirectory() as folder:  # the file's defaults
            path, _ = make_model(folder, history=self.HISTORY, delay=d, seed=3)
            out = os.path.join(folder, 'rise.efzagent')
            export_agent(path, out, check=False, rise=dict(recoil=60))
            keys = read_header(out)[1]
            self.assertEqual((keys['rise_recoil_press'], keys['rise_recoil_steady'], keys['rise_recoil_let'],
                              keys['rise_recoil_soon'], keys['rise_recoil_low'], keys['rise_recoil_high']),
                             ('22', '12', '0', '34', '0.3', '0.6'))

    def test_the_guard_goes_on_once_it_is_up(self):
        """hold: a rising guarded through goes on guarding by sight after it sees itself
        up, while the attacker goes on, until `gap` steps without that. The game's and
        rise.py's, step by step."""
        rise = self.rise
        d = self.DELAY
        ATTACK = 0xd8
        byte = {rise.STAND_GUARD: 0x02, rise.CROUCH_GUARD: 0x06}
        # Lying with the attacker near and in a move; up at step 20; the attacker's move
        # goes on to step 40, then it stands.
        script = [(8, 0, 60, False, 0, 0), (12, self.LYING, 60, False, ATTACK, 0),
                  (20, 0, 60, False, ATTACK, 0), (30, 0, 60, False, 0, 0)]
        views = self.views(script)
        for hold, until in ((0, 20), (30, 40 + 7), (12, 20 + 12)):  # (the eighth quiet step is its own)
            with tempfile.TemporaryDirectory() as folder:
                path, _ = make_model(folder, history=self.HISTORY, delay=d, seed=3)
                plain, out = os.path.join(folder, 'plain.efzagent'), os.path.join(folder, 'rise.efzagent')
                export_agent(path, plain, check=False)
                export_agent(path, out, check=False, rise=dict(low=-1.0, high=0.0, hold=hold))
                native, base = NativeAgent(out, deterministic=True), NativeAgent(plain, deterministic=True)
                got, own = self.played(native, views), self.played(base, views)
                stats = native.stats()
                native.close()
                base.close()
            m = self.modules.REGISTRY['rise'](None, 'batch', {}, dict(
                guard=True, plain=True, carry=True, low=-1.0, high=0.0, hold=hold), None)
            m.batch(1)
            theirs = []
            for t in range(len(views)):
                seen = [views[max(0, t - k)] for k in range(d + 1)]
                ctx = self.modules.Context(seen[d], seen[0], seen=seen,
                                           hist=np.zeros((self.HISTORY, 6), np.float32))
                m.watch(0, ctx)
                theirs.append(m.act(0, ctx))
            # guarded from where it sees itself down to where it sees the hold's end
            for t in range(8 + d, len(views)):
                if t < until + d:
                    self.assertEqual(got[t], 0x06, (hold, t))
                    self.assertEqual(byte[theirs[t]], 0x06, (hold, t))
                else:
                    self.assertEqual(got[t], own[t], (hold, t))
                    self.assertIsNone(theirs[t], (hold, t))
            self.assertEqual(stats['rise_held'], until - 20)
            self.assertEqual(m.stats()['held'], until - 20)

    def test_a_string_guarded_on(self):
        """press: a string that is held is guarded on by sight from the first view of its
        guard until press steps after the last (or the opponent away, or hit); the exits
        out of the strings not held are counted, and the next string held as often as
        they were caught. The game's and rise.py's, step by step."""
        rise = self.rise
        d = self.DELAY
        GUARD, ATTACK, MOVE, HIT = 0x97, 0xc8, 0xcc, 0x3b
        byte = {rise.STAND_GUARD: 0x02, rise.CROUCH_GUARD: 0x06}

        def both(script, air=(), **options):
            """(the game's bytes, its own play's, its counts, rise.py's actions, its counts);
            air: the steps on which it is in the air itself."""
            views = self.views(script)
            for t in air:
                views[t][rise.SELF_AIR] = 1.0
            options = dict(dict(press=20), **options)
            with tempfile.TemporaryDirectory() as folder:
                path, _ = make_model(folder, history=self.HISTORY, delay=d, seed=3)
                plain, out = os.path.join(folder, 'plain.efzagent'), os.path.join(folder, 'rise.efzagent')
                export_agent(path, plain, check=False)
                export_agent(path, out, check=False, rise=dict(low=2.0, high=3.0, **options))  # (no rising guarded)
                native, base = NativeAgent(out, deterministic=True), NativeAgent(plain, deterministic=True)
                got, own = self.played(native, views), self.played(base, views)
                stats = native.stats()
                native.close()
                base.close()
            m = self.modules.REGISTRY['rise'](None, 'batch', {}, dict(
                guard=True, plain=True, carry=True, low=2.0, high=3.0, **options), None)
            m.batch(1)
            theirs = []
            for t in range(len(views)):
                seen = [views[max(0, t - k)] for k in range(d + 1)]
                ctx = self.modules.Context(seen[d], seen[0], seen=seen,
                                           hist=np.zeros((self.HISTORY, 6), np.float32))
                m.watch(0, ctx)
                theirs.append(m.act(0, ctx))
            return got, own, stats, theirs, dict(m.stats(), chance=m.press_chance(0))

        held = dict(press_low=-1.0, press_high=0.0, press_free=0, press_open=0)   # every string held
        let = dict(press_low=2.0, press_high=3.0)     # none
        lead = [(8, 0, 60, False, 0, 0), (6, GUARD, 60, False, ATTACK, 0)]
        cases = dict(
            # (the script, the steps guarded on as it sees them: from, to)
            through=(lead + [(40, 0, 60, False, 0, 0)], 8, 14 + 20),
            again=(lead + [(10, 0, 60, False, 0, 0), (4, GUARD, 60, False, ATTACK, 0), (40, 0, 60, False, 0, 0)],
                   8, 28 + 20),
            away=(lead + [(40, 0, 300, False, 0, 0)], 8, 14 + 8),
            hit=(lead + [(6, 0, 60, False, 0, 0), (30, 0, 60, False, HIT, 0)], 8, 20 + 1),
            opened=(lead + [(6, 0, 60, False, 0, 0), (6, HIT, 60, False, ATTACK, 800), (30, 0, 60, False, 0, 0)],
                    8, 20 + 1),
            flight=(lead + [(10, 0, 60, True, 0, 0), (30, 0, 60, False, 0, 0)], 8, 14 + 20),
        )
        for name, (script, a, b) in cases.items():
            got, own, stats, theirs, counts = both(script, **held)
            for t in range(len(got)):
                if a + d <= t < b + d - 1:
                    stand = name == 'flight' and 14 + d <= t < 24 + d
                    self.assertEqual(got[t], 0x02 if stand else 0x06, (name, t))
                    self.assertEqual(byte[theirs[t]], got[t], (name, t))
                elif t >= b + d:
                    self.assertEqual(got[t], own[t], (name, t))
                    self.assertIsNone(theirs[t], (name, t))
            self.assertEqual((stats['rise_strings'], stats['rise_strings_held'], stats['rise_exits']),
                             (1, 1, 0), name)
            self.assertEqual((counts['strings'], counts['strings_held'], counts['exits']), (1, 1, 0), name)
            self.assertEqual(stats['rise_press_steps'], counts['press_steps'], name)
            self.assertEqual(stats['rise_press_steps'], sum(x is not None for x in theirs), name)
        # Strings not held: its own play, and the exits read. A move after the guard that
        # is caught, one that gets away, a jump out that is caught, a move long after.
        caught = lead + [(4, 0, 60, False, 0, 0), (6, MOVE, 60, False, 0, 0), (6, HIT, 60, False, ATTACK, 700)]
        away = lead + [(4, 0, 60, False, 0, 0), (6, MOVE, 60, False, 0, 0), (6, MOVE, 60, False, HIT, 0)]
        late = lead + [(40, 0, 60, False, 0, 0), (6, MOVE, 60, False, 0, 0), (6, HIT, 60, False, ATTACK, 700)]
        quiet = [(40, 0, 300, False, 0, 0)]
        for script, air, exits, on, won in ((caught, (), 1, 1, 0), (away, (), 1, 0, 1), (late, (), 0, 0, 0),
                                            (lead + [(10, 0, 60, False, 0, 0), (6, HIT, 60, False, ATTACK, 700)],
                                             range(18, 24), 1, 1, 0),
                                            (caught + quiet + away + quiet + caught, (), 3, 2, 1)):
            got, own, stats, theirs, counts = both(script, air=air, **let)
            self.assertEqual(got, own)
            self.assertTrue(all(x is None for x in theirs))
            self.assertEqual((stats['rise_exits'], stats['rise_exits_caught'], stats['rise_exits_won']),
                             (exits, on, won))
            self.assertEqual((counts['exits'], counts['exits_caught'], counts['exits_won']), (exits, on, won))
            self.assertEqual(stats['rise_strings_held'], 0)
        # The read: over the prior (0.3 an exit, as 4 exits) one caught is (1.2 + 1) / 5 =
        # 0.44, which holds (0.44 - 0.3) / 0.5 of the next strings (none before it: no
        # draw's luck); two caught and one that won, (1.2 + 1) / 7.
        got, own, stats, theirs, counts = both(caught, press_low=0.3, press_high=0.8, press_lost=0.3,
                                               press_prior=4, press_open=0, press_free=0)
        self.assertEqual((stats['rise_exits_caught'], counts['exits_caught']), (1, 1))
        self.assertAlmostEqual(counts['chance'], (2.2 / 5 - 0.3) / 0.5, places=6)
        self.assertEqual(stats['rise_press_chance'], round(1000 * counts['chance']))
        # Three caught and one that won, over a prior of -0.2: 0.04, -0.13, 0.03, then
        # (-0.8 + 3 - 1) / 8 = 0.15 (no string held on the way: none above press_low).
        got, own, stats, theirs, counts = both(caught + quiet + away + quiet + caught + quiet + caught,
                                               press_lost=-0.2, press_low=0.1, press_high=0.8, press_prior=4,
                                               press_open=0, press_free=0)
        self.assertEqual((stats['rise_exits'], stats['rise_exits_caught'], stats['rise_exits_won']), (4, 3, 1))
        self.assertEqual((counts['exits'], counts['exits_caught'], counts['exits_won']), (4, 3, 1))
        self.assertAlmostEqual(counts['chance'], (1.2 / 8 - 0.1) / 0.7, places=6)
        self.assertEqual(stats['rise_press_chance'], round(1000 * counts['chance']))
        # What holding costs: a held string it is not hit in, one it is hit in, one it is
        # thrown in after the guard; over the holds' prior (0.5, as 4): 0.5, 0.4, 0.5 as
        # each is drawn for (every one held: 1.0 less that, between -0.5 and 0.5), then
        # (2 + 2) / 7; then the share kept free.
        opened = lead + [(6, HIT, 60, False, ATTACK, 700), (40, 0, 300, False, 0, 0)]
        thrown = lead + [(8, 0, 60, False, 0, 0), (6, 0x64, 60, False, 0xdd, 600), (40, 0, 300, False, 0, 0)]
        clean = lead + [(40, 0, 300, False, 0, 0)]
        cost = dict(press_lost=1.0, press_open=0.5, press_low=-0.5, press_high=0.5, press_prior=4)
        for free, chance in ((0, 1.0 - 4 / 7 + 0.5), (0.5, 0.5)):
            got, own, stats, theirs, counts = both(clean + opened + thrown, press_free=free, **cost)
            # (each string's draw is at a chance of 1 - press_free: all held with none kept free)
            if free == 0:
                self.assertEqual((stats['rise_strings_held'], stats['rise_holds_opened']), (3, 2))
                self.assertEqual((counts['strings_held'], counts['holds_opened']), (3, 2))
                self.assertAlmostEqual(counts['chance'], chance, places=6)
                self.assertEqual(stats['rise_press_chance'], round(1000 * counts['chance']))
            else:
                self.assertLessEqual(stats['rise_press_chance'], 500)
                self.assertLessEqual(counts['chance'], 0.5)
        with tempfile.TemporaryDirectory() as folder:  # the file's defaults
            path, _ = make_model(folder, history=self.HISTORY, delay=d, seed=3)
            out = os.path.join(folder, 'rise.efzagent')
            export_agent(path, out, check=False, rise=dict(press=36))
            keys = read_header(out)[1]
            self.assertEqual((keys['rise_press'], keys['rise_press_near'], keys['rise_press_gap'],
                              keys['rise_press_exit'], keys['rise_press_soon'], keys['rise_press_prior'],
                              keys['rise_press_lost'], keys['rise_press_low'], keys['rise_press_high'],
                              keys['rise_press_open'], keys['rise_press_free']),
                             ('36', '200.0', '8', '30', '50', '4.0', '0.1', '-0.05', '0.15', '0.15', '0.34'))
            native = NativeAgent(out, deterministic=True)
            self.assertEqual(native.stats()['rise_press_chance'], 0)  # (none held at a match's start)
            native.close()

    def test_the_same_read_of_the_attacker(self):
        # A rising the attacker leaves alone (no move of its own as the agent sees itself
        # up), and one it is in a move at.
        alone = [(6, 0, 300, False, 0, 0), (12, self.LYING, 300, False, 0, 0), (40, 0, 300, False, 0, 0)]
        there = [(12, self.LYING, 90, False, 0xd0, 0), (3, 0, 90, False, 0xd0, 0),
                 (4, self.HIT, 90, False, 0, 1300), (40, 0, 300, False, 0, 0)]
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'rise.efzagent')
            export_agent(path, out, check=False, rise={})
            native = NativeAgent(out, deterministic=True)
            m = self.twin([])
            # At the prior: the same probability.
            self.assertAlmostEqual(m.guard_chance(0), 0.867, delta=0.001)
            self.assertEqual(native.stats()['rise_chance'], 867)
            # The same risings counted, and the same probability after each.
            for script, seen, on, chance in ((alone, 1, 0, 244), (alone, 2, 0, 0), (there, 3, 1, 413)):
                views = self.views(script)
                self.played(native, views)
                self.feed(m, views)
                got = native.stats()
                self.assertEqual((got['rise_seen'], got['rise_on']), (100 * seen, 100 * on))
                self.assertEqual((m.seen[0], m.on[0]), (seen, on))
                self.assertAlmostEqual(got['rise_chance'], chance, delta=1)
                self.assertAlmostEqual(got['rise_chance'] / 1000, m.guard_chance(0), delta=0.001)
            native.next_match()                            # the same opponent next: older,
            native.next_match()                            # (once a match, as the game
            m.reset()                                      # resets at both its ends)
            got = native.stats()
            self.assertEqual((got['rise_seen'], got['rise_on']), (210, 70))
            self.assertAlmostEqual(m.seen[0], 2.1)
            self.assertAlmostEqual(m.on[0], 0.7)
            native.reset(1)                                # afresh: nothing kept
            self.assertEqual(native.stats()['rise_seen'], 0)
            native.close()


@unittest.skipIf(not DATA or not os.path.isdir(DATA or ''), 'no game data: set EFZ_DATA')
class RiskAsRiskPy(unittest.TestCase):
    """The game's look at a press (policy.h's Risk, Player::RiskStarts: the module risk:1)
    against runs/human-ayu/risk.py's: from the same game, the same move started (or none)
    by the same press, at once or kept by the game and played later; and the same
    probability of stopping it at the priors."""

    HISTORY, DELAY = 4, 5

    def setUp(self):
        sys.path.insert(0, RUNS)
        try:
            import risk
            from efz_env import modules
            self.risk, self.modules = risk, modules
        except ImportError as e:
            self.skipTest(f'runs/human-ayu: {e}')

    def test_the_same_moves_started(self):
        from efz_env import EfzVecEnv
        from efz_env.actions import encode
        risk = self.risk
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            out = os.path.join(folder, 'risk.efzagent')
            moves = {risk.MOVES[k]: w for k, w in risk.PRIORS.items()}
            with self.assertRaises(ValueError):
                export_agent(path, out + '.bad', check=False, risk={})
            export_agent(path, out, check=False, risk=dict(moves=moves, ahead=1))
            self.assertEqual(read_header(out)[1]['risk_ahead'], '1')  # (the inputs chosen ahead too)
            export_agent(path, out, check=False, risk=dict(moves=moves))
            self.assertEqual(read_header(out)[1]['risk_ahead'], '0')
            native = NativeAgent(out, deterministic=True)
            self.assertIn('risk:1', native.modules)
            env = EfzVecEnv(DATA, 1, frame_skip=1, rounds_to_win=2, max_frames=0, seed=3,
                            autoreset='disabled')
            env.set_matches(chars=('ayu', 'ayu'))
            obs = env.reset()
            twin = risk.Risk(DATA, None, self.DELAY)
            twin.batch(1)

            def step(byte):
                a = np.zeros((1, 2), np.uint8)
                a[0, 0] = byte
                return env.step(a)[0]

            def both(action):
                state = env.save_state(0)
                ctx = self.modules.Context(obs[0, 0], obs[0, 0], save=lambda: state, side=0)
                mine = twin.starts(ctx, action)
                got, chance = native.risk_starts(env, 0, 0, action)
                self.assertEqual(env.save_state(0), state)  # the game as it was
                self.assertEqual(got, None if mine is None else risk.MOVES[mine], (action, mine))
                if mine is not None:
                    self.assertAlmostEqual(chance, twin.chance(0, mine), delta=1e-6)
                return mine

            for _ in range(150):
                obs = step(0)
            seen = set()
            presses = [risk.INDEX[a] for a in ((6, 'A'), (6, 'B'), (6, 'C'), (3, 'B'), (5, 'A'),
                                               (2, 'C'), (5, ''))]
            for motion in ('236', '623', '236236', '641236', '5'):
                for _ in range(90):
                    obs = step(0)
                for d in motion[:-1]:
                    obs = step(encode(int(d)))
                    for a in presses:
                        seen.add(both(a))
                for a in presses:
                    seen.add(both(a))
            self.assertTrue({'236A', '236B', '236C', '623A', '623B', '623C'} <= seen, seen)
            # A press made during a normal, which the game keeps: 5A, then 2 3 6 inside it.
            for _ in range(90):
                obs = step(0)
            obs = step(encode(5, 'A'))
            kept = set()
            for d in '236':
                obs = step(encode(int(d)))
            for _ in range(6):
                kept.add(both(risk.INDEX[(6, 'B')]))
                obs = step(encode(6))
            self.assertIn('236B', kept, kept)
            native.close()
            twin.close()
            env.close()

    def test_the_jump_at_the_opponent(self):
        """risk_jump: its own play's jump at the opponent (up and forward, itself free on
        the ground, the opponent near) is let out or stopped by the jump's account, a
        stopped one the same buttons with forward alone; a jump let out and seen is
        followed and counted (risk.py's jumping, jump_settle, jump_worth)."""
        risk = self.risk
        rng = np.random.default_rng(5)

        def view(dx=100, air=False, hp=1.0):
            v = rng.random(OBS_DIM).astype(np.float32)  # (noise: its policy presses many things)
            v[[2, 3, risk.SELF_ACT, risk.OPP_ACT, risk.OPP_HITSTUN, 20, 52, 71]] = 0
            v[risk.SELF_AIR], v[risk.DX] = float(air), dx / risk.PIXELS
            v[risk.SELF_HP], v[risk.OPP_HP] = hp, 1.0
            return v

        views = [view() for _ in range(400)]
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            moves = {risk.MOVES[k]: w for k, w in risk.PRIORS.items()}
            files = {}
            for name, jump in (('plain', None), ('never', 1e5), ('always', -1e5)):
                files[name] = os.path.join(folder, name + '.efzagent')
                export_agent(path, files[name], check=False,
                             risk=dict(moves=moves) if jump is None else dict(moves=moves, jump=jump))
            self.assertNotIn('risk_jump', read_header(files['plain'])[1])
            self.assertNotIn('risk_jump_prior', read_header(files['plain'])[1])
            self.assertEqual(float(read_header(files['always'])[1]['risk_jump']), -1e5)
            agents = {n: NativeAgent(p, deterministic=True) for n, p in files.items()}
            got = {n: [a.step(v) for v in views] for n, a in agents.items()}
            jumps = [t for t, b in enumerate(got['plain']) if b & 0x0f == 0x09]
            self.assertTrue(jumps)  # (its own play does jump forward here)
            self.assertEqual(got['never'], got['plain'])  # an account that never stops: its own play
            first = jumps[0]
            self.assertEqual(got['always'][:first], got['plain'][:first])
            self.assertEqual(got['always'][first], (got['plain'][first] & 0xf0) | 0x01)
            self.assertFalse([b for b in got['always'] if b & 0x0f == 0x09])  # none got out
            stats = {n: a.stats() for n, a in agents.items()}
            self.assertEqual(stats['plain']['risk_jumps'], 0)
            self.assertEqual((stats['always']['risk_jumps_let'], stats['always']['risk_jump_chance']), (0, 1000))
            self.assertGreater(stats['always']['risk_jumps_stopped'], 0)
            self.assertEqual((stats['never']['risk_jumps_stopped'], stats['never']['risk_jump_chance']), (0, 0))
            for a in agents.values():
                a.close()
            # risk_jump_hold: a stop lasts. The opponent near for two steps in every 22 (a
            # jump asked for again after longer than the same press), an even account:
            # without the hold each is drawn anew, with it the first stop is the last draw.
            bursts = [view(dx=100 if t % 22 < 2 else 500) for t in range(22 * 24)]
            near = [t for t in range(len(bursts)) if (t - self.DELAY) % 22 < 2]  # (as it sees them)
            got, stats = {}, {}
            for name, hold in (('anew', 0), ('held', 10000)):
                files[name] = os.path.join(folder, name + '.efzagent')
                export_agent(path, files[name], check=False, risk=dict(moves=moves, jump=0.0, jump_hold=hold))
                agent = NativeAgent(files[name], deterministic=True)
                got[name], stats[name] = [agent.step(v) for v in bursts], agent.stats()
                agent.close()
            self.assertEqual(int(read_header(files['held'])[1]['risk_jump_hold']), 10000)
            self.assertNotIn('risk_jump_hold', read_header(files['plain'])[1])
            self.assertGreater(stats['anew']['risk_jumps'], 20)
            self.assertGreater(stats['anew']['risk_jumps_stopped'], 1)
            self.assertGreater(stats['anew']['risk_jumps_let'], 1)
            self.assertEqual(stats['held']['risk_jumps_stopped'], 1)
            self.assertEqual(stats['held']['risk_jumps'], stats['held']['risk_jumps_let'] + 1)
            out = [t for t in near if got['held'][t] & 0x0f == 0x09]  # (the jumps that got out)
            self.assertLessEqual(len(out), 2 * stats['held']['risk_jumps_let'])
            self.assertLess(max(out, default=-1), near[-8])  # (none after the stop: 2 ** -20 that there is none)
            # One jump let out, seen in the air, 900 HP lost inside its window: the account.
            agent = NativeAgent(files['never'], deterministic=True)
            for _ in range(400):
                agent.step(view())
                if agent.stats()['risk_jumps_let']:
                    break
            self.assertEqual(agent.stats()['risk_jumps_let'], 1)
            for k in range(160 + self.DELAY):  # (far from here on: no other jump is its account's)
                agent.step(view(dx=500, air=k < 30, hp=1.0 - 900 / risk.HP))
            stats = agent.stats()
            self.assertEqual((stats['risk_jumps_came'], stats['risk_jump_count']), (1, 100))
            self.assertEqual(stats['risk_jump_worth'], round((6 * 1e5 - 900) / 7))
            agent.close()


class Reactions(unittest.TestCase):
    """The game's reactions (policy.h's React, the module react:1) on what an agent sees:
    a guard of its own play's stands against a move only a standing guard stops, a fall
    near the opponent is recovered from or not by the recoveries' account, and EX Nanase's
    hold is answered with one of the two buttons that escape it."""

    HISTORY, DELAY = 4, 5
    SELF_ACT, SELF_AIR, SELF_HP, OPP_ACT, OPP_AIR, OPP_HP, OPP_CHAR, DX = 18, 39, 8, 50, 71, 40, 66, 4
    UNTECH, OPP_FRAME, SELF_ROUNDS, OPP_ROUNDS = 29, 51, 32, 64

    def view(self, rng, **cols):
        v = rng.random(OBS_DIM).astype(np.float32)  # (noise: its policy presses many things)
        v[[2, 3, 20, 52, 32, 64, self.SELF_ACT, self.SELF_AIR, self.OPP_ACT, self.OPP_AIR, self.OPP_CHAR]] = 0
        v[self.SELF_HP] = v[self.OPP_HP] = 1.0
        v[self.DX] = 100 / 640
        for k, x in cols.items():
            v[getattr(self, k.upper())] = x
        return v

    def play(self, folder, path, name, views, **react):
        out = os.path.join(folder, name + '.efzagent')
        export_agent(path, out, check=False, react=react or None)
        agent = NativeAgent(out, deterministic=False, seed=5)  # (the same draws for every file)
        got, stats = [agent.step(v) for v in views], agent.stats()
        agent.close()
        return got, stats, read_header(out)[1]

    def test_a_standing_guard_by_sight(self):
        rng = np.random.default_rng(11)
        ikumi, high = 14, 0xe8
        seen = [self.view(rng, opp_char=ikumi, opp_act=high) for _ in range(600)]
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=11)  # (one that guards)
            plain, _, keys = self.play(folder, path, 'plain', seen)
            self.assertNotIn('react', keys['modules'])
            guards = [t for t, b in enumerate(plain) if b in (0x02, 0x06)]
            self.assertTrue([t for t in guards if plain[t] == 0x06])  # (its own play does crouch-guard here)
            got, stats, keys = self.play(folder, path, 'high', seen, high={ikumi: [high]})
            self.assertEqual(keys['modules'].split(',')[-1], 'react:1')
            self.assertEqual(keys['react_high'], '14:0xe8')
            self.assertNotIn('react_recover', keys)
            first = guards[0]  # (from its first guard on its inputs, which it sees, differ)
            self.assertEqual(got[:first], plain[:first])
            self.assertEqual(got[first], 0x02)
            self.assertNotIn(0x06, got)  # no crouching guard under the move
            self.assertEqual(stats['react_high_steps'], got.count(0x02))
            # Another character's move of that number, or the attacker in the air: its own play.
            for other in ([self.view(rng, opp_char=ikumi + 1, opp_act=high) for _ in range(100)],
                          [self.view(rng, opp_char=ikumi, opp_act=high, opp_air=1) for _ in range(100)]):
                a = self.play(folder, path, 'plain', other)[0]
                b, stats, _ = self.play(folder, path, 'high', other, high={ikumi: [high]})
                self.assertEqual(a, b)
                self.assertEqual(stats['react_high_steps'], 0)

    def test_a_recovery_by_its_account(self):
        rng = np.random.default_rng(12)
        fall = dict(self_act=0x3f, self_air=1)
        near = [self.view(rng, **fall) for _ in range(200)]
        far = [self.view(rng, dx=300 / 640, **fall) for _ in range(200)]
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            plain = self.play(folder, path, 'plain', near)[0]
            self.assertTrue([b for b in plain if b & 0xf0])
            never, stats, _ = self.play(folder, path, 'never', near, recover=1, recover_worth=1e5)
            self.assertEqual(never, plain)
            self.assertEqual((stats['react_falls'], stats['react_falls_stopped'], stats['react_recover_stop']), (1, 0, 0))
            always, stats, keys = self.play(folder, path, 'always', near, recover=1, recover_worth=-1e5)
            self.assertEqual(always, [b & 0x0f for b in plain])  # no button: nothing recovers it
            self.assertEqual((stats['react_falls'], stats['react_falls_stopped'], stats['react_recover_stop']), (1, 1, 1000))
            self.assertEqual(stats['react_stops'], 0)  # (untech never 0 in these views: not followed)
            self.assertEqual(float(keys['react_recover_near']), 130.0)
            self.assertNotIn('react_grab', keys)
            got, stats, _ = self.play(folder, path, 'always', far, recover=1, recover_worth=-1e5)
            self.assertEqual(got, self.play(folder, path, 'plain', far)[0])  # the opponent far: its own play
            self.assertEqual(stats['react_falls'], 0)
            # The account. A recovery out of a fall near the opponent is followed for the
            # window, and counts what the two HP say at its end (here: hit out of it, which
            # counts before the end too).
            window, prior, base = 40, 2, -400
            out = os.path.join(folder, 'account.efzagent')
            export_agent(path, out, check=False, react=dict(recover=1, recover_worth=1e5, recover_window=window))
            agent = NativeAgent(out, deterministic=True)
            hit = [self.view(rng, **fall) for _ in range(10)] + [self.view(rng, self_act=0x9e, self_air=1) for _ in range(8)] + \
                  [self.view(rng, self_hp=0.9, **fall) for _ in range(10)]
            for v in hit:
                agent.step(v)
            stats = agent.stats()  # (hit in it, its window not over: 1500 HP at least, for now)
            self.assertEqual((stats['react_recoveries'], stats['react_recoveries_caught']), (1, 1))
            self.assertEqual(stats['react_recover_worth'], round((prior * 1e5 - 1500) / (prior + 1)))
            for v in [self.view(rng, self_hp=0.8) for _ in range(window + self.DELAY)]:
                agent.step(v)
            stats = agent.stats()
            self.assertEqual((stats['react_recoveries'], stats['react_recoveries_caught'], stats['react_stops']), (1, 1, 0))
            self.assertEqual(stats['react_recover_worth'], round((prior * 1e5 - 0.2 * 9999) / (prior + 1)))
            self.assertEqual(stats['react_stop_worth'], base)
            free = [self.view(rng, self_hp=0.8, **fall) for _ in range(10)] + \
                   [self.view(rng, self_hp=0.8, self_act=0x9d, self_air=1) for _ in range(8)] + \
                   [self.view(rng, self_hp=0.8, opp_hp=0.95) for _ in range(window + self.DELAY)]
            for v in free:
                agent.step(v)
            stats = agent.stats()
            self.assertEqual((stats['react_recoveries'], stats['react_recoveries_caught']), (2, 1))
            self.assertEqual(stats['react_recover_worth'], round((prior * 1e5 - 0.2 * 9999 + 0.05 * 9999) / (prior + 2)))
            agent.close()
            # A round lost in a fall it follows: the KO's frames are not its to see, and
            # the next round's first frame (the opponent's rounds one more, both HP full)
            # counts all the HP it had.
            agent = NativeAgent(out, deterministic=True)
            ko = [self.view(rng, self_hp=0.5, **fall) for _ in range(10)] + \
                 [self.view(rng, self_hp=0.5, self_act=0x9e, self_air=1) for _ in range(8)] + \
                 [self.view(rng, self_hp=0.3, **fall) for _ in range(6)]
            for v in ko:
                agent.step(v)
            self.assertEqual(agent.stats()['react_recoveries'], 1)
            agent.step(self.view(rng, opp_rounds=1))
            self.assertEqual(agent.stats()['react_recover_worth'], round((prior * 1e5 - 0.5 * 9999) / (prior + 1)))
            for v in [self.view(rng, opp_rounds=1) for _ in range(window + 2 * self.DELAY)]:
                agent.step(v)  # (and nothing more of it once the new round is seen)
            stats = agent.stats()
            self.assertEqual(stats['react_recover_worth'], round((prior * 1e5 - 0.5 * 9999) / (prior + 1)))
            self.assertEqual(stats['react_recoveries'], 1)
            agent.close()
            # A double KO at match point: the game scores it for neither, and both HP come
            # back. Both lost all they had.
            agent = NativeAgent(out, deterministic=True)
            for v in [self.view(rng, self_hp=0.5, opp_hp=0.4, **fall) for _ in range(10)] + \
                     [self.view(rng, self_hp=0.5, opp_hp=0.4, self_act=0x9e, self_air=1) for _ in range(8)] + \
                     [self.view(rng, self_hp=0.3, opp_hp=0.2, **fall) for _ in range(6)]:
                agent.step(v)
            agent.step(self.view(rng))
            self.assertEqual(agent.stats()['react_recover_worth'], round((prior * 1e5 + (0.4 - 0.5) * 9999) / (prior + 1)))
            agent.close()
            # A match that ends in a fall it follows (next_match, as the game's Reset): the
            # last frame it was given is what the fall counts.
            agent = NativeAgent(out, deterministic=True)
            for v in ko:
                agent.step(v)
            agent.next_match()
            self.assertEqual(agent.stats()['react_recover_worth'], round((prior * 1e5 - 0.7 * 0.2 * 9999) / (prior + 0.7)))  # (kept at 0.7 into the next match)
            agent.close()
            # A fall it stops is followed from the first frame it sees it could have
            # recovered on (untech 0), the same way, into the other half of the account.
            out = os.path.join(folder, 'stopped.efzagent')
            export_agent(path, out, check=False, react=dict(recover=1, recover_worth=-1e5, recover_window=window))
            agent = NativeAgent(out, deterministic=True)
            combo = [self.view(rng, **fall) for _ in range(10)] + \
                    [self.view(rng, self_hp=0.9, **fall) for _ in range(10)]  # (hit in it, not yet free)
            down = [self.view(rng, self_hp=0.9, untech=0, **fall) for _ in range(10)] + \
                   [self.view(rng, self_hp=0.85) for _ in range(window + self.DELAY)]
            for v in combo:
                agent.step(v)
            self.assertEqual(agent.stats()['react_stops'], 0)
            for v in down:
                agent.step(v)
            stats = agent.stats()
            self.assertEqual((stats['react_falls_stopped'], stats['react_stops'], stats['react_recoveries']), (1, 1, 0))
            self.assertEqual(stats['react_stop_worth'], round((prior * base - 0.05 * 9999) / (prior + 1)))
            agent.close()

    def test_ex_nanases_hold_guessed_out_of(self):
        rng = np.random.default_rng(13)
        hers, hold, escaped, follow_a, follow_b = 12, 0xfe, 0x102, 0xff, 0xfb
        see = lambda n, **cols: [self.view(rng, opp_char=hers, **cols) for _ in range(n)]
        views = see(20) + see(6, opp_act=hold, opp_frame=0) + see(30, opp_act=hold, opp_frame=2) + \
                see(20, opp_act=follow_a, opp_frame=3) + see(20, opp_act=escaped)
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            plain = self.play(folder, path, 'plain', views)[0]
            got, stats, keys = self.play(folder, path, 'grab', views, grab=1)
            self.assertEqual(int(keys['react_grab']), 1)
            at = 20 + self.DELAY  # (it sees the hold `delay` steps after it begins)
            self.assertEqual(got[:at], plain[:at])
            self.assertEqual(got[at:at + 6], [0x00] * 6)  # the hold reads no press yet
            held = got[at + 6:at + 36]
            button = held[0]
            self.assertIn(button, (0x20, 0x40))
            # One button, four presses every other step, then nothing: the follow-up's
            # first press is its own guess's.
            self.assertEqual(held, [button, 0x00] * 4 + [0x00] * 22)
            after = got[at + 36:at + 56]
            self.assertIn(after[0], (0x20, 0x40))
            self.assertEqual(after, [after[0], 0x00] * 4 + [0x00] * 12)
            self.assertEqual(got[at + 56:], plain[at + 56:])
            self.assertEqual((stats['react_grabs'], stats['react_grab_escapes']), (1, 1))
            # Her B follow-ups seen: B more often than C. An escape counts as the choice
            # its button answers, so one who always takes B is read whether it gets out
            # or not.
            out = os.path.join(folder, 'grab.efzagent')
            for escapes in (False, True):
                agent = NativeAgent(out, deterministic=False, seed=7)
                agent.step(self.view(rng, opp_char=hers))
                presses = []
                for k in range(40):
                    b = [agent.step(v) for v in see(12, opp_act=hold, opp_frame=2)]
                    presses.append(b[self.DELAY])
                    then = escaped if escapes and presses[-1] == 0x20 else follow_b
                    for v in see(12, opp_act=then) + see(12):
                        agent.step(v)
                agent.close()
                self.assertTrue(set(presses) <= {0x20, 0x40})
                self.assertGreater(presses[10:].count(0x20), 24)  # (her 10 or more B to none: 11 in 12 or more)

    def test_what_isnt_one(self):
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=self.DELAY, seed=3)
            for bad in (dict(), dict(recover=0), dict(nothing=1)):
                with self.assertRaises(ValueError):
                    export_agent(path, os.path.join(folder, 'x.efzagent'), check=False, react=bad)


@unittest.skipIf(not DATA or not os.path.isdir(DATA or ''), 'no game data: set EFZ_DATA')
class WayIn(unittest.TestCase):
    """The game's way in (policy.h's Approach, the module approach:1) on what an agent sees:
    against a character named it walks forward from range, guards a shot that should be on
    it by now and the move that sends one, and presses down + B from its reach."""

    HISTORY, DELAY, KANO = 4, 5, 20
    SELF_X, OPP_X, SELF_ACT, OPP_ACT, OPP_CHAR, SELF_HITSTUN, DX, SELF_HITS = 13, 45, 18, 50, 66, 20, 4, 30
    OBJECTS = 120

    def view(self, rng, apart=320, **cols):
        v = rng.random(OBS_DIM).astype(np.float32)  # (noise: its own play presses many things)
        v[[2, 3, 20, 52, 30, 62, 39, 71, self.SELF_ACT, self.OPP_ACT]] = 0
        v[self.OBJECTS:self.OBJECTS + 48:6] = 0  # (none of the opponent's objects out)
        v[self.OPP_CHAR] = self.KANO
        v[self.SELF_X], v[self.OPP_X], v[self.DX] = 0, apart / 320, apart / 640
        for k, x in cols.items():
            v[getattr(self, k.upper())] = x
        return v

    def shot(self, v, x, speed):
        """v with one of the opponent's shots x pixels in front, coming at speed pixels a
        step (observe.cpp's WriteObjects: x from the viewer / 320, vx / 20, and an object
        moves 3 pixels a step for each 1 of its vx)."""
        v[self.OBJECTS:self.OBJECTS + 6] = [1, x / 320, 0, speed / 60, 0, 1]
        return v

    def play(self, folder, path, name, views, **approach):
        out = os.path.join(folder, name + '.efzagent')
        export_agent(path, out, check=False, approach=approach or None)
        agent = NativeAgent(out, deterministic=False, seed=5)
        got, stats = [agent.step(v) for v in views], agent.stats()
        agent.close()
        return got, stats, read_header(out)[1]

    def test_it_walks_guards_and_hits_low(self):
        rng = np.random.default_rng(3)
        d, on = self.DELAY, dict(against={self.KANO: [0x103]})
        with tempfile.TemporaryDirectory() as folder:
            path, _ = make_model(folder, history=self.HISTORY, delay=d, seed=11)
            # From range, nothing coming: forward.
            far = [self.view(rng) for _ in range(100)]
            plain, stats, keys = self.play(folder, path, 'plain', far)
            self.assertNotIn('approach', keys['modules'])
            self.assertFalse([k for k in stats if k.startswith('approach_')])
            got, stats, keys = self.play(folder, path, 'way', far, **on)
            self.assertEqual(keys['modules'].split(',')[-1], 'approach:1')
            self.assertEqual(keys['approach_against'], '20:0x103')
            self.assertEqual(got, [0x01] * 100)
            self.assertEqual((stats['approach_begun'], stats['approach_steps'], stats['approach_pressed']), (1, 100, 0))
            # Another character: its own play.
            other = [self.view(rng, opp_char=self.KANO + 1) for _ in range(100)]
            self.assertEqual(self.play(folder, path, 'way', other, **on)[0],
                             self.play(folder, path, 'plain', other)[0])
            # The opponent seen in the move named, within range: a guard from the step it
            # sees it (the delay later), standing or crouching as the file says.
            sent = [self.view(rng, apart=180) for _ in range(10)] + \
                   [self.view(rng, apart=180, opp_act=0x103) for _ in range(30)]
            got, stats, _ = self.play(folder, path, 'way', sent, **on)
            self.assertEqual(got, [0x01] * (10 + d) + [0x02] * (30 - d))
            self.assertEqual(stats['approach_guarded'], 30 - d)
            self.assertEqual(self.play(folder, path, 'low', sent, crouch=1, **on)[0],
                             [0x01] * (10 + d) + [0x06] * (30 - d))
            self.assertEqual(self.play(folder, path, 'near', sent, range=170.0, **on)[0], [0x01] * 40)
            # A shot seen 110 pixels in front: at 9 pixels a step it is 45 nearer by now,
            # inside the guard's 75; at 6 it is not yet.
            for speed, guard in ((9, True), (6, False)):
                coming = [self.shot(self.view(rng), 110, speed) for _ in range(20)]
                got = self.play(folder, path, 'way', coming, **on)[0]
                self.assertEqual(got, [0x02 if guard else 0x01] * 20)
            # ... and its own steps since count: one seen 118 pixels in front at 6 a step is
            # 88 away by now for an agent that stood, 73 for one that walked 3 a step.
            walked = [self.shot(self.view(rng, self_x=3 * t / 320), 118, 6) for t in range(20)]
            self.assertEqual(self.play(folder, path, 'way', walked, **on)[0], [0x01] * d + [0x02] * (20 - d))
            # A pillar that stands still: guarded within `still` pixels (80), walked up to before.
            for x, guard in ((70, True), (100, False)):
                pillar = [self.shot(self.view(rng), x, 0) for _ in range(20)]
                self.assertEqual(self.play(folder, path, 'way', pillar, **on)[0], [0x02 if guard else 0x01] * 20)
            self.assertEqual(self.play(folder, path, 'wide', pillar, still=160.0, guard=110.0, **on)[0], [0x02] * 20)
            # Its reach: down + B three times, then its own play, the next walk `rest` later.
            # (Its own place is the game's now: its own steps bring it there with no delay.)
            there = [self.view(rng) for _ in range(20)] + \
                    [self.view(rng, self_x=240 / 320) for _ in range(30)] + [self.view(rng) for _ in range(10)]
            got, stats, _ = self.play(folder, path, 'way', there, rest=30, **on)
            self.assertEqual(got[:26], [0x01] * 20 + [0x24, 0x04] * 3)
            self.assertEqual(got[56:], [0x01] * 4)
            self.assertEqual((stats['approach_begun'], stats['approach_pressed']), (2, 1))
            # A hit on it ends the walk.
            hit = [self.view(rng) for _ in range(10)] + [self.view(rng, self_hitstun=1) for _ in range(10)]
            got, stats, _ = self.play(folder, path, 'way', hit, **on)
            self.assertEqual(got[:10], [0x01] * 10)
            self.assertEqual((stats['approach_begun'], stats['approach_hit'], stats['approach_steps']), (1, 1, 10))
            # Its own hit ends it when it sees it, the delay later.
            hit = [self.view(rng) for _ in range(10)] + [self.view(rng, self_hits=1 / 30) for _ in range(10)]
            got, stats, _ = self.play(folder, path, 'way', hit, **on)
            self.assertEqual(got[:10 + d], [0x01] * (10 + d))
            self.assertEqual(stats['approach_steps'], 10 + d)
            # A file that names no character is not written.
            with self.assertRaises(ValueError):
                export_agent(path, os.path.join(folder, 'none.efzagent'), check=False, approach=dict(far=100.0))


class HandOver(unittest.TestCase):
    """EfzVecEnv.set_cpu: a side handed between the game's CPU and the step's actions in
    the middle of a match (an opponent that is the CPU but for its combos:
    runs/human-ayu/evaluate.py --p2-cpu-combos)."""

    def test_a_side_changes_hands(self):
        from efz_env import EfzVecEnv
        from efz_env.actions import UP
        env = EfzVecEnv(DATA, 1, num_threads=1, frame_skip=1, autoreset='disabled',
                        max_frames=0, cpu_level=4)
        env.set_matches(chars=('ayu', 'mai'), stage=0, cpu=(False, True))
        names = env.observation_names
        cpu, air = names.index('opp_cpu'), names.index('opp_airborne')
        obs = env.reset(seed=5)
        controls = np.zeros((1, 2), np.uint8)
        controls[0, 1] = UP
        self.assertEqual(obs[0, 0, cpu], 1)
        for _ in range(30):
            obs, _, _, _, info = env.step(controls)
        # The program's now: its view says so at once, and what the step gives is played.
        self.assertTrue(env.set_cpu(0, 1, False))
        self.assertEqual(obs[0, 0, cpu], 0)
        airborne = 0
        for _ in range(40):
            obs, _, _, _, info = env.step(controls)
            self.assertEqual(int(info['input'][0, 1]) & UP, UP)
            airborne += obs[0, 0, air] > 0
        self.assertGreater(airborne, 10)
        # And the CPU's again; the next match begins as the matches were set.
        self.assertTrue(env.set_cpu(0, 1, True))
        self.assertEqual(obs[0, 0, cpu], 1)
        env.set_cpu(0, 1, False)
        obs = env.reset()
        self.assertEqual(obs[0, 0, cpu], 1)
        env.close()


if __name__ == '__main__':
    unittest.main()
