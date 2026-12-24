#!/usr/bin/env python3
"""Run paired EFZ CPU matches and write a version and character matrix.

    cmake --build build/headless --target efz-cpu-matrix
    python tools/cpu_matrix.py --versions rules stock --chars ayu ikumi --seeds 3
    python tools/cpu_matrix.py --focus exnanase --chars all --levels 4 --combos
    python tools/cpu_matrix.py --save-version tmp/v1
    python tools/cpu_matrix.py --versions rules v1 --load v1=tmp/v1 --chars all --jobs 8
    python tools/cpu_matrix.py --agent ayu-round37.efzagent --chars all --combos

Each seed plays both seats. Without a fixed side, different pilots play both character assignments.
See docs/cpu-matrix.md. Only load trusted CPU libraries, which run native code.
"""
import argparse
import csv
import ctypes as ct
import hashlib
import itertools
import json
import os
from pathlib import Path
import re
import shutil
import sys
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor
from typing import NamedTuple

ROOT = Path(__file__).resolve().parents[1]
EXT = '.dll' if os.name == 'nt' else '.dylib' if sys.platform == 'darwin' else '.so'
NAMES = ('nanase ayu mai makoto akane mayu nagamori misaki shiori sayuri nayuki mio '
         'exnanase kaori ikumi mishio akiko nayukib mizukab kanna kano minagi '
         'nayuki2 misuzu mizuka').split()
ROSTER = [c for c in NAMES if c not in ('kanna', 'nayuki2', 'mizuka')]
METRICS = ('rounds', 'hp', 'damage', 'openings', 'recoil', 'routes')


class Entry(ct.Structure):
    _fields_ = [('character', ct.c_int32), ('level', ct.c_int32),
                ('rules', ct.c_void_p), ('combos', ct.c_char_p)]


class Result(ct.Structure):
    _fields_ = [('winner', ct.c_int32), ('frames', ct.c_int32)] + [
        (name, ct.c_int32 * 2) for name in METRICS]


class Game(NamedTuple):
    seed: int
    p1: str
    char1: str
    p2: str
    char2: str


FIELDS = list(Game._fields) + ['winner', 'frames'] + [
    f'{m}{side}' for m in METRICS for side in (1, 2)]


def schedule(groups, chars, seed, count, mirrors, agent=None):
    for pilots in groups:
        if agent:
            pairs = [(agent['name'], p) for p in pilots]
        else:
            pairs = itertools.combinations(pilots, 2) if len(pilots) > 1 else [(pilots[0], pilots[0])]
        for a, b in pairs:
            if agent:
                matchups = [(agent['char'], y) for y in chars]
            elif mirrors or len(chars) == 1:
                matchups = zip(chars, chars)
            elif a == b:
                matchups = itertools.combinations(chars, 2)
            else:
                matchups = itertools.product(chars, repeat=2)
            for x, y in matchups:
                for n in range(seed, seed + count):
                    yield Game(n, a, x, b, y)
                    if (a, x) != (b, y):
                        yield Game(n, b, y, a, x)


def pilot_chars(pilot, chars, focus):
    return [focus['char']] if focus and pilot == focus['name'] else chars


