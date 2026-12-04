"""Build portable round 25 policy variants for delayed air recovery and close throws."""
import argparse
import json
from pathlib import Path
import struct

import numpy as np

from train_walk_response import portable
from efz_env.export import MAGIC, _tensor, read_agent, export_agent, unpack_agent
from efz_env.actions import A, C, BACK, FORWARD


class Cues:
    """Add a disjoint block to the ReLU actor. The critic and original actor weights are preserved."""

    def __init__(self, tensors, table):
        self.t = tensors
        self.table = list(table)
        self.columns = list(tensors['features.cont'])
        self.first = len(tensors['pi.0.bias'])
        self.second = len(tensors['pi.1.bias'])
        for name, padding in [('pi.0.weight', ((0,32),(0,0))), ('pi.0.bias',(0,32)),
                              ('pi.1.weight', ((0,16),(0,32))), ('pi.1.bias',(0,16)),
                              ('action.weight',((0,0),(0,16)))]:
            tensors[name] = np.pad(tensors[name],padding)

    def hinge(self, terms, bias):
        """ReLU of a linear function of the unscaled input columns, inside their clipping range."""
        k = self.first
        self.first += 1
        t = self.t
        for col,coef in terms.items():
            j = self.columns.index(col)
            t['pi.0.weight'][k,j] = coef / t['features.scale'][j]
            bias += coef*t['features.mean'][j]
        t['pi.0.bias'][k] = bias
        return k

    def vote(self, penalties, control, strength):
        k = self.second
        self.second += 1
        self.t['pi.1.weight'][k,penalties] = -1
        self.t['pi.1.bias'][k] = 1
        self.t['action.weight'][self.table.index(control),k] = strength

    def recent_press(self, frames):
        # Binary input columns occasionally clip below one in the original extractor.
        # A factor of two ensures any of the recent presses closes the gate.
        return self.hinge({168+6*i+j:2 for i in range(frames) for j in range(2,6)},0)

    def recovery(self):
        not_air_hit = self.hinge({20:-2,39:-2},4)
        too_early = self.hinge({29:12.5},-3.5)  # full through 28 ticks, zero from 36
        guard_gauge = self.hinge({12:360},0)
        self.vote([not_air_hit,too_early,guard_gauge,self.recent_press(16)],BACK|A,12.)

    def throw(self):
        outside = [self.hinge({4:s*640/9},-22/9) for s in (1,-1)]
        occupied = self.hinge({col:2 for col in (2,3,20,21,35,39,52,53,60,71)},0)
        self.vote(outside+[occupied,self.recent_press(14)],FORWARD|C,11.)


def build(base, out, variant):
    out.mkdir(parents=True,exist_ok=False)
    fmt,keys,t = read_agent(base)
    if keys['activation'] != 'relu' or any(k.startswith('train.adam.') for k in t):
        raise ValueError('Expected a trainable ReLU agent without optimizer moments')
    editor = Cues(t,bytes.fromhex(keys['table']))
    if variant in ('recover','both'):
        editor.recovery()
    if variant in ('throw','both'):
        editor.throw()
    config = portable(json.loads(keys['train.config']))
    config['round32'] = dict(start=base.name,cues=variant)
    keys['train.config'] = json.dumps(config,separators=(',',':'))
    header=''.join(f'{k}={v}\n' for k,v in keys.items()).encode()
    source=out/'source.efzagent'
    with source.open('xb') as f:
        f.write(MAGIC+struct.pack('<II',fmt,len(header))+header+struct.pack('<I',len(t)))
        for name,value in t.items():
            f.write(_tensor(name,value,'u8' if value.dtype==np.uint8 else value.dtype.kind=='i'))
    checkpoint=out/'checkpoint'
    unpack_agent(source,checkpoint)
    version='round32-'+variant
    result=export_agent(checkpoint/'model.zip',out/f'ayu-{version}.efzagent',version=version,name='Ayu',parts_from=base)
    source.unlink()
    return result


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--base',type=Path,required=True)
    p.add_argument('--out',type=Path,required=True)
    p.add_argument('--variant',choices=['recover','throw','both'],required=True)
    args=p.parse_args()
    print(json.dumps(build(args.base,args.out,args.variant)))
