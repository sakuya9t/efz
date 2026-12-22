"""Stable-Baselines3's VecEnv over EfzVecEnv.

    from stable_baselines3 import PPO
    from efz_env.sb3 import EfzSB3VecEnv
    venv = EfzSB3VecEnv('/path/to/EFZ', num_envs=64, opponent='self', frame_skip=4)
    model = PPO('MlpPolicy', venv).learn(1_000_000)

opponent:
    'cpu'   player 1 is the agent, player 2 the game's CPU (num_envs agents).
    'self'  both players are agents of the policy being trained (2 * num_envs agents:
            match m's players are agents 2m and 2m+1); relative_actions makes one policy
            play either side.
    a callable: player 2 plays what it returns for player 2's observations, (n, obs_dim)
            -> n action indices; e.g. frozen(model) for a copy of a policy as it was, or
            mixture([...], assignment) for several, each in its own matches. With
            cpu_envs (a mask of the matches), the game's CPU plays player 2 in those.

history: frames of each agent's own inputs appended to its observation
(efz_env.history: what a policy acting every frame needs to carry a motion through),
for the opponent's observations too. An opponent made by frozen() from a policy over
fewer features (one trained without history) gets the observation it knows.

delay: a reaction time, in steps: every view the environment gives (the agents' and
the opponent's) is the game as it was that many steps before (efz_env.history.Delay);
the input history stays current, as a player knows what it pressed. opponent_delay:
the opponent's own, per match or for all, up to delay (0: it sees the game as it is, a
red-team opponent without a person's limits). delay_most: the agents' reaction time
varies, drawn each match from delay to delay_most (the opponent's stays its own).

Matches that end restart in the same step, as SB3 expects: infos[i] then holds
'terminal_observation', 'TimeLimit.truncated' and 'episode' ({'r', 'l', 't'}, as SB3's
Monitor writes it, so SB3 logs ep_rew_mean without a VecMonitor).
"""

import time

import numpy as np
from gymnasium import spaces
from stable_baselines3.common.vec_env.base_vec_env import VecEnv

from .actions import ActionTable
from .history import Delay, InputHistory, as_model
from .vec import EfzVecEnv


def copy_policy(source):
    """A copy of an SB3 policy as it is now, in evaluation mode.

    SB3's _get_constructor_parameters leaves share_features_extractor out, so a policy
    made from it alone shares one extractor between actor and critic whatever the source
    does; loading the source's weights then writes the critic's extractor over the
    actor's, and the copy plays with the wrong embeddings (until 12 November 2026 every
    frozen() copy did: the true agent beat such a copy of an exploiter 100% of the time
    and the exploiter itself 41%). The copy's weights are checked against the source's."""
    import torch
    kwargs = source._get_constructor_parameters()
    if hasattr(source, 'share_features_extractor'):
        kwargs['share_features_extractor'] = source.share_features_extractor
    policy = type(source)(**kwargs).to(source.device)
    state = source.state_dict()
    policy.load_state_dict(state)
    for name, value in policy.state_dict().items():
        if not torch.equal(value, state[name]):
            raise RuntimeError(f"copy_policy: the copy's {name} is not the source's")
    policy.set_training_mode(False)
    return policy


def frozen(model, deterministic=False):
    """An opponent for EfzSB3VecEnv: a copy of `model`'s policy as it is now."""
    policy = copy_policy(model.policy)
    width = policy.observation_space.shape[0]

    def act(obs):
        actions, _ = policy.predict(as_model(obs, width), deterministic=deterministic)
        return actions
    # What mixture() needs to call it together with others of its architecture.
    act.policy, act.width, act.deterministic = policy, width, deterministic
    return act


_ACTOR = []  # the class, made once (torch is imported only when stacking)