class Runner:
    def __init__(self, settings):
        self.lib = lib = ct.CDLL(settings['engine'])
        self.error = ct.create_string_buffer(1024)
        self.stage = settings['stage']
        self.modules = {}
        self.entries = {}
        for pilot, (path, level, combos) in settings['pilots'].items():
            rules = None
            if path:
                if path not in self.modules:
                    module = ct.CDLL(path)
                    api = getattr(module, 'efz_cpu_rules_v2', None) or module.efz_cpu_rules_v1
                    api.restype = ct.c_void_p
                    self.modules[path] = module, api()
                rules = self.modules[path][1]
            for char in pilot_chars(pilot, settings['chars'], settings.get('focus')):
                file = settings['combos'].get(char) if combos else None
                self.entries[pilot, char] = Entry(NAMES.index(char), level, rules,
                                                   os.fsencode(file) if file else None)
        lib.efz_cpu_create.restype = ct.c_void_p
        lib.efz_cpu_create.argtypes = [ct.c_char_p, ct.c_int, ct.c_int, ct.c_char_p, ct.c_size_t]
        lib.efz_cpu_destroy.argtypes = [ct.c_void_p]
        lib.efz_cpu_destroy.restype = None
        lib.efz_cpu_play.argtypes = [ct.c_void_p, ct.POINTER(Entry), ct.c_uint32, ct.c_int,
                                     ct.POINTER(Result), ct.c_char_p, ct.c_size_t]
        lib.efz_cpu_play.restype = ct.c_int
        self.env = lib.efz_cpu_create(os.fsencode(settings['data']), settings['rounds'],
                                      settings['max_frames'], self.error, len(self.error))
        if not self.env:
            raise RuntimeError(self.error.value.decode(errors='replace'))
        if agent := settings.get('agent'):
            lib.efz_cpu_agent.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_int, ct.c_char_p, ct.c_size_t]
            lib.efz_cpu_agent.restype = ct.c_int
            char = NAMES.index(agent['char'])
            if lib.efz_cpu_agent(self.env, os.fsencode(agent['path']), char, self.error, len(self.error)):
                self.close()
                raise RuntimeError(self.error.value.decode(errors='replace'))
            self.entries[agent['name'], agent['char']] = Entry(char, 0, None, None)

    def close(self):
        self.lib.efz_cpu_destroy(self.env)
        self.env = None

    def play(self, game):
        pair = (Entry * 2)(self.entries[game.p1, game.char1], self.entries[game.p2, game.char2])
        result = Result()
        if self.lib.efz_cpu_play(self.env, pair, game.seed, self.stage, ct.byref(result),
                                self.error, len(self.error)):
            raise RuntimeError(f"{game}: {self.error.value.decode(errors='replace')}")
        # 1 and 2 are the actual seats. A frame cap is a separate outcome.
        winner = result.winner + 1 if result.winner >= 0 else 'timeout'
        return (*game, winner, result.frames,
                *(n for name in METRICS for n in getattr(result, name)))


_runner = None


def work(job):
    global _runner
    settings, game = job
    if _runner is None:
        _runner = Runner(settings)
    return _runner.play(game)


def simulate(settings, games, jobs):
    if jobs == 1:
        runner = Runner(settings)
        try:
            for game in games:
                yield runner.play(game)
        finally:
            runner.close()
    else:
        with ProcessPoolExecutor(jobs) as pool:
            # Bound queued work on large sweeps. map retains deterministic CSV order.
            while batch := list(itertools.islice(games, jobs * 16)):
                yield from pool.map(work, zip(itertools.repeat(settings), batch))


def read_matches(path, expected):
    with path.open(newline='') as f:
        reader = csv.DictReader(f)
        if reader.fieldnames != FIELDS:
            raise ValueError(f'unexpected columns in {path}')
        for i, row in enumerate(reader):
            if i >= len(expected) or [row[k] for k in Game._fields] != list(map(str, expected[i])):
                raise ValueError(f'schedule mismatch in {path} at match {i+1}')
            if None in row or None in row.values() or row['winner'] not in ('1', '2', 'timeout'):
                raise ValueError(f'invalid match {i+1} in {path}')
            yield row


def summarize(rows):
    totals, cells = defaultdict(lambda: defaultdict(int)), defaultdict(lambda: defaultdict(int))
    for row in rows:
        for side, opp in (('1', '2'), ('2', '1')):
            a, b = row['p'+side], row['p'+opp]
            x, y = row['char'+side], row['char'+opp]
            groups = []
            if side == '1' or a != b:
                groups.append(totals[a, b])
            if side == '1' or (a, x) != (b, y):
                groups.append(cells[a, b, x, y])
            outcome = ('timeouts' if row['winner'] == 'timeout' else
                       'wins' if row['winner'] == side else 'losses')
            for stats in groups:
                stats['matches'] += 1
                stats[outcome] += 1
                stats['frames'] += int(row['frames'])
                for metric in ('rounds', 'damage', 'openings', 'recoil', 'routes'):
                    stats[metric] += int(row[metric+side])
                    stats['opp_'+metric] += int(row[metric+opp])
    return totals, cells


def rate(stats):
    decided = stats['wins'] + stats['losses']
    return f"{100 * stats['wins'] / decided:.2f}" if decided else ''


