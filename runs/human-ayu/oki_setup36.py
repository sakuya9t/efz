"""Around each knockdown of Ayu's opponent: how long it lasts, when Ayu is free, where it stands, when it first moves."""
import csv, glob, json, sys, collections
import numpy as np
import os
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(HERE)), 'python'))
import tactics
from tactics import Side, _runs, _first, DOWN, FIRST_OWN, VALUE

def knockdowns(c):
    me, opp = Side(c, 0), Side(c, 1)
    live = (c[:, 16] == 0) & (c[:, 17] == 0); dx = np.abs(c[:, 18]) * 640
    T = len(me.act); out = []
    starts, ends = _runs(np.isin(opp.act, DOWN))
    react = ((opp.act >= 0x32) & (opp.act < 0x60))
    for s, w in zip(starts, ends):
        if w + VALUE >= T or not live[s:w + VALUE].all() or 0x32 <= opp.act[w] < 0x96:
            continue
        f = _first(me.free, s, w + 1)            # Ayu first free
        m = _first(me.acts, s, w + 40)           # Ayu's first move, jump or dash from the knockdown on
        # was Ayu in a move of its own (the ender) when the knockdown began, and since when hit reaction
        r0 = s
        while r0 > 0 and react[r0 - 1]: r0 -= 1
        out.append(dict(length=int(w - s), free_at=int(f - s) if f is not None else 999,
                        first_act=int(m - s) if m is not None else 999,
                        dist_start=float(dx[s]), dist_rise=float(dx[w]),
                        air_start=bool(me.air[s]), busy_start=bool(me.act[s] >= FIRST_OWN),
                        combo=bool(r0 < s), swing=float((opp.hp[w] - opp.hp[w + VALUE]) - (me.hp[w] - me.hp[w + VALUE]))))
    return out

def show(name, ks):
    a = lambda k: np.array([x[k] for x in ks], float)
    q = lambda v: [round(float(np.percentile(v, p))) for p in (10, 25, 50, 75, 90)]
    fa = a('first_act'); free = a('free_at'); L = a('length')
    left = L - np.minimum(fa, L)   # frames left to the rise when it first acts
    print(name, 'n', len(ks))
    print('  knockdown length q', q(L), '| Ayu free at q', q(free), '| first act at q', q(fa), '| frames left when it first acts q', q(left))
    print('  never acts before rise+40: %.2f | acts within 10 of being free: %.2f | reaction (first act - free) q %s' % ((fa >= 999).mean(), ((fa - free) <= 10).mean(), q((fa - free)[fa < 999])))
    print('  dist at start q', q(a('dist_start')), '| at rise q', q(a('dist_rise')), '| in air at start %.2f busy at start %.2f after own combo %.2f' % (a('air_start').mean(), a('busy_start').mean(), a('combo').mean()))
    ds, dr, sw = a('dist_start'), a('dist_rise'), a('swing')
    for lo, hi in ((0, 60), (60, 100), (100, 160), (160, 240), (240, 999)):
        m = (ds >= lo) & (ds < hi)
        if m.any(): print('    start dist %3d-%3d: share %.2f, close at rise %.2f, swing %+.0f' % (lo, hi, m.mean(), (dr[m] <= 100).mean(), sw[m].mean()))
    for lo, hi in ((0, 12), (12, 24), (24, 40), (40, 60), (60, 999)):
        m = (left >= lo) & (left < hi)
        if m.any(): print('    frames left at first act %3d-%3d: share %.2f, swing %+.0f' % (lo, hi, m.mean(), sw[m].mean()))

for tag in sys.argv[1:]:
    ks = []
    if tag.startswith('rec:'):
        for f in sorted(glob.glob(tag[4:] + '/*.npz')):
            z = np.load(f); a = json.load(open(f[:-4] + '.json'))['agent']
            ks += knockdowns(z['obs'][:, a][:, tactics.OBS])
    else:
        rows = [r for r in csv.DictReader(open(tag + '/matches.csv', encoding='utf-8')) if r['in_sync'] == '1']
        for r in rows[::3]:
            with np.load(f"{tag}/{r['id']}-{r['side']}.npz") as z:
                ks += knockdowns(z['obs'][:, tactics.OBS])
    show(tag, ks)
