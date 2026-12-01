"""The agent as the game plays it, from moments of the tester's records, against the tester's recorded inputs.

    python runs/human-ayu/tape37.py --kind air|recover|high|grab --session DIR --recordings DIR
        --file NAME=PATH ... --out OUT.jsonl [--draws 3] [--workers 4]

Each fight is played again from its record. For each moment of a kind the game is taken back to WARM frames
before it; each agent file's player (the game's own) sees those frames with the recorded inputs played for it,
then plays P1 itself from the moment's start, the tester's recorded inputs going on for P2, to its end. The
kinds, what a round 37 reaction answers:

  air      a jump of the agent's in which it pressed an air normal at an opponent on the ground within 160 px:
           from the take-off to 30 frames past the recorded landing. Read: its first air normal's height, and
           what came first, its hit, the opponent's guard, or a hit on it; the HP either way.
  recover  an air recovery of the agent's with the opponent within 130 px: from 50 frames before it to 150
           after. Read: whether it recovered, whether it was hit after, the HP either way.
  high     a hit on the agent by a move only a standing guard stops, the opponent on the ground: from 50
           frames before to 20 after. Read: guarded or hit, the HP lost.
  grab     EX Nanase's hold of the agent: from 30 frames before to its end. Read: escaped or not, the HP lost.

The tester's inputs after the plays part are those of another game: only what follows at once is read.
"""
import argparse, json, os, sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import numpy as np
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[1] / 'python'))

DOWN = (0x60, 0x61, 0x62, 0x63)
GUARDS = tuple(range(0x96, 0x9d)) + (0xa8, 0xa9, 0xaa)
THROWN = tuple(range(0x64, 0x7a))
RECOVERY = (0x9d, 0x9e)
AIR_FREE = (4, 5, 6, 7, 8, 9, 0xe, 0xf, 0x10)
WARM = 60
EXNANASE, HOLD, ESCAPED = 12, 0xfe, 0x102


def highs():
    """Per character number: its moves only a standing guard stops (framedata.json)."""
    import tactics
    return {c: {m for m, g in h.items() if g == 'high'} for c, h in tactics.guards().items()}


def points(kind, views, inputs):
    act, oact = np.rint(views[:, 18]).astype(int), np.rint(views[:, 50]).astype(int)
    air, oair = views[:, 39] > 0, views[:, 71] > 0
    stun, ostun = views[:, 20] > 0, views[:, 52] > 0
    live = (views[:, 2] == 0) & (views[:, 3] == 0)
    dx = np.abs(views[:, 13] - views[:, 45]) * 320
    T = len(inputs)
    out = []
    if kind == 'air':
        t = 1
        while t < T:
            if air[t] and not air[t - 1] and not stun[t]:
                e = t
                while e < T and air[e]:
                    e += 1
                press = [u for u in range(t, e) if act[u] in (0xcf, 0xd0, 0xd1, 0xd4) and act[u - 1] != act[u]
                         and not oair[u] and not ostun[u] and oact[u] not in DOWN and dx[u] <= 160]
                if press and not stun[t:press[0]].any() and act[t] in AIR_FREE:
                    out.append((t, min(e + 30, T - 2), dict(press=int(press[0] - t), land=int(e - t))))
                t = e
            t += 1
    elif kind == 'recover':
        for t in range(1, T):
            if act[t] in RECOVERY and act[t - 1] not in RECOVERY and dx[t] <= 130:
                out.append((t - 50, min(t + 150, T - 2), dict(at=50)))
    elif kind == 'high':
        table = highs().get(int(round(float(views[0, 66]))), set())
        for t in range(1, T):
            if stun[t] and not stun[t - 1] and oact[t] in table and not oair[t] and not air[t - 1]:
                out.append((t - 50, min(t + 20, T - 2), dict(at=50, move=hex(int(oact[t])))))
    elif kind == 'grab':
        if int(round(float(views[0, 66]))) == EXNANASE:
            for t in range(1, T):
                if oact[t] == HOLD and oact[t - 1] != HOLD:
                    e = t
                    while e < T and (oact[e] in (0xfb, HOLD, 0xff, 0x101, ESCAPED, 0x12c, 0x12e, 0x132, 0x133, 0x13e, 0x13f)):
                        e += 1
                    out.append((t - 30, min(e + 30, T - 2), dict(at=30)))
    return [(s, e, m) for s, e, m in out if s - WARM > 1 and live[s - WARM:e + 1].all() and views[e, 1] == views[s - WARM, 1]]