def report(out, games, settings):
    totals, cells = summarize(read_matches(out / 'matches.csv', games))
    columns = ['matches', 'wins', 'losses', 'timeouts', 'frames', 'rounds', 'opp_rounds',
               'damage', 'opp_damage', 'openings', 'opp_openings', 'recoil', 'opp_recoil',
               'routes', 'opp_routes']
    for file, table, extra in [('versions', totals, []), ('matrix', cells, ['char', 'opponent'])]:
        with (out / (file + '.csv')).open('w', newline='') as f:
            writer = csv.writer(f)
            writer.writerow(['cpu', 'opponent_cpu', *extra, 'win_pct', *columns])
            for key, stats in sorted(table.items()):
                writer.writerow([*key, rate(stats), *(stats[k] for k in columns)])
    lines = ['# EFZ CPU matrix', '', 'Row win percentage, excluding frame limits. '
             'A dash means no decided matches. See matrix.csv for counts and combat stats.', '']
    fixed = settings.get('agent') or settings.get('focus')
    pilots = list(settings['pilots'])
    if settings.get('agent'):
        pilots.insert(0, fixed['name'])
    if fixed:
        a = fixed['name']
        opponents = pilots[1:]
        lines.extend([f"## {a} on {fixed['char']} · win rates (%)", '', '| CPU character | ' + ' | '.join(opponents) + ' |',
                      '|---|' + '---:|' * len(opponents)])
        with (out / 'win_rates.csv').open('w', newline='') as f:
            writer = csv.writer(f)
            writer.writerow(['cpu_character', *opponents])
            for y in ['all', *settings['chars']]:
                values = [rate(totals[a, b] if y == 'all' else cells[a, b, fixed['char'], y])
                          for b in opponents]
                writer.writerow([y, *values])
                lines.append('| ' + y + ' | ' + ' | '.join(v or '–' for v in values) + ' |')
        lines.append('')
    elif any(a != b for a, b in totals):
        lines.extend(['## Version win rates (%)', '', '| CPU | ' + ' | '.join(pilots) + ' |',
                      '|---|' + '---:|' * len(pilots)])
        with (out / 'win_rates.csv').open('w', newline='') as f:
            writer = csv.writer(f)
            writer.writerow(['cpu', *pilots])
            for a in pilots:
                values = [rate(totals[a, b]) if (a, b) in totals else '' for b in pilots]
                writer.writerow([a, *values])
                lines.append('| ' + a + ' | ' + ' | '.join(v or '–' for v in values) + ' |')
        lines.append('')
    for (a, b), stats in sorted(totals.items()):
        if a != b and pilots.index(a) > pilots.index(b):
            continue
        summary = (f"{a} vs {b}   {stats['wins']}W {stats['losses']}L "
                   f"{stats['timeouts']} capped   {rate(stats) + '%' if rate(stats) else 'n/a'}")
        if a == b:
            summary = f"{a} self-play   {stats['matches']} matches   {stats['timeouts']} capped"
        print(summary)
        if fixed:
            lines.append('- ' + summary)
            continue
        chars = settings['chars']
        lines.extend(['## ' + summary, '', '| ' + a + ' \\ ' + b + ' | ' + ' | '.join(chars) + ' |',
                      '|---|' + '---:|' * len(chars)])
        for x in chars:
            values = [rate(cells[a, b, x, y]) or '–' for y in chars]
            lines.append('| ' + x + ' | ' + ' | '.join(values) + ' |')
        lines.append('')
    (out / 'report.md').write_text('\n'.join(lines), encoding='utf-8')
    pairs = []
    for (a, b), stats in totals.items():
        grid = {f'{x} {y}': s for (p, q, x, y), s in cells.items() if (p, q) == (a, b) and s['matches']}
        pairs.append([a, b, stats, grid])
    content = {key: settings[key] for key in ('chars', 'rounds', 'stage', 'seeds', 'mirrors')}
    content['pilots'] = pilots
    if fixed:
        content['fixed'] = {k: fixed[k] for k in ('name', 'char')}
    content['pairs'] = pairs
    template = Path(__file__).with_suffix('.html').read_text(encoding='utf-8')
    payload = json.dumps(content, separators=(',', ':')).replace('<', r'\u003c')
    (out / 'report.html').write_text(template.replace('__MATRIX_DATA__', payload), encoding='utf-8')


