"""The agent as the game plays it, at the tester's recorded knockdowns, against the tester's recorded inputs.

Each fight is played again from its record. For each knockdown of P2 the game is taken back to WARM frames
before it; each agent file's player (the game's own: its routes, its okizeme planner, its guard) sees those
frames with the recorded inputs played for it, then plays P1 itself from the knockdown's first frame, the
tester's recorded inputs going on for P2, to SWING frames past the rising. Each play is read for
the first touch on the riser, who is hit first by rise + 40, the HP either way by rise + 64. --budget: the
routes' plans as a machine with that much time makes them (the tester's: three plans in four not done).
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
AFTER, SWING = 40, 64


def read_play(views_fn, w):
    """views_fn(t) -> P1's view after frame t - 1 (before frame t), for t in [s, w + SWING]."""
    touch = first = None
    v0 = views_fn(w - 2)
    stun = [v0[20] > 0, v0[52] > 0]
    thrown = [int(v0[18]) in THROWN, int(v0[50]) in THROWN]
    was_guard = int(v0[50]) in GUARDS
    for t in range(w - 1, w + AFTER + 1):
        v = views_fn(t)
        s = [v[20] > 0, v[52] > 0]
        th = [int(round(v[18])) in THROWN, int(round(v[50])) in THROWN]
        began = [(s[k] and not stun[k]) or (th[k] and not thrown[k]) for k in (0, 1)]
        guard = int(round(v[50])) in GUARDS
        if touch is None and (began[1] or (guard and not was_guard)):
            touch = t - w
        if first is None and (began[0] or began[1]):
            first = 1 if began[1] else -1
        stun, thrown, was_guard = s, th, guard
    a, b = views_fn(w), views_fn(w + SWING)
    swing = round(float((a[40] - b[40]) - (a[8] - b[8])) * 9999)
    return dict(touch=touch, first=first or 0, swing=swing)

WARM = 60


def fight_job(job):
    fight, recordings, data, files, draws, lib, budget = job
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
    T = len(inputs)
    act = np.rint(views[:, 50]).astype(int)
    live = (views[:, 2] == 0) & (views[:, 3] == 0)
    down = np.isin(act, DOWN)
    points = []
    for s in range(WARM + 1, T):
        if not (down[s] and not down[s - 1]):
            continue
        w = s
        while w < T and down[w]:
            w += 1
        if w + SWING + 1 >= T or not live[s - WARM:w + SWING + 1].all() or views[w + SWING, 1] != views[s - WARM, 1]:
            continue
        if 0x32 <= act[w] < 0x96:
            continue
        points.append((s, w))
    env = world(data, header)
    agents = {name: NativeAgent(path) for name, path in files}
    for a in agents.values():
        a.attach(env, 0, 0, seed=1)
        if budget:
            a.plan_budget(budget[0], True, budget[1])
    current, rows = 0, []
    try:
        for s, w in points:
            while current < s - WARM:
                env.step(inputs[current:current + 1])
                current += 1
            np.testing.assert_allclose(env.obs[0, 0], views[s - WARM], rtol=0, atol=1e-6)
            state = env.save_state(0)
            row = dict(session=header['session'], fight=header['fight'], opponent=header['players'][1]['name'], s=int(s),
                       length=int(w - s), distance=round(abs(float(views[s, 4])) * 640),
                       distance_rise=round(abs(float(views[w, 4])) * 640), riser=hex(int(act[w])),
                       recorded=read_play(lambda t: views[t], w), plans={})
            for name, agent in agents.items():
                out = []
                for k in range(draws):
                    env.load_state(0, state)
                    agent.stats()
                    agent.reset(1000 * header['fight'] + 10 * s + k)
                    trace = {}
                    for t in range(s - WARM, w + SWING + 1):
                        v = env.obs[0, 0].copy()
                        trace[t] = v
                        x = agent.step(v, True)
                        if t < s:
                            x = int(inputs[t, 0])
                        agent.played(x)
                        env.step(np.array([[x, inputs[t, 1]]], np.uint8))
                    trace[w + SWING + 1] = env.obs[0, 0].copy()
                    st = agent.stats()
                    rec = read_play(lambda t: trace[t], w)
                    rec.update(kind='plan' if st.get('oki_played') else 'nothing' if st.get('oki_nothing') else 'own',
                               asked=int(st.get('oki_asked', 0)), dist_rise=round(abs(float(trace[w][4])) * 640))
                    out.append(rec)
                row['plans'][name] = out
            env.load_state(0, state)
            rows.append(row)
    finally:
        env.close()
    return rows


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--session', type=Path, action='append', required=True)
    p.add_argument('--recordings', type=Path, action='append', required=True)
    p.add_argument('--data', default='/home/sakuya/data/efz-game/EFZ')
    p.add_argument('--file', action='append', required=True, metavar='NAME=PATH')
    p.add_argument('--draws', type=int, default=3)
    p.add_argument('--lib')
    p.add_argument('--budget', help='COST,OWN')
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--workers', type=int, default=4)
    p.add_argument('--limit', type=int, default=0)
    a = p.parse_args()
    files = [tuple(f.split('=', 1)) for f in a.file]
    budget = tuple(int(x) for x in a.budget.split(',')) if a.budget else None
    jobs = [(str(f), str(r), a.data, files, a.draws, a.lib, budget) for s, r in zip(a.session, a.recordings) for f in sorted(s.glob('fight-*.jsonl'))]
    if a.limit:
        jobs = jobs[:a.limit]
    with ProcessPoolExecutor(a.workers) as pool, a.out.open('w') as out:
        for rows in pool.map(fight_job, jobs):
            for row in rows:
                print(json.dumps(row), file=out)
            out.flush()