def read(kind, tr, s, e, meta, table):
    """tr[t]: P1's view before frame t, t in [s, e + 1]."""
    v = np.stack([tr[t] for t in range(s, e + 2)])
    act, oact = np.rint(v[:, 18]).astype(int), np.rint(v[:, 50]).astype(int)
    stun, ostun = v[:, 20] > 0, v[:, 52] > 0
    guard, oguard = np.isin(act, GUARDS), np.isin(oact, GUARDS)
    thrown = np.isin(act, THROWN)
    y = -v[:, 14] * 240
    lost, dealt = float(v[0, 8] - v[-1, 8]) * 9999, float(v[0, 40] - v[-1, 40]) * 9999
    out = dict(lost=round(lost), dealt=round(dealt))
    n = len(v)
    if kind == 'air':
        first, height, pressed = 'nothing', None, None
        for k in range(1, n):
            if pressed is None and act[k] >= 0xc8 and act[k - 1] < 0xc8 and v[k, 39] > 0:
                pressed, height = k, float(y[k])
            if (stun[k] and not stun[k - 1]) or (thrown[k] and not thrown[k - 1]):
                first = 'was hit'
                break
            if ostun[k] and not ostun[k - 1]:
                first = 'hit'
                break
            if oguard[k] and not oguard[k - 1]:
                first = 'guarded'
                break
        out.update(first=first, height=height, pressed=pressed)
    elif kind == 'recover':
        a = meta['at']
        rec = [k for k in range(max(1, a - 30), n) if act[k] in RECOVERY and act[k - 1] not in RECOVERY]
        k0 = rec[0] if rec else a
        hit = any((stun[k] and not stun[k - 1]) or (thrown[k] and not thrown[k - 1]) for k in range(k0 + 1, min(n, k0 + 40)))
        out.update(recovered=bool(rec), hit_after=bool(hit), lost_after=round(float(v[k0, 8] - v[-1, 8]) * 9999),
                   dealt_after=round(float(v[k0, 40] - v[-1, 40]) * 9999))
    elif kind == 'high':
        a = meta['at']
        w = range(max(1, a - 12), min(n, a + 12))
        hit = any(stun[k] and not stun[k - 1] and oact[k] in table for k in w)
        g = any(guard[k] and not guard[k - 1] for k in w)
        out.update(hit=bool(hit), guarded=bool(g and not hit), lost=round(float(v[max(0, a - 12), 8] - v[-1, 8]) * 9999))
    elif kind == 'grab':
        out.update(escaped=bool((oact == ESCAPED).any()), held=bool((oact == HOLD).any()))
    return out


def fight_job(job):
    fight, recordings, data, files, draws, lib, kind = job
    if lib:
        os.environ['EFZ_ENV_LIBRARY'] = lib
    from efz_env.export import NativeAgent
    from human_approach29 import world
    with open(fight) as f:
        header = json.loads(f.readline())
    if header['players'][0]['name'] != 'ayu' or header['mode_name'] != 'vs human':
        return []
    with np.load(Path(recordings) / f"{header['session']}-{header['fight']:03}.npz") as d:
        views = np.concatenate((d['obs'][:, 0], d['final_obs'][None, 0]))
        inputs = d['controls']
    pts = points(kind, views, inputs)
    if not pts:
        return []
    table = highs().get(int(round(float(views[0, 66]))), set()) if kind == 'high' else None
    env = world(data, header)
    agents = {name: NativeAgent(path) for name, path in files}
    for a in agents.values():
        a.attach(env, 0, 0, seed=1)
    current, rows = 0, []
    try:
        for s, e, meta in pts:
            if s - WARM < current:
                continue
            while current < s - WARM:
                env.step(inputs[current:current + 1])
                current += 1
            np.testing.assert_allclose(env.obs[0, 0], views[s - WARM], rtol=0, atol=1e-6)
            state = env.save_state(0)
            row = dict(session=header['session'], fight=header['fight'], opponent=header['players'][1]['name'], s=int(s), e=int(e), meta=meta,
                       recorded=read(kind, {t: views[t] for t in range(s, e + 2)}, s, e, meta, table), plays={})
            for name, agent in agents.items():
                out = []
                for k in range(draws):
                    env.load_state(0, state)
                    # (a player of its own a draw: one that is reset keeps the match's
                    # accounts, and a draw would know how the one before went)
                    agent.attach(env, 0, 0, seed=1000 * header['fight'] + 10 * s + k)
                    trace = {}
                    for t in range(s - WARM, e + 1):
                        v = env.obs[0, 0].copy()
                        trace[t] = v
                        x = agent.step(v, True)
                        if t < s:
                            x = int(inputs[t, 0])
                        agent.played(x)
                        env.step(np.array([[x, inputs[t, 1]]], np.uint8))
                    trace[e + 1] = env.obs[0, 0].copy()
                    rec = read(kind, trace, s, e, meta, table)
                    st = agent.stats()
                    rec['react'] = {k[6:]: v for k, v in st.items() if k.startswith('react_') and v}
                    out.append(rec)
                row['plays'][name] = out
            env.load_state(0, state)
            rows.append(row)
    finally:
        env.close()
    return rows


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--kind', required=True, choices=('air', 'recover', 'high', 'grab'))
    p.add_argument('--session', type=Path, action='append', required=True)
    p.add_argument('--recordings', type=Path, action='append', required=True)
    p.add_argument('--data', default='/home/sakuya/data/efz-game/EFZ')
    p.add_argument('--file', action='append', required=True, metavar='NAME=PATH')
    p.add_argument('--draws', type=int, default=3)
    p.add_argument('--lib')
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--workers', type=int, default=4)
    p.add_argument('--limit', type=int, default=0)
    a = p.parse_args()
    files = [tuple(f.split('=', 1)) for f in a.file]
    jobs = [(str(f), str(r), a.data, files, a.draws, a.lib, a.kind) for s, r in zip(a.session, a.recordings) for f in sorted(s.glob('fight-*.jsonl'))]
    if a.limit:
        jobs = jobs[:a.limit]
    with ProcessPoolExecutor(a.workers) as pool, a.out.open('w') as out:
        for rows in pool.map(fight_job, jobs):
            for row in rows:
                print(json.dumps(row), file=out)
            out.flush()