def agent_info(path):
    # The schedule needs the fixed character even for --dry-run. The game
    # validates the complete file when loading it in each worker.
    with path.open('rb') as f:
        if f.read(8) != b'EFZAGENT':
            raise ValueError(f'not an EFZ agent file: {path}')
        f.read(4)
        size = int.from_bytes(f.read(4), 'little')
        if not 0 < size <= 1024 * 1024:
            raise ValueError(f'invalid agent header: {path}')
        fields = dict(line.split('=', 1) for line in f.read(size).decode().splitlines() if '=' in line)
    char = int(fields.get('character', -1))
    if not 0 <= char < len(NAMES):
        raise ValueError('--agent needs a file with a fixed character')
    name = re.sub('[^a-zA-Z0-9_.-]', '_', fields.get('version') or path.stem)
    return dict(name=f'{NAMES[char]}-{name}', char=NAMES[char], path=str(path.resolve()))


def settings_for(args):
    if not args.data and not args.dry_run:
        raise ValueError('set EFZ_DIR or supply --data')
    if not args.dry_run and not (args.data / 'system/effect/effect.dat').is_file():
        raise ValueError(f'no EFZ game data in {args.data}')
    if min(args.jobs, args.seeds, args.max_frames) < 1 or args.seed < 0 or args.seed + args.seeds > 2**32:
        raise ValueError('jobs, seeds and max-frames must be positive, seed range must fit uint32')
    if args.max_frames > 2**31 - 1:
        raise ValueError('max-frames must fit int32')
    chars = ROSTER if args.chars == ['all'] else args.chars
    if len(set(chars)) != len(chars) or not set(chars) <= set(NAMES):
        raise ValueError('use distinct characters from ' + ' '.join(NAMES) + ' or all')
    agent = agent_info(args.agent) if args.agent else None
    if args.focus and (len(args.versions) < 2 or len(args.levels or []) > 1):
        raise ValueError('--focus needs at least two versions and one level group')
    if args.mirrors and (agent or args.focus):
        chars = [agent['char'] if agent else args.focus]
    paths = {'rules': args.build / ('efz-cpu-rules' + EXT), 'stock': None}
    for pair in args.load:
        name, sep, path = pair.partition('=')
        if not sep or not re.fullmatch(r'[a-zA-Z0-9_][a-zA-Z0-9_.-]*', name) or name in paths:
            raise ValueError(f'invalid or duplicate --load {pair}, expected NAME=FILE')
        paths[name] = Path(path)
    groups, pilots = [], {}
    for level in args.levels or [4]:
        group = []
        for spec in args.versions:
            name, sep, fixed = spec.partition(':')
            if sep and (args.levels or fixed not in ('1', '2', '3', '4')):
                raise ValueError('use either --levels or individual :1 through :4 suffixes')
            skill = int(fixed) if sep else level
            combos = args.combos or name.endswith('+combo')
            name = name.removesuffix('+combo')
            if name not in paths:
                raise ValueError(f'unknown CPU {name}, choose stock, rules or --load NAME=FILE')
            key = f"{name}{'+combo' if combos else ''}:{skill}"
            if key in pilots:
                raise ValueError(f'duplicate pilot {key}')
            group.append(key)
            path = paths[name]
            pilots[key] = [str(path.resolve()) if path else None, skill, combos]
        groups.append(group)
    focus = None
    if args.focus:
        focus = dict(name=groups[0].pop(0), char=args.focus)
    files = {}
    for pilot, (_, _, combos) in pilots.items():
        if not combos:
            continue
        for char in pilot_chars(pilot, chars, focus):
            files[char] = str((args.combo_dir / (char + '.efzagent')).resolve())
    engine = str((args.build / ('efz-cpu-matrix' + EXT)).resolve())
    config = dict(engine=engine, data=str(args.data.resolve()) if args.data else None, chars=chars, groups=groups,
                  pilots=pilots, combos=files, stage=args.stage, rounds=args.rounds,
                  seed=args.seed, seeds=args.seeds, max_frames=args.max_frames, mirrors=args.mirrors)
    if agent:
        config['agent'] = agent
    if focus:
        config['focus'] = focus
    return config


