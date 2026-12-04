"""Change the actor's sampling temperature while preserving its trainable checkpoint and native modules."""
import argparse
import json
import math
from pathlib import Path

import torch
from stable_baselines3 import PPO
from efz_env.export import export_agent, unpack_agent


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--agent', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--scale', type=float, required=True)
    args = p.parse_args()
    if not math.isfinite(args.scale) or args.scale <= 0:
        p.error('scale must be finite and positive')
    args.out.mkdir(parents=True, exist_ok=False)
    source = args.out / 'source'
    unpack_agent(args.agent,source)
    model = PPO.load(source/'model.zip', device='cpu')
    with torch.no_grad():
        model.policy.action_net.weight.mul_(args.scale)
        model.policy.action_net.bias.mul_(args.scale)
    model.save(args.out/'model.zip')
    config = json.loads((source/'config.json').read_text())
    config['sampling_calibration'] = dict(source=args.agent.name, logit_scale=args.scale)
    (args.out/'config.json').write_text(json.dumps(config,indent=2))
    print(export_agent(args.out/'model.zip', args.out/'ayu-round30s.efzagent', name='Ayu',
                       version='round30s', parts_from=args.agent))


if __name__=='__main__':
    main()