def _actor(policy):
    """An ActorCriticPolicy's actor path (features, policy MLP, action head) as one
    module: its logits for observations of its own width."""
    if not _ACTOR:
        import torch

        class Actor(torch.nn.Module):
            def __init__(self, p):
                super().__init__()
                self.features = p.pi_features_extractor if not p.share_features_extractor \
                    else p.features_extractor
                self.mlp = p.mlp_extractor.policy_net
                self.head = p.action_net

            def forward(self, x):
                return self.head(self.mlp(self.features(x)))
        _ACTOR.append(Actor)
    return _ACTOR[0](policy)


def _stackable(policy):
    """The frozen() policy behind a mixture member (itself, or the `inner` of a member
    with a `post` step, such as advantages.AdvantagedOpponent), or None."""
    if getattr(policy, 'policy', None) is not None and hasattr(policy, 'width'):
        return policy
    inner = getattr(policy, 'inner', None)
    if hasattr(policy, 'post') and getattr(inner, 'policy', None) is not None:
        return inner
    return None


class _Stack:
    """Frozen policies of one architecture called as one: their weights stacked
    (torch.func.stack_module_state), each on its own matches' rows, padded to the most
    rows any of them has (a bucket keeps that close to their own). The same logits as
    each policy's own predict; the actions are drawn from them the same way."""

    def __init__(self, members):
        import copy
        import torch
        from torch.func import functional_call, stack_module_state, vmap
        self.members = members  # [(member, its frozen policy, idx)]
        actors = [_actor(f.policy) for _, f, _ in members]
        self.width = members[0][1].width
        self.deterministic = members[0][1].deterministic
        size = max(len(idx) for _, _, idx in members)
        self.gather = np.stack([np.resize(idx, size) for _, _, idx in members])  # repeats rows to pad
        self.efz = _EfzStack.make(actors)  # the policies of efz_env.policy: batched by hand
        if self.efz is None:
            self.params, self.buffers = stack_module_state(actors)
            base = copy.deepcopy(actors[0]).to('meta')
            self.fn = vmap(lambda p, b, x: functional_call(base, (p, b), (x,)))

    def logits(self, obs):
        import torch
        x = torch.as_tensor(as_model(np.asarray(obs, np.float32)[self.gather], self.width))
        with torch.no_grad():
            if self.efz is not None:
                return self.efz(x)
            return self.fn(self.params, self.buffers, x)

    def __call__(self, obs):
        import torch
        logits = self.logits(obs)
        with torch.no_grad():
            a = (logits.argmax(-1) if self.deterministic else
                 torch.distributions.Categorical(logits=logits).sample())
        a = a.numpy()
        return [a[m, :len(idx)] for m, (_, _, idx) in enumerate(self.members)]


class _EfzStack:
    """The actors of efz_env.policy.EfzPolicy (EfzFeatures, a ReLU MLP, a linear head),
    stacked, as batched matrix products: torch.func's vmap does the same, its dispatch
    costing more than the arithmetic at a league's few rows per policy."""

    @classmethod
    def make(cls, actors):
        import torch
        from .policy import EfzFeatures
        a0 = actors[0]
        if not isinstance(a0.features, EfzFeatures):
            return None
        layers = list(a0.mlp) if isinstance(a0.mlp, torch.nn.Sequential) else None
        if not layers or not all(isinstance(m, (torch.nn.Linear, torch.nn.ReLU)) for m in layers):
            return None
        if not all(torch.equal(a.features.cont, a0.features.cont) for a in actors):
            return None
        return cls(actors, [type(m) for m in layers])

    def __init__(self, actors, kinds):
        import torch
        from . import policy as P
        st = lambda get: torch.stack([get(a).detach() for a in actors])
        f = lambda a: a.features
        self.cont = actors[0].features.cont
        self.mean, self.scale = st(lambda a: f(a).mean)[:, None], st(lambda a: f(a).scale)[:, None]
        self.action, self.own = st(lambda a: f(a).action.weight), st(lambda a: f(a).own_action.weight)
        self.char = st(lambda a: f(a).char.weight)
        self.layers = []
        for k, kind in enumerate(kinds):
            if kind is torch.nn.Linear:
                self.layers.append((st(lambda a: a.mlp[k].weight).transpose(1, 2).contiguous(),
                                    st(lambda a: a.mlp[k].bias)[:, None]))
            else:
                self.layers.append(None)  # ReLU
        self.head = (st(lambda a: a.head.weight).transpose(1, 2).contiguous(),
                     st(lambda a: a.head.bias)[:, None])
        self.m = torch.arange(len(actors))[:, None]
        self.cols = (P.SELF_ACTION, P.SELF_CHAR, P.OPP_ACTION, P.OPP_CHAR)
        self.n_actions, self.n_chars = P.ACTIONS, P.CHARACTERS

    def __call__(self, x):
        import torch
        m = self.m
        parts = [((x[..., self.cont] - self.mean) * self.scale).clamp(-10, 10)]
        sa, sc, oa, oc = self.cols
        chars = {}
        for a_col, c_col in ((sa, sc), (oa, oc)):
            act = x[..., a_col].round().long().clamp(0, self.n_actions - 1)
            char = x[..., c_col].round().long().clamp(0, self.n_chars - 1)
            chars[c_col] = char
            parts += [self.action[m, act], self.own[m, char * self.n_actions + act]]
        parts += [self.char[m, chars[sc]], self.char[m, chars[oc]]]
        h = torch.cat(parts, dim=-1)
        for layer in self.layers:
            h = torch.relu(h) if layer is None else torch.baddbmm(layer[1], h, layer[0])
        return torch.baddbmm(self.head[1], h, self.head[0])


