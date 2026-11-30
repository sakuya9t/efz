"""One bounded PPO training arm against Mishio and Nagamori, exported with round 25's native modules."""
import argparse
import json
from pathlib import Path

import numpy as np
import torch
from stable_baselines3 import PPO

from approach29 import Defender, HERE
from native_agent import NativeOpponent
from efz_env.sb3 import EfzSB3VecEnv
from efz_env.export import export_agent, unpack_agent, read_agent


def schedule(broad):
    if broad:
        targets = [(c, p) for p in (.85, .15) for c in ('mishio','nagamori')]
        plain = [(c, None) for c in ('exnanase','sayuri','kano','mizukab','nanase','mishio')]
        return targets + plain * 2
    return [(c, p) for _ in range(2) for p in (.85,.15,None,.5) for c in ('mishio','nagamori')]


def export_checkpoint(out, agent, seed, updates, broad=False):
    roster = schedule(broad)
    version = 'round30' if broad else 'round29p'
    config = dict(frame_skip=1, history=16, delay=11, chars=['ayu', None],
                  start=agent.name, vs=[[f'{c}/exploiter14/combos.efzagent', c] for c in dict(roster)],
                  training=dict(seed=seed, updates=updates, environments=16, steps_per_rollout=256,
                                batch_size=512, epochs=3, learning_rate=2e-5, entropy=.001,
                                roster=roster))
    (out/'config.json').write_text(json.dumps(config,indent=2))
    return export_agent(out/'model.zip', out/f'ayu-{version}.efzagent', name='Ayu', version=version,
                        parts_from=agent)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--data', type=Path, required=True)
    p.add_argument('--agent', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--seed', type=int, default=929)
    p.add_argument('--updates', type=int, default=24)
    p.add_argument('--broad', action='store_true', help='Mix the approach drills with six plain league matchups')
    args = p.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    torch.set_num_threads(1)
    torch.manual_seed(args.seed)
    checkpoint = args.out / 'source'
    unpack_agent(args.agent, checkpoint)
    roster = schedule(args.broad)
    chars, probabilities = zip(*roster)
    env = EfzSB3VecEnv(args.data, len(chars), opponent=lambda v: np.zeros(len(v), np.int64),
                       chars=[('ayu', c) for c in chars], frame_skip=1, history=16, delay=11,
                       num_threads=2, seed=args.seed, reward_round=0, reward_match=1)
    _, keys, _ = read_agent(args.agent)
    assert bytes(env.table.table)==bytes.fromhex(keys['table'])
    opponents = []
    agents = {}
    for char in dict.fromkeys(chars):
        foe = NativeOpponent(HERE/char/'exploiter14'/'combos.efzagent', seed=args.seed+10)
        foe.mine = np.array([c == char for c in chars])
        foe.attach(env)
        opponents.append(foe)
        agents.update(foe.agents)
    habits = [Defender(c, prob, args.seed+i+2) for i,(c,prob) in enumerate(zip(chars,probabilities))]
    rounds = [-1] * len(chars)

    def apply_responses(out):
        for i, habit in enumerate(habits):
            v = env.env.obs[i,1]
            if env._length[i]==0 or int(v[1])!=rounds[i]:
                habit.clear()
                rounds[i]=int(v[1])
            out[i] = habit.step(v, int(out[i]))
            agents[i].played(int(out[i]))

    env.opponent_controls.append(apply_responses)
    params = dict(n_steps=256, batch_size=512, n_epochs=3, learning_rate=2e-5, ent_coef=.001, seed=args.seed)
    model = PPO.load(checkpoint/'model.zip', env=env, device='cpu', custom_objects=params)
    before = model.policy.action_net.weight.detach().clone()
    model.learn(total_timesteps=len(chars)*params['n_steps']*args.updates, reset_num_timesteps=True)
    drift = (model.policy.action_net.weight.detach()-before).norm().item()
    assert drift>0
    model.save(args.out/'model.zip')
    check = export_checkpoint(args.out, args.agent, args.seed, args.updates, args.broad)
    for foe in opponents:
        foe.close()
    env.close()
    print(json.dumps(dict(timesteps=model.num_timesteps, action_head_drift=drift, export=check)),flush=True)


if __name__=='__main__':
    main()
