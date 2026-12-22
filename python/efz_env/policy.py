"""A Stable-Baselines3 policy for EFZ's observations, and a pull toward a reference
policy (people's play, cloned) while it learns by reinforcement.

    from efz_env.policy import EfzPolicy, policy_kwargs
    model = PPO(EfzPolicy, venv, policy_kwargs=policy_kwargs(history=96))

EfzFeatures reads the observation (efz_env's features, 168 or more, then any appended: the input
history of efz_env.history) as a network should take it:

- the actions players are in (self_action, opp_action) are names, not quantities: each
  is embedded, once as the action number (the common ones, below 200, mean the same for
  every character) and once as the character's own (its moves);
- the characters are embedded too;
- the rest is scaled by a mean and a spread (buffers, set from data with set_scale);
- the match's frame count (its scale depends on max_frames) and the CPU flags (people
  never play with one, and the policy shouldn't play differently against it) are left
  out.

EfzPolicy is ActorCriticPolicy with that extractor (one for the actor, one for the
critic), plus set_prior(policy, coef): from then on its training adds coef * KL(it ||
prior) to PPO's loss, so that what it learns by reward stays close to how the prior
plays (KL-regularised RL, as in human-regularised self-play). SB3's PPO has an entropy
bonus and no such term, so it goes in through the entropy evaluate_actions returns:
entropy - (coef / ent_coef) * KL, whose ent_coef-weighted loss is the entropy bonus
plus coef * KL. ent_coef must not be 0. The prior isn't saved with the policy. With a
`combo` policy too, the pull is toward it instead while the policy's own combo runs (its
combo counter, self_combo_hits, above 0 in what it sees): a teacher of combos (a combo
master trained on combo trials), people's play elsewhere. With `where` (an observation
column, values, a factor), the pull is that many times as strong where the column has
one of the values in what the policy sees: a part of the game kept closer to people's
(the opponent knocked down: their okizeme).
"""

import numpy as np
import torch as th
from gymnasium import spaces
from stable_baselines3.common.policies import ActorCriticPolicy
from stable_baselines3.common.torch_layers import BaseFeaturesExtractor

OBS_DIM = 168  # the least a view has (the library's has 172 since its version 11: _native.OBS_DIM)
SELF_ACTION, OPP_ACTION = 18, 50
SELF_CHAR, OPP_CHAR = 34, 66
SELF_COMBO_HITS = 30
DROPPED = (0, 36, 68)  # frame, self_cpu, opp_cpu
ACTIONS = 1024  # action numbers are kept below this
CHARACTERS = 25


def continuous_columns(dim):
    skip = set(DROPPED) | {SELF_ACTION, OPP_ACTION, SELF_CHAR, OPP_CHAR}
    return [i for i in range(dim) if i not in skip]


class EfzFeatures(BaseFeaturesExtractor):
    def __init__(self, observation_space: spaces.Box, action_embed=24, char_embed=8):
        dim = observation_space.shape[0]
        if dim < OBS_DIM:
            raise ValueError(f'expected efz_env observations ({OBS_DIM} features or more)')
        cont = continuous_columns(dim)
        super().__init__(observation_space, len(cont) + 4 * action_embed + 2 * char_embed)
        self.register_buffer('cont', th.tensor(cont, dtype=th.long), persistent=False)
        self.register_buffer('mean', th.zeros(len(cont)))
        self.register_buffer('scale', th.ones(len(cont)))
        self.action = th.nn.Embedding(ACTIONS, action_embed)
        self.own_action = th.nn.Embedding(CHARACTERS * ACTIONS, action_embed)
        self.char = th.nn.Embedding(CHARACTERS, char_embed)

    def set_scale(self, mean, std):
        """The continuous features' mean and spread (over the full observation's
        columns, as numpy arrays of its width, or of the continuous columns')."""
        mean, std = np.asarray(mean, np.float32), np.asarray(std, np.float32)
        idx = self.cont.cpu().numpy()
        if len(mean) != len(idx):
            mean, std = mean[idx], std[idx]
        self.mean.copy_(th.as_tensor(mean))
        self.scale.copy_(th.as_tensor(1.0 / np.maximum(std, 1e-3)))

    def forward(self, obs):
        x = ((obs[:, self.cont] - self.mean) * self.scale).clamp(-10, 10)
        parts = [x]
        for a, c in ((SELF_ACTION, SELF_CHAR), (OPP_ACTION, OPP_CHAR)):
            act = obs[:, a].round().long().clamp(0, ACTIONS - 1)
            char = obs[:, c].round().long().clamp(0, CHARACTERS - 1)
            parts += [self.action(act), self.own_action(char * ACTIONS + act)]
        parts += [self.char(obs[:, SELF_CHAR].round().long().clamp(0, CHARACTERS - 1)),
                  self.char(obs[:, OPP_CHAR].round().long().clamp(0, CHARACTERS - 1))]
        return th.cat(parts, dim=1)