def _stacks(groups):
    """groups [(policy, idx)] -> (stacks, the rest): the stackable members with matches,
    by architecture and observation width, in buckets of up to twice as many rows as the
    fewest among them."""
    keyed, rest = {}, []
    for policy, idx in groups:
        f = _stackable(policy) if policy is not None and len(idx) else None
        if f is None:
            rest.append((policy, idx))
            continue
        shapes = tuple((k, tuple(v.shape)) for k, v in f.policy.state_dict().items())
        key = (type(f.policy), shapes, f.width, f.deterministic,
               int(np.ceil(np.log2(len(idx)))))
        keyed.setdefault(key, []).append((policy, f, idx))
    return [_Stack(m) for m in keyed.values()], rest


def held(opponent, steps):
    """An opponent that decides every `steps` steps and holds its choice in between: a
    policy trained with frame_skip=steps, playing in an environment of frame_skip=1."""
    state = {'k': 0, 'last': None}

    def act(obs):
        if state['last'] is None or len(state['last']) != len(obs) or state['k'] % steps == 0:
            state['last'] = np.asarray(opponent(obs))
        state['k'] += 1
        return state['last']
    return act


def mixture(policies, assignment, stack=True):
    """An opponent of several policies: match i is played by policies[assignment[i]]
    (each a callable as EfzSB3VecEnv's opponent; None for matches the CPU plays). A
    policy with takes_index set is given its matches' indices too: policy(obs, idx).

    stack: frozen() policies of one architecture are called together, once a step
    (_Stack: their separate predict calls were half of a league's training time), as
    are the frozen policies inside members with a `post` step (post(actions, idx): the
    member's own change to them, advantages.AdvantagedOpponent's)."""
    assignment = np.asarray(assignment)
    groups = [(p, np.flatnonzero(assignment == k)) for k, p in enumerate(policies)]
    stacks, rest = _stacks(groups) if stack else ([], groups)

    def act(obs):
        actions = np.zeros(len(obs), dtype=np.int64)
        for st in stacks:
            for (member, f, idx), a in zip(st.members, st(obs)):
                actions[idx] = member.post(a.copy(), idx) if member is not f else a
        for policy, idx in rest:
            if policy is not None and len(idx):
                if getattr(policy, 'takes_index', False):
                    actions[idx] = policy(obs[idx], idx)
                else:
                    actions[idx] = policy(obs[idx])
        return actions
    return act


