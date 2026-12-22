"""ikumi_file.py MODEL.zip OUT.efzagent [--version V] [--policy] [--plain] [--oki2] [--no MODULE ...]
                 [--approach CHAR[:MOVE,MOVE] ...] [--approach-set KEY=VALUE ...]

The Ikumi agent's file: the model with her combo routes (tried on copies of the game, 24 a
hit, re-planned) and the game's modules with the settings Ayu's file has since rounds 36
and 37 where they are not a character's own: okiplan:4 on her okizeme library, the air
throw of a recovery, the rising guarded by sight, the reactions (react:1), and her way in
against Kano (approach:1: the walk with a crouching guard while Kano is seen in 214C or
236C within 260 pixels, then 2B; docs/ikumi.md). Not in it: the
instant confirm of the league's opponents (`route_confirm`), the risk accounts and the
route contexts, which were fitted to Ayu.

--libraries DIR: her libraries (DIR/combos/ikumi.npz, DIR/oki/ikumi.npz: league_combos.py
libraries); --policy: the policy alone, no routes and no module; --plain: the policy and
her routes, no other module; --oki2: the league files' okizeme (okiplan:2); --no MODULE:
without it (routes, okiplan, airthrow, rise, react, approach); --oki key=value: an okiplan
option; --approach: the characters she walks in on in Kano's place, each with its moves
that send shots (kano:103,100 ikumi), --approach-set its options (crouch=0 range=200.0).
The model's
settings are read as load_config finds them (NAME.config.json beside NAME.zip, or its
folder's config.json)."""
import argparse
import json
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(HERE)), 'python'))

from efz_env.agent import load_config
from efz_env.export import export_agent, react_high
from efz_env.vec import character_names

p = argparse.ArgumentParser()
p.add_argument('model')
p.add_argument('out')
p.add_argument('--version', default=None)
p.add_argument('--libraries', default='~/data/efz-replays/ikumi-agent')
p.add_argument('--policy', action='store_true')
p.add_argument('--plain', action='store_true')
p.add_argument('--oki2', action='store_true')
p.add_argument('--no', nargs='*', default=[])
p.add_argument('--oki', nargs='*', default=[], help='okiplan options, key=value')
p.add_argument('--approach', nargs='*', default=None, metavar='CHAR[:MOVE,MOVE]',
               help="the characters she walks in on (approach:1; default kano:103,100), each "
                    "with its moves that send shots (hex)")
p.add_argument('--approach-set', nargs='*', default=[], help='approach options, key=value')
a = p.parse_args()
LIB = os.path.expanduser(a.libraries)
oki = dict(library=f'{LIB}/oki/ikumi.npz', per_plan=5, per_class=2, window=40, wait=40,
           tolerance=24, skip=0.05, think=14, sight=14)
if not a.oki2:
    oki.update(meaty=2, ready=1, lead=1, walk=70, touch=150.0)
for kv in a.oki:
    k, v = kv.split('=')
    oki[k] = float(v) if '.' in v else int(v)
parts = dict(
    okiplan=oki,
    airthrow={},
    rise=dict(land=1, sight=11, hold=30, recoil=60),
    react=dict(high=react_high(os.path.join(HERE, 'framedata.json'), character_names()), grab=1,
               recover=1, recover_base=-600.0),
)
names = list(character_names())
way = dict(against={names.index(c.split(':')[0]): [int(m, 16) for m in c.split(':')[1].split(',')]
                    if ':' in c else [] for c in a.approach or ['kano:103,100']},
           crouch=1, range=260.0)
for kv in a.approach_set:
    k, v = kv.split('=')
    way[k] = float(v) if '.' in v else int(v)
parts['approach'] = way
if a.plain or a.policy:
    parts = {}
unknown = set(a.no) - {'routes', 'okiplan', 'airthrow', 'rise', 'react', 'approach'}
if unknown:
    p.error(f"--no: routes, okiplan, airthrow, rise, react or approach, not {', '.join(sorted(unknown))}")
for m in a.no:
    parts.pop(m, None)
routes = None if a.policy or 'routes' in a.no else f'{LIB}/combos/ikumi.npz'
with tempfile.TemporaryDirectory() as folder:
    cfg = load_config(a.model)
    json.dump(cfg, open(os.path.join(folder, 'config.json'), 'w'))
    shutil.copy(a.model, os.path.join(folder, 'model.zip'))
    r = export_agent(os.path.join(folder, 'model.zip'), a.out, name='Ikumi', character='ikumi',
                     library=routes, replan=routes is not None, per_start=24, train=False,
                     version=a.version or os.path.splitext(os.path.basename(a.out))[0],
                     **parts)
print(a.out, f'{os.path.getsize(a.out) / 1e6:.1f} MB', r)
