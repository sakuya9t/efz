"""Attach demonstrated contact positions to native routes and mine additional continuations."""
import argparse
from collections import defaultdict
import csv
import hashlib
import json
from pathlib import Path
import struct

import numpy as np

from approach29 import DELAY
from efz_env.export import MAGIC, _tensor, read_agent
from efz_env.history import action_labels
from efz_env.vec import character_names
from train_walk_response import portable

COLUMNS = [4,14,46,16,48,45,10,11,9,31,18,50,19,23]
OMITTED = {'ikumi','makoto','mayu','nayukib'}


def legacy_context(library, dataset, keys, t, delay):
    if hashlib.sha256(library.read_bytes()).hexdigest() != keys['source.library'].split('sha256:')[-1]:
        raise ValueError('Source library does not match the agent')
    meta,seen=[],set()
    with np.load(library) as z:
        for i,m in enumerate(json.loads(str(z['meta']))):
            seq=np.r_[np.uint8(m['prev']),z[f'inputs{i}']]
            actions=action_labels(seq)[1:].astype(np.uint8)
            key=(m['starter'],actions.tobytes())
            if key in seen:
                continue
            seen.add(key)
            k=len(meta)
            start,end=t['routes.offset'][k:k+2]
            if not np.array_equal(actions,t['routes.actions'][start:end]):
                raise ValueError('Route source alignment differs')
            meta.append(m)
    if len(meta)!=int(keys['routes']):
        raise ValueError('Wrong route count')
    ids=t['routes.pool.route']
    row_by_file=defaultdict(list)
    for i,k in enumerate(ids):
        m=meta[k]
        row_by_file[f"{m['id']}-{m['side']}.npz"].append(i)
    out=np.zeros((len(ids),len(COLUMNS)+1),np.float32)
    for file,rows in row_by_file.items():
        with np.load(dataset/file) as z:
            v=z['obs']
        for i in rows:
            m=meta[ids[i]]
            at=int(t['routes.pool.at'][i])
            j=m['start']+at
            if int(v[j,34]) != int(keys['character']) or int(v[j,18]) != t['routes.pool.starter'][i]:
                raise ValueError(f'Wrong replay or contact frame in {file} at {j}')
            q=min(j+delay,m['end']-1)
            out[i,:-1]=v[q,COLUMNS]
            out[i,-1]=max(0,m['damage']-float(v[q,38])*9999)
    return out


