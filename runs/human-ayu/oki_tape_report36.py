"""oki_tape36.py's rows, summed: each planner variant beside what was recorded."""
import json, sys, collections
import numpy as np
rows = [json.loads(l) for f in sys.argv[1:] for l in open(f)]
names = list(rows[0]['plans'])
def riser(r):
    a = int(r['riser'], 16)
    return 'move' if a >= 0xc8 else 'jump' if a in (4, 5, 6, 7, 9, 0xe, 0xf, 0x10) else 'guard'
def stats(draws):
    n = len(draws)
    if not n: return None
    atk = draws
    t = [d.get('touch') for d in draws]
    return dict(n=n,
                planned=round(np.mean([d.get('kind', 'plan') in ('plan',) or isinstance(d.get('kind'), int) for d in draws]), 2),
                nothing=round(np.mean([d.get('kind') in ('nothing', 'apart', 'none') for d in draws]), 2),
                own=round(np.mean([d.get('kind') == 'own' for d in draws]), 2),
                wait=round(np.mean([d.get('kind') == 'wait' for d in draws]), 2),
                touch2=round(np.mean([x is not None and x <= 2 for x in t]), 2),
                touch4=round(np.mean([x is not None and x <= 4 for x in t]), 2),
                touch16=round(np.mean([x is not None and x <= 16 for x in t]), 2),
                hit_first=round(np.mean([d.get('first', 0) > 0 for d in draws]), 2),
                hit_back=round(np.mean([d.get('first', 0) < 0 for d in draws]), 2),
                swing=round(np.mean([d.get('swing', 0) for d in draws])))
def table(title, pick):
    rs = [r for r in rows if pick(r)]
    if not rs: return
    print(f'\n{title}: {len(rs)} knockdowns')
    cols = [('recorded', stats([r['recorded'] for r in rs]))] + [(n, stats([d for r in rs for d in r['plans'][n]])) for n in names]
    keys = ['planned', 'nothing', 'own', 'wait', 'touch2', 'touch4', 'touch16', 'hit_first', 'hit_back', 'swing']
    print('%-10s' % '', *['%-9s' % c for c, _ in cols])
    for k in keys:
        print('%-10s' % k, *['%-9s' % (s.get(k, '') if s else '') for _, s in cols])
table('all', lambda r: True)
table('start within 100 px', lambda r: r['distance'] <= 100)
table('start beyond 100 px', lambda r: r['distance'] > 100)
for c in ('guard', 'move', 'jump'):
    table(f'riser: {c}', lambda r, c=c: riser(r) == c)
for s in sorted({r['session'] for r in rows}):
    table(f'session {s}', lambda r, s=s: r['session'] == s)
# kinds drawn
for n in names:
    c = collections.Counter(str(d.get('kind')) for r in rows for d in r['plans'][n])
    print(n, 'kinds drawn:', dict(c.most_common(12)))