def widen(source, width, gain=1.0):
    """A copy of the policy `source` for observations `width` wide (more features after
    its own, all continuous): its weights, and zeros for the new features' in the first
    layers, so it plays as the source does until training gives them a use. gain: what
    the new features are scaled by on the way in (EfzFeatures' scale): their weights
    start at zero and Adam moves each weight about as far a step whatever its input's
    size, so features of 0-1 beside inputs scaled to a unit spread are learned slowly
    (the "told habits" runs: 0.1 against 1.06 after 6M steps); a gain of g is g times
    the learning rate for them."""
    old = source.observation_space.shape[0]
    if width < old:
        raise ValueError(f'widen: from {old} features to {width}')
    kwargs = source._get_constructor_parameters()
    if hasattr(source, 'share_features_extractor'):
        kwargs['share_features_extractor'] = source.share_features_extractor
    kwargs['observation_space'] = spaces.Box(-np.inf, np.inf, (width,), np.float32)
    policy = type(source)(**kwargs).to(source.device)
    # The features: the continuous columns first, then the embeddings (EfzFeatures).
    was, now = len(continuous_columns(old)), len(continuous_columns(width))
    state = policy.state_dict()
    for name, v in source.state_dict().items():
        new = state[name]
        if new.shape == v.shape:
            state[name] = v.clone()
        elif v.dim() == 1 and new.shape[0] - v.shape[0] == now - was:  # mean, scale
            new = new.clone()
            new[:was] = v
            if name.endswith('scale'):
                new[was:] = gain
            state[name] = new
        elif v.dim() == 2 and new.shape[1] - v.shape[1] == now - was:  # a first layer
            new = th.zeros_like(new)
            new[:, :was] = v[:, :was]
            new[:, now:] = v[:, was:]
            state[name] = new
        else:
            raise RuntimeError(f"widen: {name} is {tuple(v.shape)}, the wider policy's "
                               f'{tuple(new.shape)}')
    policy.load_state_dict(state)
    return policy


def policy_kwargs(width=512, depth=2):
    return dict(features_extractor_class=EfzFeatures, share_features_extractor=False,
                net_arch=dict(pi=[width] * depth, vf=[width] * depth),
                activation_fn=th.nn.ReLU, ortho_init=False)


class EfzPolicy(ActorCriticPolicy):
    def set_scale(self, mean, std):
        for extractor in (self.pi_features_extractor, self.vf_features_extractor):
            extractor.set_scale(mean, std)

    def set_prior(self, prior, coef, ent_coef, combo=None, where=None):
        """Pulls training toward `prior` (a policy over the same observations, frozen
        here) by coef * KL(self || prior); ent_coef is PPO's. `combo`: the policy to pull
        toward instead during the policy's own combos. where: (column, values, factor):
        the pull times factor where the observation's column is one of the values."""
        if ent_coef <= 0:
            raise ValueError('the KL goes in through the entropy term: ent_coef > 0')
        for policy in (prior, combo):
            if policy is not None:
                policy.set_training_mode(False)
                for p in policy.parameters():
                    p.requires_grad_(False)
        # Kept out of the modules: neither trained, nor saved with this policy.
        self.__dict__['prior'] = prior
        self.__dict__['combo_prior'] = combo
        self.__dict__['prior_scale'] = coef / ent_coef
        self.__dict__['prior_where'] = where
        self.__dict__['prior_kl'] = float('nan')

    @property
    def prior_kl(self):
        """The mean KL to the prior over the last batch trained on."""
        return self.__dict__.get('prior_kl', float('nan'))

    @property
    def prior_where_seen(self):
        """set_prior's `where` over the last batch trained on: the share of it there, the
        mean KL there (None without a `where`)."""
        return self.__dict__.get('prior_where_seen')

    def logits(self, obs):
        """The actor's log-probabilities of every action, (batch, actions)."""
        features = self.pi_features_extractor(obs) if not self.share_features_extractor \
            else self.extract_features(obs)
        latent = self.mlp_extractor.forward_actor(features)
        return th.log_softmax(self.action_net(latent), dim=-1)

    def evaluate_actions(self, obs, actions):
        prior = self.__dict__.get('prior')
        if prior is None:
            return super().evaluate_actions(obs, actions)
        # ActorCriticPolicy.evaluate_actions, keeping the distribution's log-probabilities.
        features = self.extract_features(obs)
        if self.share_features_extractor:
            latent_pi, latent_vf = self.mlp_extractor(features)
        else:
            latent_pi = self.mlp_extractor.forward_actor(features[0])
            latent_vf = self.mlp_extractor.forward_critic(features[1])
        distribution = self._get_action_dist_from_latent(latent_pi)
        log_prob = distribution.log_prob(actions)
        values = self.value_net(latent_vf)
        entropy = distribution.entropy()
        logp = distribution.distribution.logits  # normalised: log-probabilities
        with th.no_grad():
            prior_logp = prior.logits(obs)
            combo = self.__dict__.get('combo_prior')
            if combo is not None:
                in_combo = obs[:, SELF_COMBO_HITS] > 0
                if in_combo.any():
                    prior_logp = th.where(in_combo[:, None], combo.logits(obs), prior_logp)
        kl = (logp.exp() * (logp - prior_logp)).sum(-1)
        self.__dict__['prior_kl'] = float(kl.mean().detach())
        where = self.__dict__.get('prior_where')
        if where is not None:
            column, those, factor = where
            there = th.isin(obs[:, column].round().long(), th.as_tensor(those, device=obs.device))
            # (the share of the batch it holds for, the KL there: prior_where_seen)
            self.__dict__['prior_where_seen'] = (
                float(there.float().mean()),
                float(kl[there].mean().detach()) if there.any() else float('nan'))
            kl = kl * th.where(there, float(factor), 1.0)
        return values, log_prob, entropy - self.__dict__['prior_scale'] * kl