def run(args):
    if args.save_version:
        src = args.build / ('efz-cpu-rules' + EXT)
        args.save_version.parent.mkdir(parents=True, exist_ok=True)
        with src.open('rb') as f, args.save_version.open('xb') as dst:
            shutil.copyfileobj(f, dst)
        print('Saved rules to', args.save_version)
        return
    settings = settings_for(args)
    games = list(schedule(settings['groups'], settings['chars'], args.seed, args.seeds, args.mirrors,
                          settings.get('agent') or settings.get('focus')))
    print(f"{len(games)} matches, first to {args.rounds}, {args.jobs} worker(s)", flush=True)
    if args.dry_run:
        return
    paths = {settings['engine'], *settings['combos'].values()}
    if args.agent:
        paths.add(settings['agent']['path'])
    paths.update(path for path, _, _ in settings['pilots'].values() if path)
    fingerprints = {p: hashlib.sha256(Path(p).read_bytes()).hexdigest() for p in sorted(paths)}
    manifest = dict(settings=settings, sha256=fingerprints, format=1)
    out = args.out
    out.mkdir(parents=True, exist_ok=True)
    config = out / 'run.json'
    raw = out / 'matches.csv'
    start = 0
    if args.resume:
        if json.loads(config.read_text()) != manifest:
            raise ValueError('configuration or build changed, use a new --out directory')
        start = sum(1 for _ in read_matches(raw, games))
        print(f'Resuming after {start} matches')
    else:
        if config.exists() or raw.exists():
            raise ValueError(f'{out} already contains a run, use --resume or another --out')
        config.write_text(json.dumps(manifest, indent=2) + '\n')
    with raw.open('a' if args.resume else 'x', newline='') as f:
        writer = csv.writer(f)
        if not args.resume:
            writer.writerow(FIELDS)
            f.flush()
        if start < len(games):
            pending = itertools.islice(games, start, None)
            rows = simulate(settings, pending, min(args.jobs, len(games) - start))
            for i, result in enumerate(rows, start + 1):
                writer.writerow(result)
                f.flush()
                if i == len(games) or i % max(1, len(games) // 20) == 0:
                    print(f'{i}/{len(games)}', file=sys.stderr, flush=True)
    report(out, games, settings)
    print(out / 'report.html')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--build', type=Path, default=ROOT / 'build/headless')
    parser.add_argument('--data', type=Path, default=os.getenv('EFZ_DIR') or os.getenv('EFZ_DATA'))
    fixed = parser.add_mutually_exclusive_group()
    fixed.add_argument('--focus', type=str.lower, choices=NAMES, metavar='CHAR',
                       help='fix the first CPU to this character against the others on --chars')
    fixed.add_argument('--agent', type=Path, help='fixed-character .efzagent against each CPU version')
    parser.add_argument('--versions', nargs='+', default=['rules', 'stock'],
                        help='stock, rules or loaded names, optionally +combo and :LEVEL')
    parser.add_argument('--save-version', type=Path, help='archive the current rules module and exit')
    parser.add_argument('--load', action='append', default=[], metavar='NAME=FILE')
    parser.add_argument('--levels', nargs='+', type=int, choices=range(1, 5))
    parser.add_argument('--combos', action='store_true', help='give all pilots the community combo files')
    parser.add_argument('--combo-dir', type=Path, default=ROOT / 'agents/cpu')
    parser.add_argument('--chars', nargs='+', default=['ayu', 'ikumi'], type=str.lower,
                        help='character names or all for the regular roster')
    parser.add_argument('--mirrors', action='store_true', help='only compare the same character')
    parser.add_argument('--seed', type=int, default=1, help='first seed')
    parser.add_argument('--seeds', type=int, default=1, help='number of seeds per seat')
    parser.add_argument('--rounds', type=int, choices=(1, 2, 3), default=2, help='rounds to win')
    parser.add_argument('--stage', type=int, choices=range(23), default=0)
    parser.add_argument('--max-frames', type=int, default=60000)
    parser.add_argument('--jobs', '-j', type=int, default=1)
    parser.add_argument('--out', type=Path, default=ROOT / 'tmp/cpu-matrix')
    parser.add_argument('--resume', action='store_true')
    parser.add_argument('--dry-run', action='store_true', help='print match count and exit')
    try:
        run(parser.parse_args())
    except (ValueError, RuntimeError, AttributeError, OSError) as ex:
        parser.error(str(ex))


if __name__ == '__main__':
    main()