class EfzSB3VecEnv(VecEnv):
    def __init__(self, data_dir=None, num_envs=64, *, opponent='cpu', cpu_envs=None,
                 action_table=None, chars=(None, None), stage=None, char_pool=None,
                 stage_pool=None, history=0, delay=0, opponent_delay=None, delay_most=None,
                 extra=0, memory=None, sets=None, **config):
        if 'autoreset' in config and config['autoreset'] != 'same_step':
            raise ValueError("SB3 VecEnvs reset in the same step: leave autoreset alone")
        self.env = EfzVecEnv(data_dir, num_envs, autoreset='same_step', **config)
        self.table = action_table or ActionTable()
        self.n = num_envs
        self.opponent = None
        self.selfplay = opponent == 'self'
        if callable(opponent):
            self.opponent = opponent
        elif opponent not in ('cpu', 'self'):
            raise ValueError("opponent: 'cpu', 'self' or a callable")
        cpu = (False, opponent == 'cpu')
        if cpu_envs is not None:
            if self.opponent is None:
                raise ValueError('cpu_envs mixes the CPU in with a callable opponent')
            mask = np.broadcast_to(np.asarray(cpu_envs, dtype=bool), (num_envs,))
            cpu = [(False, bool(c)) for c in mask]
        self.env.set_matches(chars=chars, stage=stage, cpu=cpu, char_pool=char_pool,
                             stage_pool=stage_pool)
        self.k = 2 if self.selfplay else 1
        self._controls = np.zeros((num_envs, 2), dtype=np.uint8)
        self._length = np.zeros(num_envs, dtype=np.int64)
        self._start = time.time()
        self.history = InputHistory((num_envs, 2), history) if history else None
        self.delay = (Delay((num_envs, 2), delay, self.env.obs_dim, most=delay_most,
                            seed=config.get('seed')) if delay else None)
        self.opponent_delay = None
        if opponent_delay is not None and delay:
            d = np.broadcast_to(np.asarray(opponent_delay, dtype=int), (num_envs,)).copy()
            if (d < 0).any() or (d > delay).any():
                raise ValueError('opponent_delay: from 0 to delay')
            self.opponent_delay = d
        self._view = None  # what the players see now (delayed)
        # extra: so many more features after the history, each player's, 0 until someone
        # writes them (self.extra, (num_envs, 2, extra)): what the players are told beyond
        # the game's view (advantages.AdvantagedOpponent: its habits this match). on_end:
        # called with the mask of the matches that ended (all, at a reset) before the next
        # match's first view is put together: where what is told changes.
        self.extra = np.zeros((num_envs, 2, extra), np.float32) if extra else None
        self.on_end = []
        # opponent_controls: hooks(bytes) called each step with player 2's control bytes
        # after the opponent's actions became them: a player that makes its own bytes
        # (an agent file run by the game's code, native_agent.NativeOpponent) writes
        # its matches' there.
        self.opponent_controls = []
        # sets: the matches of an environment come in sets against the same opponent, of
        # these lengths (one drawn a set; None: every match its own). new_set: where the
        # match that begins starts one (read by on_end's hooks: an opponent's habits are
        # a set's); set_match: the match's number in its set, from 1.
        self.sets = tuple(sets) if sets else (1,)
        self._set_rng = np.random.default_rng([config.get('seed') or 0, 0x5e75])
        self._set_left = np.zeros(num_envs, int)
        self.new_set = np.ones(num_envs, bool)
        self.set_match = np.ones(num_envs, int)
        # memory: efz_env.memory.Memory's arguments ({} for its defaults): each player's
        # match memory, made from what it sees (the delayed view), its features after
        # the extra ones; kept over a set's matches.
        # moments: what begins matches from kept moments (runs/human-ayu's moments.Moments),
        # None for none. cut(self): the matches to end on this step as at a time limit
        # though their games go on (it then begins another in each); step(self, ended,
        # infos): called each step once the views are in place (infos: None at a reset),
        # where it keeps moments (keep_moment) and begins matches from them (begin_from).
        self.moments = None
        self.memory = None
        if memory is not None:
            from .memory import Memory, SIZE
            self.memory = Memory(2 * num_envs, **memory)
            self._remembered = np.zeros((num_envs, 2, SIZE), np.float32)
            extra += SIZE
        width = self.env.obs_dim + (self.history.size if self.history else 0) + extra
        obs_space = spaces.Box(-np.inf, np.inf, (width,), np.float32)
        super().__init__(self.k * num_envs, obs_space, spaces.Discrete(len(self.table)))

    def set_opponent(self, opponent):
        """Changes player 2's policy (a callable, as `opponent`), e.g. to a newer frozen
        copy. Only for an environment made with a callable opponent."""
        if self.opponent is None:
            raise ValueError('made with a fixed opponent')
        self.opponent = opponent

    def _agents(self, a):
        """(num_envs, 2, ...) -> per agent."""
        return a.reshape((2 * self.n,) + a.shape[2:]) if self.selfplay else a[:, 0]

    def _with_history(self, obs):
        parts = [obs] + ([self.history.features()] if self.history is not None else []) + \
            ([self.extra] if self.extra is not None else []) + \
            ([self._remembered] if self.memory is not None else [])
        return np.concatenate(parts, axis=-1) if len(parts) > 1 else obs

    def _next_sets(self, ended, winner):
        """The matches that ended (all, at a reset; winner: each one's, None at a reset):
        which of the next ones start a set, and the memories kept or cleared."""
        if winner is None:
            self._set_left[:] = 0
        else:
            self._set_left[ended] -= 1
        self.new_set = ended & (self._set_left <= 0)
        fresh = np.flatnonzero(self.new_set)
        self._set_left[fresh] = self._set_rng.choice(self.sets, len(fresh))
        self.set_match[ended] += 1
        self.set_match[self.new_set] = 1
        if self.memory is not None:
            won = np.zeros((self.n, 2), bool)
            if winner is not None:
                for p in (0, 1):
                    won[:, p] = np.asarray(winner) == p
            self.memory.end(np.repeat(ended, 2), won.reshape(-1), np.repeat(self.new_set, 2))

    def _remember(self):
        """The step's view into the memories."""
        if self.memory is not None:
            self.memory.update(self._view.reshape(2 * self.n, -1))
            self._remembered = self.memory.features().reshape(self.n, 2, -1)

    def keep_moment(self, i):
        """Match i as it stands, for begin_from: the game, and what both players have seen
        and input."""
        return dict(state=self.env.save_state(i),
                    seen=None if self.delay is None else self.delay.buf[i].copy(),
                    hist=None if self.history is None else self.history.buf[i].copy(),
                    prev=None if self.history is None else self.history.prev[i].copy())

    def begin_from(self, i, moment):
        """Match i goes on from a keep_moment() of this process (of any environment made
        alike: the same reaction time and history), as a new match to its players: what
        they saw and input then is theirs again. The environment's own characters, seed
        and advantages are its next matches' as before."""
        self.env.load_state(i, moment['state'])
        self._view[i] = self.env.obs[i]
        if self.delay is not None:
            self.delay.buf[i] = moment['seen']
            for p in (0, 1):
                self._view[i, p] = moment['seen'][p, self.delay.each[i, p]]
        if self.history is not None:
            self.history.buf[i] = moment['hist']
            self.history.prev[i] = moment['prev']
        self._length[i] = 0

    def reset(self):
        seeds = [s for s in getattr(self, '_seeds', [])][::self.k] or None
        if seeds is not None and all(s is None for s in seeds):
            seeds = None
        self._length[:] = 0
        obs = self.env.reset(seed=seeds)
        if self.history is not None:
            self.history.clear()
        if self.delay is not None:
            self.delay.clear()
            obs = self.delay.push(obs)
        self._view = obs
        self._next_sets(np.ones(self.n, bool), None)
        for hook in self.on_end:
            hook(np.ones(self.n, bool))
        if self.moments is not None:
            self.moments.step(self, np.ones(self.n, bool), None)
        self._remember()
        obs = self._with_history(self._view)
        if hasattr(self, '_reset_seeds'):
            self._reset_seeds()
        if hasattr(self, '_reset_options'):
            self._reset_options()
        return self._agents(obs).copy()

    def step_async(self, actions):
        controls = self.table.to_bytes(np.asarray(actions))
        if self.selfplay:
            self._controls[:] = controls.reshape(self.n, 2)
        else:
            self._controls[:, 0] = controls
            if self.opponent is not None:
                view = self._with_history(self._view)[:, 1]
                if self.opponent_delay is not None:  # its own: so many steps ago
                    seen = self.delay.buf[np.arange(self.n), 1, self.opponent_delay]
                    view = np.concatenate([seen, view[:, seen.shape[1]:]], axis=1)
                self._controls[:, 1] = self.table.to_bytes(self.opponent(view))
                # (in their order: a hook with `order` 1 runs after those without, as the
                # scripted inputs over an agent file's own, advantages.AdvantagedOpponent)
                for hook in sorted(self.opponent_controls, key=lambda h: getattr(h, 'order', 0)):
                    hook(self._controls[:, 1])
        self.env.step_async(self._controls)

    def step_wait(self):
        obs, reward, terminated, truncated, info = self.env.step_wait()
        self._length += 1
        final = self.env.final_obs
        if self.moments is not None:
            cut = self.moments.cut(self) & ~(terminated | truncated)
            if cut.any():  # (their games go on: the last view is this step's)
                truncated = truncated | cut
                final = final.copy()
                final[cut] = obs[cut]
        ended = terminated | truncated
        infos = [{} for _ in range(self.num_envs)]
        if self.history is not None:
            self.history.push(info['input'])
        if ended.any():
            final = final if self.delay is None else self.delay.peek(final)
            final = self._agents(self._with_history(final))
            elapsed = round(time.time() - self._start, 6)
            for m in np.flatnonzero(ended):
                for p in range(self.k):
                    i = m * self.k + p
                    infos[i] = {
                        'terminal_observation': final[i].copy(),
                        'TimeLimit.truncated': bool(truncated[m] and not terminated[m]),
                        'episode': {'r': float(info['episode_return'][m, p]),
                                    'l': int(self._length[m]), 't': elapsed},
                        'winner': int(info['winner'][m]),
                        'set_match': int(self.set_match[m]),
                    }
                self._length[m] = 0
        if self.history is not None and ended.any():
            self.history.clear(ended)  # the next match's first view: nothing input yet
        if ended.any():
            self._next_sets(ended, info['winner'])
            for hook in self.on_end:
                hook(ended)
        if self.delay is not None:
            self.delay.clear(ended)
            obs = self.delay.push(obs)
        self._view = obs
        if self.moments is not None:
            reward = reward.copy()  # (the game's own array: a game loaded has none)
            self.moments.step(self, ended, infos)
        self._remember()
        dones = np.repeat(ended, self.k)
        obs = self._with_history(self._view)
        return self._agents(obs).copy(), self._agents(reward).copy(), dones, infos

    def close(self):
        self.env.close()

    def get_images(self):
        if not self.env.drawing:
            return []
        return [self.env.render(i) for i in range(self.n)]

    # The batch is one object: attributes and methods are the adapter's own.
    def get_attr(self, attr_name, indices=None):
        return [getattr(self, attr_name)] * len(self._get_indices(indices))

    def set_attr(self, attr_name, value, indices=None):
        setattr(self, attr_name, value)

    def env_method(self, method_name, *args, indices=None, **kwargs):
        result = getattr(self, method_name)(*args, **kwargs)
        return [result] * len(self._get_indices(indices))

    def env_is_wrapped(self, wrapper_class, indices=None):
        return [False] * len(self._get_indices(indices))


