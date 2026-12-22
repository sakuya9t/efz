"""Matches begun from kept moments (finetune.py --moments): practice of one situation among
the learner's matches, as a player sets a position up in training mode and plays it out
again and again.

    kept = Moments({'kano': 0.5}, near=80, far=200, limit=600)   # the run's, over its chunks
    kept.attach(env, chars)        # each chunk's EfzSB3VecEnv; chars: each match's opponent
    kept.take()                    # the chunk's counts

The situation is the ground in front of the opponent: both players free and on the ground,
`near` to `far` pixels apart, the learner with `hp` of its bar left (in_front). The
learner's whole matches against the characters named are watched for it, and each time it
comes about the moment is kept: the game, with what both players had seen and input
(EfzSB3VecEnv.keep_moment). Of the environments of those matches a share then play from
kept moments only: one drawn from the pool, played for `limit` steps and ended there as at
a time limit, so that the value of the last view stands in for the rest of the match, then
the next. The rewards are the match's own, the opponent is the file the environment would
play anyway (its player begins anew, as at a match's start), and the reaction time holds:
the learner's first views are the ones it had then.

Why: against the league's Kano the Ikumi agent stands at range and guards, and when a
scripted way in takes it to her it is hit there (docs/ikumi.md); the ground in front of her
is a few steps in a hundred of its matches against her.

The pool is this process's (a save state loads only where it was made): a run started
again fills it again. A pool under `ready` moments plays nothing: until then the share's
environments play whole matches as the others, and leave them once it is ready.
"""

import zlib

import numpy as np

import tactics

INTRO, ROUND_OVER, SELF_HP, SELF_X, SELF_ACT, SELF_AIR = 2, 3, 8, 13, 18, 39
OPP_HP, OPP_X, OPP_ACT, OPP_AIR = 40, 45, 50, 71
FREE = [a for a in tactics.FREE if a < 0x4]  # standing, walking, crouching


def in_front(view, near, far, hp=0.0):
    """Where, of the rows of a player's view of the game as it is, both stand free on the
    ground near to far pixels apart in a round under way, the viewer with hp of its bar."""
    d = np.abs(view[:, OPP_X] - view[:, SELF_X]) * 320
    act = np.round(view[:, [SELF_ACT, OPP_ACT]]).astype(int)
    return ((view[:, INTRO] == 0) & (view[:, ROUND_OVER] == 0) & (d >= near) & (d <= far)
            & np.isin(act, FREE).all(1) & (view[:, SELF_AIR] <= 0) & (view[:, OPP_AIR] <= 0)
            & (view[:, SELF_HP] >= hp) & (view[:, OPP_HP] > 0))


