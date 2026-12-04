"""Okizeme, knockdown by knockdown: the agent in the tester's games beside people's Ayu."""
import csv, glob, json, os, sys, collections
import numpy as np
import os
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(HERE)), 'python'))
import tactics

def recs_of(c, controls):
    m = tactics.measure(c[:, tactics.OBS], controls)
    live = (c[:, 2] == 0) & (c[:, 3] == 0)
    return m, int(live.sum())

def summarize(name, oki, ends, frames):
    mins = frames / 3840
    n = len(oki)
    d = np.array([r['distance'] for r in oki]); ct = np.array([r['contact'] for r in oki])
    res = np.array([r['result'] for r in oki]); sw = np.array([r['swing'] for r in oki])
    choice = np.array([r['choice'] for r in oki]); mix = np.array([r['mix'] for r in oki])
    meaty = np.array([r['meaty'] for r in oki])
    close = d <= 100
    big = [e for e in ends if e['damage'] >= 1000]
    out = dict(name=name, minutes=round(mins, 1), knockdowns=n, per_min=round(n / mins, 2),
               close=round(close.mean(), 3), close_per_min=round(close.sum() / mins, 2),
               meaty=round(meaty.mean(), 3),
               contact4=round(((ct >= 0) & (ct <= 4)).mean(), 3),
               contact16=round(((ct >= 0) & (ct <= 16)).mean(), 3),
               no_contact96=round((ct < 0).mean(), 3),
               attacker_first=round((res == 'attacker').mean(), 3),
               defender_first=round((res == 'defender').mean(), 3),
               swing=round(sw.mean()), swing_per_min=round(sw.sum() / mins),
               swing_close=round(sw[close].mean()) if close.any() else None,
               swing_far=round(sw[~close].mean()) if (~close).any() else None,
               combos_per_min=round(len(ends) / mins, 2),
               big_end={k: round(np.mean([e['kind'] == k for e in big]), 3) for k in tactics.ENDINGS} if big else None,
               all_end={k: round(np.mean([e['kind'] == k for e in ends]), 3) for k in tactics.ENDINGS} if ends else None)
    out['riser'] = {k: [round((choice == k).mean(), 3), round((res[choice == k] == 'attacker').mean(), 2), round(sw[choice == k].mean())]
                    for k, _ in collections.Counter(choice).most_common()}
    out['mix'] = {k: [round((mix == k).mean(), 3), round((res[mix == k] == 'attacker').mean(), 2), round((res[mix == k] == 'defender').mean(), 2), round(sw[mix == k].mean())]
                  for k, _ in collections.Counter(mix).most_common(14)}
    # contact timing histogram among contacts
    hist = collections.Counter()
    for x in ct:
        hist['none' if x < 0 else '0-2' if x <= 2 else '3-4' if x <= 4 else '5-8' if x <= 8 else '9-16' if x <= 16 else '17-32' if x <= 32 else '33+'] += 1
    out['contact_hist'] = {k: round(hist[k] / n, 3) for k in ('0-2', '3-4', '5-8', '9-16', '17-32', '33+', 'none')}
    # by contact timing: who hits first, swing
    out['by_timing'] = {}
    for k, lo, hi in (('0-4', 0, 4), ('5-16', 5, 16), ('17-96', 17, 96), ('none', -1, -1)):
        m = (ct >= lo) & (ct <= hi)
        if m.any():
            out['by_timing'][k] = [int(m.sum()), round((res[m] == 'attacker').mean(), 2), round((res[m] == 'defender').mean(), 2), round(sw[m].mean())]
    return out

out = []
for tag in sys.argv[1:]:
    if tag.startswith('rec:'):
        oki, ends, frames = [], [], 0
        for f in sorted(glob.glob(tag[4:] + '/*.npz')):
            z = np.load(f); meta = json.load(open(f[:-4] + '.json'))
            a = meta['agent']
            m, fr = recs_of(z['obs'][:, a], z['controls'][:, a])
            oki += m['oki_off']; ends += m['ends_off']; frames += fr
        out.append(summarize(tag, oki, ends, frames))
    else:
        ds = tag
        rows = [r for r in csv.DictReader(open(ds + '/matches.csv', encoding='utf-8')) if r['in_sync'] == '1']
        who = {(r['id'], r['side']): r['player'] for r in csv.DictReader(open(os.path.join(os.path.dirname(os.path.dirname(ds.rstrip('/'))), 'players.csv'), encoding='utf-8'))}
        per = collections.defaultdict(lambda: [[], [], 0, 0, 0])
        for r in rows:
            with np.load(f"{ds}/{r['id']}-{r['side']}.npz") as z:
                m, fr = recs_of(z['obs'], z['input'])
            for key in ('all', who.get((r['id'], r['side']), 'unnamed')):
                p = per[key]; p[0] += m['oki_off']; p[1] += m['ends_off']; p[2] += fr; p[3] += 1
                p[4] += int(r['winner'] == r['side'])
        out.append(summarize('people: all (%d matches)' % per['all'][3], *per['all'][:3]))
        top = sorted(((k, v) for k, v in per.items() if k not in ('all', 'unnamed') and v[3] >= 40), key=lambda kv: -kv[1][4] / kv[1][3])
        for k, v in top[:4]:
            out.append(summarize('player %s (%d matches, %.0f%% won)' % (k, v[3], 100 * v[4] / v[3]), *v[:3]))
for o in out:
    print(json.dumps(o))