class ModularLearner(VecEnv):
    """The learner of an EfzSB3VecEnv (player 1) with modules (efz_env.modules), as a
    VecEnv: a step a module plays carries infos[i]['assisted'], the module's name
    (infos[i]['module']) and its action (infos[i]['route_action']), for the policy's loss
    to leave out or learn from. only (a mask of the environments, default all): where the
    modules play. policy: its own play on a module's copies of the game (frozen(model),
    this chunk's); value: its critic's. A module finds the learner's views where an
    Agent's are (host.agent.seen.buf, host.agent.delay)."""

    class _Views:
        """What a module reads of an efz_env Agent, for the learner: its delayed views."""

        def __init__(self, venv):
            self._venv, self.delay = venv, venv.delay.steps
            self.seen = self

        @property
        def buf(self):
            return self._venv.delay.buf[:, 0]

    def __init__(self, venv, modules, policy, value=None, only=None):
        from .modules import Stack
        self.venv, self.policy, self.value = venv, policy, value
        self.env, self.side, self.agent = venv.env, 0, self._Views(venv)
        self.only = np.ones(venv.num_envs, bool) if only is None else np.asarray(only, bool)
        self.delay = venv.delay.steps
        self.stack = modules if isinstance(modules, Stack) else Stack(modules)
        self.stack.owner.clear()
        for m in self.stack:
            m.attach(self)
            m.batch(venv.num_envs)
        self.contexts = [None] * venv.num_envs  # each environment's step, as last watched
        self.assisted = np.zeros(venv.num_envs, bool)
        self.route = np.zeros(venv.num_envs, int)
        self.by = [None] * venv.num_envs
        super().__init__(venv.num_envs, venv.observation_space, venv.action_space)

    def __getattr__(self, name):
        # What it doesn't have itself is the environment's (its input history, its
        # matches: for the wrappers around it). Its own `delay` is the steps.
        if name.startswith('__') or name == 'venv':
            raise AttributeError(name)
        return getattr(self.venv, name)

    def reset(self):
        self.stack.reset()
        self.contexts = [None] * self.num_envs
        return self.venv.reset()

    def step_async(self, actions):
        actions = np.array(actions).copy()
        self.assisted[:] = False
        for i, ctx in enumerate(self.contexts):
            a = None if ctx is None else self.stack.act(i, ctx)
            if a is not None:
                actions[i] = a
                self.assisted[i] = True
                self.route[i] = a
                self.by[i] = self.stack.owner[i]
        self.venv.step_async(actions)

    def step_wait(self):
        from .modules import Context
        obs, rewards, dones, infos = self.venv.step_wait()
        for i in range(self.num_envs):
            infos[i]['assisted'] = bool(self.assisted[i])
            if self.assisted[i]:
                infos[i]['route_action'] = int(self.route[i])
                infos[i]['module'] = self.by[i]
        seen = self.venv.delay.buf[:, 0]  # the learner's views, newest first
        now = self.venv.env.obs[:, 0]
        hist = self.venv.history
        for m in self.stack:  # (the controls it played on the step, then the next step)
            m.observe(hist.prev[:, 0])
            m.see(now, None)
        for i in range(self.num_envs):
            if dones[i] or not self.only[i]:
                self.stack.reset_one(i, self.num_envs)
                self.contexts[i] = None
                continue
            ctx = Context(seen[i, self.delay], now[i], seen[i].copy(), hist.buf[i, 0].copy(),
                          int(hist.prev[i, 0]), lambda i=i: self.venv.env.save_state(i), 0,
                          self.policy, self.value)
            self.stack.watch(i, ctx)
            self.contexts[i] = ctx
        return obs, rewards, dones, infos

    def close(self):
        self.venv.close()

    def get_attr(self, attr_name, indices=None):
        return [getattr(self, attr_name)] * len(self._get_indices(indices))

    def set_attr(self, attr_name, value, indices=None):
        setattr(self, attr_name, value)

    def env_method(self, method_name, *args, indices=None, **kwargs):
        result = getattr(self, method_name)(*args, **kwargs)
        return [result] * len(self._get_indices(indices))

    def env_is_wrapped(self, wrapper_class, indices=None):
        return [False] * len(self._get_indices(indices))