class Moments:
    """shares: {character: the share of the environments of the matches against it that
    play from kept moments}. size: the moments held for a character; once full a new one
    takes a random one's place with probability keep, so the pool follows the learner.
    limit: the steps a match from a moment lasts (0: to the match's end)."""

    COUNTS = ('seen', 'kept', 'played', 'limit', 'won', 'lost', 'steps', 'dealt', 'taken', 'left')

    def __init__(self, shares, near=80, far=200, limit=600, size=300, keep=0.25, hp=0.3,
                 ready=16, seed=0):
        self.shares = dict(shares)
        self.near, self.far, self.limit, self.hp = near, far, int(limit), hp
        self.size, self.keep, self.ready = int(size), keep, min(int(ready), int(size))
        self.rng = np.random.default_rng([seed, 0x6d6f])
        self.pools = {c: [] for c in self.shares}
        self.counts = {c: dict.fromkeys(self.COUNTS, 0) for c in self.shares}
        self.who = []

    def attach(self, venv, chars):
        """A chunk's environment (an EfzSB3VecEnv with one learner a match). chars: each
        match's opponent's character, None where the match is not one to watch (the
        CPU's: a saved game keeps who is the CPU). Returns the mask of the environments
        that play from moments."""
        if venv.k != 1:
            raise ValueError('moments: for a learner against opponents, not self-play')
        n = venv.n
        self.who = [c if c in self.pools else None for c in chars]
        self.drill = np.zeros(n, bool)
        for c, share in self.shares.items():
            idx = np.flatnonzero([w == c for w in self.who])
            k = int(round(len(idx) * share))
            if k:
                self.drill[self.rng.choice(idx, k, replace=False)] = True
        self.watched = np.array([w is not None for w in self.who])
        self.begun = np.zeros(n, bool)   # the match is one from a moment
        self.was = np.zeros(n, bool)     # the situation held on the step before
        self.length = np.zeros(n, int)
        self.hp_before = np.zeros((n, 2))
        self.before = np.zeros(n)        # the return its moment's game had (not the match's)
        self._cut = np.zeros(n, bool)
        venv.moments = self
        return self.drill

    def _ready(self):
        return np.array([w is not None and len(self.pools[w]) >= self.ready for w in self.who])

    def cut(self, venv):
        """The matches to end on this step: those from a moment at their limit, and the
        whole matches of the environments that play from moments once there are some."""
        over = self.length + 1 >= self.limit if self.limit else np.zeros(len(self.who), bool)
        self._cut = self.drill & self._ready() & (~self.begun | over)
        return self._cut

    def _offer(self, venv, i):
        c, pool = self.counts[self.who[i]], self.pools[self.who[i]]
        c['seen'] += 1
        if len(pool) >= self.size and self.rng.random() >= self.keep:
            return
        m = venv.keep_moment(i)
        m['state'] = zlib.compress(m['state'], 1)  # (5.7 MB each as they are, 1.7 so)
        c['kept'] += 1
        if len(pool) < self.size:
            pool.append(m)
        else:
            pool[self.rng.integers(self.size)] = m

    def step(self, venv, ended, infos):
        now = venv.env.obs[:, 0]
        if infos is None:  # a reset: nothing is under way
            self.begun[:] = False
            self.was[:] = False
        by_game = np.asarray(venv.env.terminated, bool) | np.asarray(venv.env.truncated, bool)
        # (a match the game ended shows the next one already: its last view is kept apart)
        last = np.where(by_game[:, None], venv.env.final_obs[:, 0], now)
        hp = last[:, [SELF_HP, OPP_HP]] * 9999.0
        self.length[self.begun] += 1
        for i in np.flatnonzero(self.begun):  # (a new round's full bars are no loss)
            c = self.counts[self.who[i]]
            c['taken'] += max(0.0, self.hp_before[i, 0] - hp[i, 0])
            c['dealt'] += max(0.0, self.hp_before[i, 1] - hp[i, 1])
        if infos is not None:
            winner = venv.env.info['winner']
            for i in np.flatnonzero(ended & self.watched):
                c = self.counts[self.who[i]]
                if self.begun[i]:
                    c['played'] += 1
                    c['steps'] += int(self.length[i])
                    c['limit'] += not by_game[i]
                    c['won'] += bool(by_game[i] and winner[i] == 0)
                    c['lost'] += bool(by_game[i] and winner[i] == 1)
                    infos[i]['moment'] = 'end' if by_game[i] else 'limit'
                    infos[i]['episode']['r'] -= self.before[i]
                elif not by_game[i]:
                    c['left'] += 1
                    infos[i]['moment'] = 'left'
        # The situation as it comes about in a whole match: kept.
        ok = self.watched & ~ended & ~self.begun & in_front(now, self.near, self.far, self.hp)
        for i in np.flatnonzero(ok & ~self.was):
            self._offer(venv, i)
        self.was = ok
        # The matches that begin, from moments where the environment plays them.
        self.begun[ended] = False
        for i in np.flatnonzero(ended & self.drill):
            pool = self.pools[self.who[i]]
            if len(pool) < self.ready:
                continue
            m = pool[self.rng.integers(len(pool))]
            venv.begin_from(i, dict(m, state=zlib.decompress(m['state'])))
            venv.env.seed(i, int(self.rng.integers(2 ** 62)))  # (its next matches: not the moment's)
            self.begun[i] = True
            self.length[i] = 0
            self.before[i] = float(venv.env.info['episode_return'][i, 0])
        self.hp_before = venv.env.obs[:, 0][:, [SELF_HP, OPP_HP]] * 9999.0

    def take(self):
        """The counts since the last call, by character: moments seen and kept, the pool
        now, the matches played from moments with how they ended (at the limit, the match
        won, lost), their length and the HP dealt and taken in one, and the whole matches
        left for them."""
        out = {}
        for c, n in self.counts.items():
            k = max(1, n['played'])
            out[c] = dict(pool=len(self.pools[c]), seen=n['seen'], kept=n['kept'],
                          played=n['played'], limit=n['limit'], won=n['won'], lost=n['lost'],
                          steps=round(n['steps'] / k), dealt=round(n['dealt'] / k),
                          taken=round(n['taken'] / k), left=n['left'])
            self.counts[c] = dict.fromkeys(self.COUNTS, 0)
        return out