def mine(dataset):
    with (dataset/'matches.csv').open() as f:
        records=[r for r in csv.DictReader(f) if r['in_sync']=='1' and r['opponent'].lower() not in OMITTED]
    buckets={}
    opponents=character_names()
    for r in records:
        with np.load(dataset/f"{r['id']}-{r['side']}.npz") as z:
            v=z['obs']
            actions=action_labels(z['input']).astype(np.uint8)
        hits=np.rint(v[:,30].astype(float)*30).astype(int)
        ends=np.flatnonzero((hits==0)&(np.roll(hits,1)>0))
        ends=np.r_[ends,len(v)]
        events=np.flatnonzero((hits>np.r_[0,hits[:-1]])&(hits>0))
        last_move=last_end=-1
        for j in events:
            end=ends[ends.searchsorted(j+1)]
            move=int(v[j,18])
            if end==last_end and move==last_move:
                continue
            last_end,last_move=end,move
            q=j+DELAY
            if end<=q+6:
                continue
            hp=(float(v[end-1,38])-float(v[q,38]))*9999
            if hp<350:
                continue
            ctx=v[q,COLUMNS].astype(np.float32)
            # Retain a variety of contact geometries and first follow-ups. Limit
            # near-identical records from the same player's long replay series.
            later=actions[q:min(q+40,end)]
            pressed=np.flatnonzero(later>=9)
            if not len(pressed):
                continue
            key=(move,int(abs(ctx[0])*640//24),int(-ctx[1]*240//40),int(-ctx[2]*240//40),
                 abs(ctx[5])>.77,int(ctx[10]),int(later[pressed[0]]))
            if key in buckets and buckets[key][0]>=hp:
                continue
            # Each new move that hits will plan again with the full library.
            buckets[key]=(hp,ctx,actions[j:min(end,j+240)].copy(),opponents.index(r['opponent'].lower()))
    return buckets, len(records), len({row['id'] for row in records})


def build(base,archive,dest,expand,cpu=False):
    fmt,keys,t=read_agent(base)
    if cpu:
        # The CPU waits at least eight frames, capped by the policy delay.
        if 'routes:1' not in keys['modules'].split(',') or not int(keys['route_pool']):
            raise ValueError('Expected a routes:1 CPU file with a replan pool')
        library = archive/'combos'/f'{base.stem}.npz'
        dataset = archive/'datasets'/base.stem
        delay = min(int(keys['delay']), max(8, int(keys.get('route_confirm', 0))))
    else:
        library = archive/'combo-library-victims.npz'
        dataset = archive/'datasets/ayu'
        delay = DELAY
    ctx=legacy_context(library,dataset,keys,t,delay)
    info = {'original_routes': int(keys['routes']), 'original_rows': len(ctx)}
    manifest = dataset / 'matches.csv'
    keys['source.route_records'] = manifest.relative_to(archive).as_posix() + ' sha256:' + hashlib.sha256(manifest.read_bytes()).hexdigest()
    if expand:
        extra, sides, games = mine(archive / 'datasets/ayu')
        n0=int(keys['routes'])
        add=defaultdict(list)
        for (move,*_), (hp,values,actions,opp) in sorted(extra.items()):
            add['starter'].append(move)
            add['opponent'].append(opp)
            add['damage'].append(hp)
            add['actions'].append(actions)
            add['context'].append([*values,hp])
        for k in ('starter','opponent','damage'):
            name='routes.'+k
            t[name]=np.r_[t[name],np.asarray(add[k],t[name].dtype)]
        n1=len(extra)
        last=t['routes.offset'][-1]
        t['routes.offset']=np.r_[t['routes.offset'],last+np.cumsum([len(x) for x in add['actions']])].astype(np.int32)
        t['routes.actions']=np.concatenate([t['routes.actions'],*add['actions']])
        t['routes.kept']=np.r_[t['routes.kept'],np.zeros(n1,np.uint8)]
        t['routes.marks.offset']=np.r_[t['routes.marks.offset'],np.full(n1,len(t['routes.marks']),np.int32)]
        for k,values in [('route',range(n0,n0+n1)),('at',np.zeros(n1)),('starter',add['starter'])]:
            name='routes.pool.'+k
            t[name]=np.r_[t[name],np.asarray(values,np.int32)]
        ctx=np.vstack([ctx,np.asarray(add['context'],np.float32)])
        keys['routes']=str(n0+n1)
        keys['route_pool']=str(len(ctx))
        info.update(source_side_records=sides, source_games=games, new_routes=n1, omitted=sorted(OMITTED))
        keys['route_source'] += ' + mined Ayu replay continuations'
    t['routes.pool.context']=ctx
    keys.update(route_context_keep='6',version=dest.stem,modules=keys['modules'].replace('routes:1','routes:2'))
    if not cpu:
        cfg=portable(json.loads(keys['train.config']))
        cfg['route_context']=info
        keys['train.config']=json.dumps(cfg,separators=(',',':'))
    header=''.join(f'{k}={v}\n' for k,v in keys.items()).encode()
    with dest.open('xb') as f:
        f.write(MAGIC+struct.pack('<II',fmt,len(header))+header+struct.pack('<I',len(t)))
        for name,value in t.items():
            f.write(_tensor(name,value,'u8' if value.dtype==np.uint8 else value.dtype.kind=='i'))
    print(json.dumps(info))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--base',type=Path,required=True)
    p.add_argument('--archive',type=Path,required=True)
    p.add_argument('--out',type=Path,required=True)
    mode=p.add_mutually_exclusive_group()
    mode.add_argument('--expand',action='store_true')
    mode.add_argument('--cpu',action='store_true',
                      help='upgrade a CPU combo file or a directory of CHAR.efzagent files')
    args=p.parse_args()
    if args.cpu and args.base.is_dir():
        args.out.mkdir(parents=True,exist_ok=True)
        for path in sorted(args.base.glob('*.efzagent')):
            build(path,args.archive,args.out/path.name,False,cpu=True)
    else:
        build(args.base,args.archive,args.out,args.expand,cpu=args.cpu)
