# Agents in the game

A trained agent plays in the native game itself: a side of VS HUMAN, chosen on character
select, or this computer's side of a network match. The game runs the agent's network
on its own, from an agent file, without Python or any machine learning library, so an
agent can go to anyone who has the game.

| Source | What it is |
|---|---|
| `python/efz_env/export.py`, `python/examples/export_agent.py` | A pack (or a model.zip and its config.json) written as one agent file (`.efzagent`), checked against what it came from |
| `python/examples/unpack_agent.py` (`export.py`'s `unpack_agent`) | An agent file back as a model.zip, its config.json and its combo library: to train it further or work on it |
| `port/agent/observe.cpp` | The agent's view of a fight, 172 numbers (168 until the characters' own gauges were in it: a file made on those plays on): the training library's observation, one file for both |
| `port/agent/policy.cpp` | The agent file read (its modules checked), its networks run, and an agent playing a side as `play.py` plays it |
| `port/agent/routes.cpp` | Its combos from a library's routes, planned on copies of the fight as `play.py --assist` plans them |
| `port/agent/play.cpp`, `port/agents.h` | The game's side: character select, the fight, the NET PLAY row, what the screen shows |

## Making an agent file

```sh
python python/examples/export_agent.py tmp/efz-round15b-pack.zip
#   tmp/round15b/agent-league15-s1/avg.zip: in the file: policy
#   tmp/round15b/combo-library-victims.npz: in the file: routes
#   tmp/round15b/combo-library-victims.marks.json: in the file: routes (its join points)
#   tmp/round15b/combo-chooser15/chooser.pt: in the file: chooser
#   runs/human-ayu/redteam.py: not needed: the pack's code: the game plays its own (port/agent)
#   ...
# .../agent-league15-s1-round15b.efzagent (11.1 MB): "agent-league15-s1 round15b",
# policy:1,routes:1,chooser:1; its combos from 848 routes, planned again at each new move's
# hit (10110 joined at a later move); the chooser's when a plan is late. ...
python python/examples/export_agent.py --show agents/agent-league15-s1-round15b.efzagent
```

A pack (`play.py`'s zip, the one that carries an agent by hand) goes into the file whole:
its model, its combo library's routes, the library's join points and its chooser, so the
one file is all the agent plays with. It plays as the pack's `play.py` plays it: as an
`agent.json` in the pack says (runs/human-ayu's `efz_env.modules` manifest: its `routes`
module's library, chooser, `replan`, `per_start`, `victims`); without one, a library with
join points (round 15b's) is planned again at each new move's hit, 24 routes a plan, and
one without (round 15's) once at the first hit, 12. Each of the pack's files is listed with
what became of it: carried in the file, or not needed (the pack's Python code, which the
game has natively in `port/agent`; its README, launcher, the chooser's training record).
A file the agent file can't carry (another kind of module, such as `agent.json`'s `oki`,
or anything it doesn't know) stops the export, naming it; `--drop` leaves it out, as it
does a part: `--drop chooser`, `--drop marks` (planned once), `--drop routes` (its own
combos). `--replan` / `--once` and `--per-start N` change how it plans.

A model alone works too: a `model.zip` (or `avg.zip`) from `train.py` or
`runs/human-ayu/finetune.py`, with the `config.json` beside it that `play.py` reads too:
how often it decides (`frame_skip`), how many steps of its own inputs it sees (`history`)
and how late it sees the game (`delay`, the reaction time). `--library` gives it its
combos from a combo library's routes (its join points beside it, `LIBRARY.marks.json`),
`--chooser` that library's chooser, `--victims` keeps the routes to those characters
(`play.py --assist-victims`).

`--name` sets what the game shows (default: the model's folder), `--version` what it shows
beside it (default: a pack's name, `round15b` for `efz-round15b-pack.zip`), `--char` the
character it plays (default: the first of its training's `chars`), `--out` the file
(default beside the pack or model, `NAME-VERSION.efzagent`). Exporting needs
stable-baselines3, torch and the efz_env library, and checks the file, each part against
what it came from: run in the library, its log-probabilities must be the model's (round
15's agent's agree to 5e-5), its chooser's values the chooser's (within 0.01 HP), its
routes and their pool as many as written.

Copy the file into a folder named `agents` in the game's folder, or in its save folder
(where `key.ini` is written). The game reads the folders at startup, at each F5 or F6,
and each time NET PLAY's screen opens.

What the file holds (its layout is in `port/agent/policy.h`), in modules, each of a
version, which its header lists (`modules=policy:1,routes:1,chooser:1`):

| Module | What |
|---|---|
| `policy:1` | The actor of the model's policy (`efz_env.policy.EfzPolicy`'s features, embeddings and layers, or SB3's MlpPolicy), the 45 control bytes of its actions, the settings above |
| `policy:2` | The same, of a model made on the view with the characters' own gauges: the key `view` (172). A file without it is `policy:1` and is played on the 168 numbers before them |
| `routes:1` | The library's routes (each combo's inputs as actions, the move it starts from and the character it was landed on: no player names), how the planner takes them, and with replanning its pool: each route from its start and from each of its join points, in the planner's order |
| `routes:2` | Adds one recorded contact position per route-pool entry. After replaying its blind inputs on a copy, the planner reserves `route_context_keep` entries in the previous order and fills the other slots with continuations recorded in similar positions. It still simulates at most `route_per_start` library entries. Retraining a model with `export_agent(..., parts_from=original)` preserves the recorded positions. |
| `chooser:1` | The chooser's network (a copy of the agent's features and its head) |

A game refuses a file with a module, or a version of one, that it doesn't play, and says
which ("the agent has the module oki:1, which this game doesn't play ...: a newer game
does"). The header also says where each part came from (`source.pack`, `source.model`,
`source.library`, `source.marks`, `source.chooser`: its name and SHA-256), the exporter
and its revision, when, and what of the pack was dropped; the game writes those to
`efz.log` when it first plays the file, and the menus show the version beside the name.
Beside its modules a file carries its training part, which a game doesn't read (below,
"Working on from an agent file"). The game
still reads the first files (format 1, before November 15: the policy and perhaps its
routes); a game from before then can't read format 2 ("an agent file of another
version").

## Working on from an agent file

An agent file is also how an agent is released: one file to play in the game, to train
further, and to measure. So it carries, beside the modules a game plays, a **training
part**: the rest of the model (the critic: its features, layers and value), the model's
`config.json` (`train.config`: how it sees the game and what it was trained against; the
home folder written as `~`), PPO's settings (`train.sb3`), and with `--optimizer` Adam's
moments. The routes carry what the planner in Python reads beyond the game's (each one's
damage, whether it was kept for its victim, its join points). These are keys and tensors
of no module (`train`, `train.*`, `routes.damage`, `routes.kept`, `routes.marks*`): a game
reads past them, so a game that played the file before plays it now, and
`export_agent.py --no-train` writes a file without them (half the size, to play only).
Round 16's agent with 848 routes: 5.2 MB to play only, 9.6 MB with its training part,
27 MB with the optimizer's moments.

```sh
python python/examples/unpack_agent.py agents/ayu.efzagent --out work/ayu
#   work/ayu/model.zip: the file's model, the critic too (log-probabilities within 4e-05 of the file's)
#   work/ayu/config.json: its settings
#   work/ayu/combo-library.npz: its routes, as a combo library (--assist)
python runs/human-ayu/finetune.py --start work/ayu/model.zip --out runs/mine ...
python runs/human-ayu/evaluate.py --p1 work/ayu/model.zip --p1-assist work/ayu/combo-library.npz ...
python python/examples/export_agent.py runs/mine/avg.zip --parts-from agents/ayu.efzagent
```

- **Unpacking** makes the model anew from the file's numbers and its JSON: a
  Stable-Baselines3 PPO model with the file's weights (round 16's agent: all 27 tensors
  the same to the last bit, its steps and PPO's settings too), its `config.json`, and
  the routes as a combo library with its join points (`load_routes` reads the same 848
  routes from it as from the library they came from). Nothing in the file is run or
  unpickled, so a file from anyone can be unpacked. `packed.json` beside them says which
  file they came from.
- **The tools take the file itself** where they take a model.zip: `efz_env.agent.Agent`
  (so `evaluate.py --p1 FILE.efzagent`, `play.py --agent`), and `finetune.py`'s `--start`
  (unpacked into the run's folder), `--vs`, `--team`, `--prior`, `--old`, `--combo`:
  released agents as the start of a run, or as its opponents. An evaluation of the file
  is the model's: 12 seeded matches gave the same results to the last count.
- **Packing again**: `export_agent.py MODEL --library ...` as before, or `--parts-from
  FILE.efzagent` for a model trained further without the library at hand: the file's
  routes and chooser go into the new one as they are (`--keep routes`: without the
  chooser, which was trained for the agent it came with).
- **Older files** (written before 15 November, or with `--no-train`) hold only the actor:
  unpacked, the critic is new (its features the actor's) and training has to teach the
  value again first; their routes stay in the file (no damage kept: `--parts-from`
  carries them over, a combo library isn't written).
- Not carried: the chooser as `combo_net.py`'s `chooser.pt` (it goes from file to file
  with `--parts-from`), a run's history (`finetune.json`), and the prior a run pulled
  toward.

## Playing against one

On the title, VS HUMAN, then on character select:

- **F5** switches who plays P1: you, then each agent in the folders in turn (by the name
  in the file), then you again. **F6** does the same for P2. **Shift+F5** and
  **Shift+F6** go the other way, so the last agent is one press from you. The bottom of
  the screen says who plays each side.
- An agent's side picks its own character (the one it was trained to play) by moving the
  cursor and pressing A, and keeps the colour it lands on. The stage is yours to pick.
- With P1 an agent, you play P2 with P1's controls (your usual keys) as well as P2's.
- Two agents can play each other: F5 and F6 both.

In the fight the agent plays as `play.py` plays it: from the first frame the controls do
something, a decision every `frame_skip` frames, the game seen `delay` decisions late (14
frames for the human-like agents: a person's reaction), its own last inputs seen at once,
nothing pressed during the intros and KOs. It draws its choices at random by the
network's probabilities, as `play.py` does without `--deterministic`, from a random
generator of its own.

`--agent-p1 FILE` and `--agent-p2 FILE` on the command line start with those sides played
by those agent files (a name in the agents folders, or a path).

Each fight's record ([logging.md](logging.md)) names the agent that played each side, and
the REPLAY menu's records (Tab) play it back, the agent's side labelled as in the fight.

## Its combos: the routes

An agent file with routes plays its combos as `play.py --assist` does
(`runs/human-ayu/combo_support.py`'s LiveRoutes, with `redteam.py`'s planner); the fight's
label says `+routes`. At the frame its hit lands (its combo counter goes from 0), it
chooses its inputs for the 14 frames until it sees the hit, from what it has seen already;
the game is copied, and on the copy those inputs are played with the opponent holding
back. From there the library's combos that start with the move that hit (the first 12, or
24 replanning, long enough, those landed on this opponent first) and its own play are
each played on a copy, the opponent guarding once it can, until the combo ends. When it
sees its hit, it plays the one that dealt the most if that beats its own play, and if the
game is where the plan expected (the opponent did hold back, or it didn't matter) and the
combo goes on; else it plays on by itself.

**Planned again** (round 15b's, `route_replan`): a recorded combo fits the position it was
made in (the corner, mid-screen) and hardly any other, so at each hit of a new move in the
combo it plans again. Its inputs until it sees that hit are the route's it is on; the
options are the rest of that route, the library's combos joined where that same move hit
in them (their join points: from there their inputs are what followed that move, worth
the damage they made after it), and its own play. A hit that lands while a plan is awaited
is planned on once it is in, the routes joined that much further in. On the eight
person-like league opponents this took round 15's agent from 81% of wins (own HP lost 64%)
to 90% (55%), 1,240 HP a combo to 1,530 (README-round15b).

The copies are the game's own fight, saved and written back as netplay's rollback saves
it (`agent/routes.h`, `agent/play.cpp`), and worked on in the time between frames. A plan
of 24 routes is about 100 ms of a fight's frames run on copies (150-270 at most), and a
frame leaves about 12 of its 15.6 free, so the 14 frames before the agent sees its hit
are about enough. If a combo's first plan isn't done by then, the frame waits for it 40 ms
at most (8 in a network match), then **the chooser** decides, if the file has one: from
what the agent sees then, it says what each of the library's combos of that move (the
first 12) and its own play would deal, and the most promising is played from memory if it
promises 200 HP more than its own play (`combo_net.py`'s NetPlanner); without a chooser,
or if it says its own play, the agent plays on by itself. A later plan not done in half a
frame (8 ms): the combo goes on with the route it is on.

A plan not done when it is due is chosen from the options played to their end by then
(`Planner::Settle`), the rest of the route it is on played first. Such a plan takes a
route only if the route still deals something from there (or more than its own play,
where that was played), and cuts it one frame after its last hit on the copy. At a
combo's last hit the rest of a recording deals nothing; kept, its leftover inputs held
the agent until the combo counter cleared, 54 frames into the knockdown, and the okizeme
was not planned ("the opponent up too soon"). On the tester's machine three plans in
four were chosen this way on 28 and 29 November and the okizeme was planned at 53-59% of
the knockdowns, where the builds before had 79%; with the routes' work limited the same
way (`evaluate.py --p1-plan-budget 3500,27`) the okizeme is played at 51% of the
knockdowns without the rule and 96% with it.

The copies' frames are not
drawn, heard, recorded or sent: no sound (`sound.cpp`), no keys (`input.cpp`, and the
network match's function keys), no replay written, the fight recorder's tick hooks set
aside, and when the fight is written back nothing of them is left. With `--fast` (no time
between frames) each plan is waited for until it is done.

What the routes did goes to `efz.log` at each fight's end: plans asked (and of them at a
later move's hit), made, routes chosen, plans dropped and why (late, and of those how many
the chooser played for; the game elsewhere, the combo over), the time a plan took and the
time the game waited for one.

One difference from `play.py`: a route that ends a round before the last with a KO is
counted at what it dealt, the opponent's whole HP. The Python planner's copies run on
through a KO within a step (`skip_noninteractive`), so they miss the KO's last blow and
count such a route short.

## Its okizeme: planned from people's

An agent file with the module `okiplan:1` plans what it does at its opponent's knockdowns
as `runs/human-ayu/okiplan.py` does in evaluations (`port/agent/mix.h`; the reasons and
the measures: docs/training-v2-log.md, "The planned okizeme"). Without it an agent's okizeme
is its network's, which is one low attack whoever it plays.

    python runs/human-ayu/oki_library.py --answers ~/data/efz-replays/oki-library.npz
    python python/examples/export_agent.py runs/human-ayu/agent-league17-s1/avg.zip \
        --library ~/data/efz-replays/combo-library-victims.npz --replan \
        --okizeme ~/data/efz-replays/oki-library.npz \
        --okizeme-option per_plan=5 --okizeme-option window=40 \
        --okizeme-option skip=0.05 --okizeme-option think=14

The library (`oki_library.py`) is what a character's players did in the community's
replays from each knockdown they made to their first contact on the riser, with its
timing: 8,499 for Ayu. `--answers` writes beside it what the game needs and has no other
way to know: each character's reversals on rising and the moves that are invincible from
their start. The file is about 5 MB larger for them.

- **When.** On the frame its opponent is knocked down (as the game is), it chooses its
  inputs for the frames until it sees the knockdown (its `delay`), as the routes do at a
  hit, and then `think` frames of crouching guard; the planner works in the game's spare
  time over those frames, from where they leave the fight. A knockdown at a combo's end
  waits until the routes' plan and route are done.
- **From the knockdown's first frames** (`okiplan:4`; each off unless set). `ready`: a
  knockdown that comes `delay` frames or more after the hit of its own that made it is
  one it saw coming (the hit seen, the fall watched: the tester's knockdowns begin 39
  frames after the agent's last hit, 17 at the least in twenty), and is planned for
  without the `delay` frames of its own play first. The plan is then due after the
  `think` frames alone, about 150 ms of the game's spare time where a plan takes
  100-160: one not done is drawn from the options played against every answer by then
  (the library's are played first; the log line counts them). `lead`: the `think` frames are the
  inputs of the library's entry whose player was nearest to where the agent is, that
  long before the rising, instead of a guard: people are on their way from the
  knockdown's first frame (from 220 pixels or more they jump and fly in at once), and
  the entry is still one of the plan's options once those frames are played. `walk`
  (pixels): where no entry is near, a walk in from further than that. The planner looks
  these frames up on a copy on the frame the plan is asked for.
- **Timed to the rising** (`okiplan:4`'s `meaty`, frames; off unless set). Each of the
  library's options is first played once against a riser that guards. If its first
  touch comes more than `meaty` frames after the riser's first free one, the entry is
  taken from that many steps further in (the riser up that much sooner in it), where its
  player still stood as the agent stands and had not begun the move's input. People's
  entries touch within three frames of the rising a third of the time; one that comes
  later loses to a button.
- **What it tries.** The library's okizeme whose player stood where the agent stands, as
  many frames before the rising as are left (an entry is played with its recorded rising
  on the frame this opponent rises), at most `per_class` of a kind (how it comes in, how
  it is guarded, the side; a throw) and `per_plan` in all; a wait (a crouching guard
  through the rising: the bait); and its own play. Each against a riser that guards
  crouching, guards standing, reverses, jumps away, or presses a button; an answer this
  opponent is expected to give less than `skip` of the time isn't played. With `out`
  (`okiplan:3`; off unless set) a riser with its back to a wall and the agent on the
  open side jumps forward over the agent in its jump answer, with a second jump at the
  top, instead of up-back.
- **What it draws.** Each answer's share comes from what it has seen this opponent do on
  its wake-ups and how it guards (counted from its own late view; kept from one match to
  the next of the same seat, older matches counting 0.7 each), over a prior of the
  community's players. An option's worth is the HP it took less the HP it lost by
  `window` frames after the rising, a first hit either way counted as a combo; the draw
  is by exp(expected worth / `temperature`), or with `doubt` the mix that still does
  well if the shares are wrong. With `touch` (`okiplan:4`; HP) an option that met the
  riser's guard and left nobody hit is worth that much more against that answer: the
  turn kept, where a guarded okizeme and a wait otherwise both count nothing.
- **Playing it.** Once it sees the knockdown and the game is where the plan expected, it
  plays what was drawn, until the inputs end or it sees itself hit. If the okizeme hits,
  the routes plan from that hit with the rest of the okizeme as one of their options.

The game's planner differs from an evaluation's `okiplan` module in what a frame's spare
time affords: fewer options (5 or 6, not 10), a shorter look after the rising, a
crouching guard after an option's inputs on the copies instead of the network on every
copy (`okiplan.py`'s `after=guard`), and the `think` frames. An evaluation with those
settings is what the game plays; `evaluate.py --p1 FILE.efzagent --p1-native` runs the
game's own code (`runs/human-ayu/native_agent.py`: each match's player attached to its
environment, `NativeAgent.attach`), which is how a file is measured before a person
meets it. `tests.test_agents.OkizemeAsOkiplan`: the same counts from the same views as
`efz_env.memory`, at a knockdown the same options, the same worth against each answer
and the same mix as `okiplan.py`, and plans made and played in a match.

The log has a line a fight: knockdowns planned for, plans made and played and what was
drawn by kind, plans dropped and why, the time a plan took and the game waited, and what
it now expects of this opponent's wake-ups.

A file's okizeme is carried into a file of a model trained further by `--parts-from`
(`--keep routes chooser okiplan pressplan airthrow`, the default), where
`--okizeme-option KEY=VALUE` sets the carried planner's settings; `unpack_agent.py` doesn't
write the library back as a file. A game older than the module refuses the file and says which
module it doesn't play.

## Its pressure: planned from people's

An agent file with the module `pressplan:1` plans what follows each of its guarded moves
as `runs/human-ayu/pressplan.py`'s live plan does (`mix.h`'s `Press`, the okizeme's
planner from a guard instead of a knockdown; docs/training-v2-log.md, "The planned
pressure"). Without it an agent's pressure is a low or nothing after each guard, with no
throw.

    python runs/human-ayu/pressure_library.py --answers ~/data/efz-replays/pressure-library.npz
    python python/examples/export_agent.py MODEL.zip --library ... --okizeme ... \
        --pressure ~/data/efz-replays/pressure-library.npz

The library is what a character's players did next when a move of theirs was guarded and
they could act again beside the guarding player (17,963 for Ayu: the next move, a throw,
an overhead, holding, backing off), each with the frame advantage it was done at.

- **When.** A plan has no time between seeing a guard and acting on it. So on the frame a
  move of the agent's touches the opponent's guard (as the game is), its inputs for the
  14 frames until it sees the guard are chosen at once (its own play's, from what it has
  seen: what it would have pressed anyway), and the planner works over those frames, from
  where they leave the fight with the opponent holding its guard: then a crouching guard
  until the agent is free (at most `max_wait` frames, else nothing is planned), then the
  follow-up.
- **What it tries.** The library's follow-ups done at the same frame advantage (within
  `slack` frames) and distance (within `tolerance` pixels), a wait (the bait) and its own
  play, each against a guarding player that goes on guarding crouching or standing,
  reverses on its first free frame, jumps away, or presses a button. The shares come from
  what this opponent did after its guards so far; the draw is the mix that holds up if
  those shares are wrong (`doubt` 0.3).
- **Playing it.** When it sees the guard and the game is where the plan expected (the
  opponent did hold its guard), it plays the wait and the follow-up; if the follow-up is
  guarded it plans again from that contact, and if it hits the routes take it from the
  hit. Nothing planned (a hit either way first, the agent not free in time, the opponent
  gone): its own play.

A plan is about 0.6 of a route plan (4 options, the answers expected 5% of the time or
more, 40 frames past the guard). `tests.test_agents.PressureAsPressplan`: from the frame
of a contact the same wait, the same view expected, the same options and worth as
`pressplan.live_plan`, and plans made in a match. The log has a line a fight, as the
okizeme's.

## Its catch: an air throw inside the recovery

An agent file with the module `airthrow:1` air-throws an opponent that recovers in the air
out of its combo, when a throw catches before the recovery is over (`mix.h`'s `Catch`,
`runs/human-ayu/airplan.py`'s sure throw; docs/training-v2-log.md, "The air"). An opponent
that presses out of a combo in the air is free again beside the agent, and nothing
touches it until its recovery ends, except an air throw (`src/ayu.cpp`: C with forward
held, in the air within 100 pixels of an opponent in the air that is in no hit reaction
and no guard). In the community's replays that is the catch that works: half of the air
throws tried on a recovery catch, a fifth of anything else.

    python python/examples/export_agent.py MODEL.zip --library ... --air-throw

No library and no guess about the opponent: until its recovery ends it can do nothing,
so what a copy of the fight shows is what will happen.

- **When.** On the frame the opponent goes from a hit reaction into its air recovery (as
  the game is), the agent's inputs for the 14 frames until it sees the recovery are
  chosen at once (its own play's), and the planner works over those frames from where
  they leave the fight.
- **What it tries.** C with forward held after every second frame, up to 24 and the
  recovery's end: of holding forward in the air, of a second jump at the opponent, of a
  dash at it; from the ground, that far into a jump at it or straight up. Each on a copy
  until the recovery's end; the one that catches soonest.
- **Playing it.** When it sees the recovery and the game is where the plan expected, it
  plays that throw. None that catches (the opponent too far, the agent still in a move,
  under 3 frames of the recovery left, further apart than `air_near` pixels): its own
  play, as before.

A plan is at most 32 throws of at most 60 frames on copies. `tests.test_agents.
CatchAsAirplan`: from the frame of a recovery the same view expected, the same frames of
the recovery left and the same throw as `airplan.live_throw`, and plans made in a match.
The log has a line a fight ("...'s catches").

## Its reactions

An agent file with the module `react:1` does three things a person does by sight, or by how
the match has gone, that the trained play does not (`policy.h`'s `React`; docs/round37.md has
what each was measured against). Each is a key of its own and off unless the file has it.

    export_agent(model, out, parts_from=FILE,
                 react=dict(recover=1, grab=1, high=react_high(framedata, names)))

- **A standing guard by sight** (`react_high`: `character:move,move;...`). The moves that only
  a standing guard stops, per character (`export.react_high`: `framedata.json`'s, those that
  hit 12 frames or later; the jumping normals are left out, an attacker in the air is stood up
  against already). When the agent sees the opponent in one of them on the ground, a guard of
  its own play's (back or down-back, no button) is the standing one, and its rising's guard
  (`rise:1`) stands. It sees the move `rise_sight` frames late (its delay unless that says
  fewer), so a move that hits before then is not helped.
- **Its air recoveries by how they have gone** (`react_recover`). A recovery has no
  invulnerability and starts the attacker's damage scaling again; the fall it replaces ends in
  a knockdown and the opponent's okizeme. Which costs less is the opponent's doing, so the
  match counts both. A fall (the air hit reaction as the agent sees it) with the opponent
  within `react_recover_near` pixels is drawn for once: with the probability
  1 / (1 + exp((recovered − stopped) / `temperature`)) no button is pressed until it sees
  itself out of the reaction. `recovered` is the mean HP swing over `window` steps of its own
  to play (not hit, down, rising or thrown) after the
  near recoveries it let out, `stopped` the same after the falls it did not recover from
  (counted from the first frame it could have), each over a prior counting as `prior` falls:
  `worth` for a recovery, `base` for a fall stopped, lower, so that it recovers as its play
  does until the match says otherwise. A fall is followed until its window is over or the
  next begins; one it is hit in before it has hit anything counts from then, as `caught` HP
  lost at least, so that the next fall of the same loop is drawn for knowing it. The account
  is kept from match to match, scaled by `decay`. Further away than `near` it recovers as its play
  says.
- **EX Nanase's grab guessed out of** (`react_grab`). While she holds the opponent the game
  reads its first press (on the hold's third sprite frame): C escapes her A follow-up, B her B
  follow-up, and each follow-up that has one after it reads a first press again the same way
  (`src/exnanase_states.cpp`). Seeing the hold or such a follow-up, the agent guesses for that
  state anew: one of the two buttons, four presses every other frame and then nothing, so that
  the next state's first press is the next guess's. B with the share of her B choices after
  that state it has seen (one of each counted before any; an escape counts as the choice its
  button answers; kept from match to match at 0.7). It sees each state `delay` frames in; a
  press of its own play's before that is the one the game reads.

`tests.test_agents.Reactions`: the guard, the account and the grab on what an agent sees. The
log has a line a fight ("...'s reactions"), and `NativeAgent.stats()` the same counts
(`react_*`). `runs/human-ayu/tape37.py` plays each reaction from the moments of a session's
records that it answers.

## Its way in

An agent file with the module `approach:1` walks in on the characters it names, where the
trained play stands at range in guard and loses on chip (`policy.h`'s `Approach`;
docs/ikumi.md has what it was measured against: Ikumi against the league's Kano).

    export_agent(model, out, parts_from=FILE,
                 approach=dict(against={kano: [0x103, 0x100]}, range=200.0))

- **Against** (`approach_against`: `character:move,move;character`). The opponent's
  characters it is on against, each with its moves that send shots. Against any other
  character the file plays as it does without the module.
- **The walk.** Free on the ground `approach_far` pixels or more from an opponent seen in no
  hit reaction, it holds forward. It holds a guard (standing; crouching with
  `approach_crouch`) while a shot it sees should be within `approach_guard` pixels of it by
  now (its place in the late view carried on by its speed, less its own steps since), and while the
  opponent is seen in one of the moves named within `approach_range` pixels: a shot let go
  in front of it covers most of the way in the frames before it is seen, the move that
  sends it is seen from its start. Within `approach_reach` pixels it presses down + B three
  times and its own play goes on. A hit on it, its own hit seen, a jump, a round's end or
  `approach_until` steps end the walk; the next begins `approach_rest` steps later at the
  soonest.
- **What it reads.** The opponent, its shots and the agent's own hit as the agent sees
  them (`delay` steps late: the three presses are played out whether the first has hit or
  not); its own place, and whether it is free to act, from the game as it is.

`tests.test_agents.WayIn`: the walk, both guards, the press. The log has a line a fight
("...'s way in"), and `NativeAgent.stats()` the same counts (`approach_*`).
`runs/human-ayu/ikumi_file.py` puts it in Ikumi's file against Kano (`--approach` for other
characters, `--no approach` for none).

## Over the network

NET PLAY's screen has a row **PLAYED BY**: YOU, or an agent (left and right switch; it is
kept in `netplay.ini`). With an agent there, the agent plays this computer's side of the
match: it picks its character, then you pick the stage, and it plays every fight. The
match screen writes `[agent NAME]` after your name. From the command line:

```sh
efz --data DIR --host --agent agent-league15-s1.efzagent
```

The other player sees a player: an agent plays through this side's input, the one byte a
frame that Revival's protocol carries, exactly where your controls' byte would be
(`Session::ReadInput`). Nothing else changes, which is what keeps it playing EfzRevival
1.02h:

- **Not the game's random numbers.** The agent's choices come from its own generator, not
  `rand()`, which Revival replaces with a generator both sides keep in step.
- **Once a frame.** It decides once for each frame of input, when the session reads this
  side's input; rollback runs frames again with the inputs already decided and never asks
  it again.
- **What a player sees.** It sees the frame the screen shows, the one the session runs
  last with the drawing on (`Session::RunFightFrames`), with the other side's latest inputs
  predicted as for a person; then the input delay applies to it as to a person.

So the agent's reaction is its trained `delay` plus the match's input delay, as a person's
is their own plus the input delay. On character select it waits for each press to show
(the ping's frames) before the next.

Its routes too: a plan starts from the frame shown, the one it sees, and is made on copies
between frames, out of the session's frames; nothing of it reaches the match, its sounds,
its replay or the sync records. A plan is dropped more often online (the game elsewhere):
the opponent's inputs, or a rollback, change the frames it was made for.

## Rule-based neutral

Use the [CPU version matrix](cpu-matrix.md) to compare the original CPU,
current rules and saved revisions in seeded headless matches.

The native game's VS CPU and ARCADE modes default to **CPU RULES** and
**CPU COMBO** on. Each switch respects its saved value in `options.ini`
(`cpu_rules` and `cpu_combos`). Change them in **OPTIONS → NATIVE**.
Turn both off for the original CPU. To enable both for one run regardless
of the saved choices, use

```sh
efz --cpu-rules on --cpu-combos on
```

The switches are independent. With CPU RULES on, each offline CPU uses
controller inputs for movement, defence, throws and normals. For specials
and supers it submits the character's command ID after both pads have been
read. Each character's `StartCommand` checks resources, state and cancels.
The rules also discard unintended special commands from the pad history,
so a forward step followed by 236 cannot turn a planned shot into 623.
On hit, after any short confirm described below, [CPU COMBO](#the-cpus-combos)
takes over if enabled and a usable file is available. Otherwise the game's CPU
handles the remaining hit reaction. Rules resume
at knockdown or the end of hitstun. The rules need no agent files, Python
runtime or data tables beyond the game itself.

The decision loop in [neutral.cpp](../port/agent/neutral.cpp) adapts the short
movement plans, spacing decisions and timed defence from AI Girls Battle.
The CPU level controls decision intervals, reactions and willingness to punish.
A separate random stream seeded from `--seed` drives the rules. The existing
combo planner has its own randomness and time budget.

- [exchange.cpp](../port/agent/exchange.cpp) projects the opponent's animation
  boxes and active projectiles. A new threat can interrupt a walk or dash.
  Level 4 sometimes releases horizontal input before contact to arm EFZ's
  recoil guard. The CPU reads its own RG window and holds guard through
  uncancellable RG frames, including while buffering a reversal. EX
  Nanase's crouch RG stays locked for 66 ticks. A second hit on tick
  61 or 64 can catch a released direction before any counter starts.
- When the opponent RGs the CPU's attack, the game permits a recoil
  counter (RC) during that move's recovery. The CPU waits for a visible
  reply within six frames of contact, checking strikes and projectiles
  against the recovering sprite's extended hurtboxes too. It releases
  horizontal input to rearm RG when needed and holds the appropriate
  guard through an active window. On a cancellable ground hit against
  RG, a close strike can also prompt a tested invincible reversal.
  Level 4 tries it 27% of the time with RC available and 97% when RC
  looks unavailable. The game checks the cancel level and the CPU
  supplies the defensive input even if the cancel fails. ExNanase's
  6C and dash 2B IC take priority. If the opponent counters the CPU's
  own RG reply and the CPU gets another RC, it guards through that
  exchange to avoid repeating the same jab.
- After its own RG the CPU can use a tested reversal, jab or keep
  guarding. For a ground jab it checks the first active boxes of 5A and
  2A against the opponent's projected hurtboxes, then picks the faster
  one that reaches before the next strike or shot. Air RG can use j.A.
  This restriction covers the first free frame after RG. Level 4 ExNanase
  can answer Mishio's far 5B and Sayuri's 2B at 66–118 pixels. Once the
  guarded strike has no hits left, she can use 2B if the hurtbox is still
  extended into jab range and no strike or shot is due within nine frames.
  Ordinary pressure, hit confirms and whiff punishes still have access to B.
- Level 4 ExNanase walks up to a downed Mishio. In neutral she saves
  forward runs for distances over 225 pixels or projectile cover. Her
  run takes at least 60 ticks to brake. At Mishio's far 5B distance
  (90 pixels or more) she takes a short step instead of opening with
  an uncovered 2B. If already running, she can interrupt the startup of
  5A or far 5B with dash 2A. See the [Mishio tests](cpu-matrix.md#approaching-mishio).
- On the last two sprites of ground ice, level 4 CPUs hold the guard
  direction for a strike or projectile due within four frames. Ice
  can break on the same tick that Shiori's 2B hits.
- Against Shiori, level 4 ExNanase walks into 2A range when an uncovered
  medium poke would leave her open to far 5B. Within 65 pixels she
  contests Shiori's five-frame close 5B and 2B with 2A and confirms
  into a medium on hit. Whiff punishes and wake-up pressure retain their
  normal move selection. Against ground and air 236 she stops advancing
  during startup and guards when the object appears, covering the nine
  ticks before its first active box and the gaps between hits.
- Against Sayuri, level 4 ExNanase walks through midrange to keep guard
  available. She avoids contesting 2B with an uncovered B or 2B and
  waits out ground and air 236 startup while the star accelerates. All
  level 4 characters stop pressing attacks and can walk closer during
  Sayuri's 214 stance. The last high or low parry flag marks the end of
  the active window. On a miss there are 21 frames of recovery. ExNanase
  uses close 5B within 50 pixels or 2B at 50–99 pixels when time permits.
  An imminent projectile takes priority, and an attack already underway
  can still trigger the parry.
- Inside 50 pixels, level 4 ExNanase checks her close 5B against a
  crouching opponent's hurtboxes at its first active frame. The lower
  attack box ends 38 pixels above the floor. Against crouching Ikumi,
  for example, close 5B misses at 38–49 pixels. She uses 2A when the
  projected boxes miss. Far 5B and air attacks keep their usual rules.
- For wake-up pressure, level 4 ExNanase varies her forward jump. Taking
  off 36–38 frames before wake-up keeps j.C active as the opponent rises.
  Before awakening, she can also jump 48 frames before wake-up from
  36–136 pixels away. She takes this early jump half the time when
  available, and always against awake Nayuki. Both jumps use j.C on
  descent with up to 14 frames left. The early jump lands during wake-up,
  cutting off j.C. Within 65 pixels she presses 2A on landing if the
  opponent will rise within four frames and no immediate threat is visible.
  Both timings can land in front or behind depending on spacing and wall
  position. Hit confirms go to the combo player.
- Against awake Nayuki, level 4 ExNanase watches the first five frames
  after a wake-up within 85 pixels. An attack adds two points to her
  estimate of resistance, an RG adds one, and a block or quiet wake-up
  removes one. The estimate stays between zero and three across combo
  handoffs. At two or more points, or when Nayuki has RF or two bars,
  ExNanase skips the late jump and the landing low. She tries to wait
  just outside throw range and guard the reply. After 623C she waits
  through both swings and follows the descent for a grounded punish.
  She also guards the looping 214C, the projectile from 236236B and
  the overhead finish of 412C. The NayukiB input reader checks
  back, down-back, down for the latter move.
- Air defence uses the predicted contact frame of the strike or projectile.
  [CanGuard](../src/player.cpp) checks `kAttackGuardAir` (0x04). Without
  that bit, an airborne defender needs an RG window of at least 30 ticks.
  Unblockable attacks (0x80) defeat both. The defender also needs a frame
  that allows guard, except for the separate recoil counter check.
  Level 4 avoids uncovered low air dashes into Mishio's 5C and Sayuri's
  2B. Sayuri's active 2B boxes have flags 0x1b. EX Nanase
  cannot guard during the first six frames of her forward air dash.
- Against Ayu, level 4 ExNanase avoids uncovered low air dashes and
  prioritizes air RG against 2B (0x2013) over an air throw. She holds
  back through 623A/B/C, which allow ordinary air guard. On the ground
  she walks into 2A range instead of opening with an uncovered B or 2B.
  Ayu's close B starts in 5 frames inside 70 pixels. Her far B starts
  in 7 and reaches a standing ExNanase at 105 pixels. Before awakening,
  both of ExNanase's Bs start in 6 frames and far B reaches a standing
  Ayu at 89 pixels. She can still punish a whiff with 2B.
- If a blocked far B pushes ExNanase to 112–132 pixels, she can answer
  with 214A to catch Ayu walking back in or pressing B again. The
  animation enables IC even on a miss. She waits for the first hit and
  Ayu's burn reaction before spending IC. With one bar she chases with
  662C into 214214A. With less meter she starts 66B within 94 pixels
  and hands off to the community combo player, which can link 662A.
- Against Ayu, level 4 ExNanase keeps 2C for intercepting dashes. Within
  125 pixels she guards a falling, air recovering or j.A opponent when
  no air throw is available. Ayu can cross over during 2C's 10 frames
  of startup or air RG into j.A during its recovery.
- Ground pokes use measured contact times and ranges against crouching Ayu.
  Close and far B use each character's distance threshold. The opponent's
  last active box and remaining animation guide whiff punishment. Cancels,
  changing trajectories and other hurtboxes can make these estimates miss.
- Ayu, Mayu, Sayuri, Nayuki, Akiko, Kanna and Misuzu use 66 as an airborne
  approach. Mai hops low and Kaori steps. The CPU walks when it needs to
  stay grounded and stop near a rising opponent.
- Level 4 Sayuri checks low approaches with 2B and uses air 236A or
  236B at range. On knockdown she times a forward jump or short 66
  so j.B is active as the opponent rises. When she has IC and enough
  time she can release a low 236A star, cancel into IC and approach
  behind it. A second 66 can cross over before the star arrives if
  there is space past the opponent. The combo player takes over on hit.
- Levels 3 and 4 can jump to air throw a rising 66. They leave time to
  see Ayu, Sayuri and Misuzu take off at midrange. Once airborne, the CPU
  checks where the opponent's push box will be when air 6C becomes active
  two frames later. It can wait up to three frames for the gap to close
  and gives the throw priority over an air normal if it will land in time.
  Level 4 also projects forward and backward air recoveries up to 14 frames
  ahead to decide whether to jump after the opponent.
- Level 4 can walk in after a blocked 2A, then jab or throw once throw
  protection expires. A jump or incoming attack interrupts the walk.
  From farther out it can jump forward into a low air dash and press j.A
  or j.B according to the projected gap. A blocked j.A can lead into j.B.
- ExNanase's j.B hits 68–98 pixels above her feet. In neutral, level 4
  projects the gap 9 frames ahead and uses j.B when the opponent will
  be 32–86 pixels higher and 14–58 pixels away. She prefers j.A at
  similar heights and can use j.C when descending from above. After
  a blocked j.A she only chains j.B against a higher opponent. These
  checks leave the community combo player's routes unchanged.
- With community combos enabled, level 4 ExNanase tries three timings
  from replay 198 when j.A opens an air-to-air combo with a jump left.
  The planner simulates j.B, forward double jump, delayed j.B, j.C,
  landing 5A, near 5B, far 5B and 6C against an opponent attempting
  air recovery. Landing 5A must connect for the route to score. The
  planner can switch to a stronger continuation on subsequent hits.
- On the first free frame after a normal ground block, level 4
  ExNanase replaces 5B or 2B with 2A against any grounded opponent
  within 65 pixels. She keeps the medium if it can connect before
  the opponent recovers. She checks close 5B against the projected
  hurtbox even in a standing recovery pose, such as Nagamori's blocked
  level 2 super. Against Mai and Shiori she also favors 2A in close
  neutral exchanges, including after a sequence of recoil guards.
  She cancels a confirmed 2A from these responses eight
  frames later. Against crouching hitstun she uses 2B inside 50 pixels
  to avoid whiffing close 5B. Otherwise she follows up with 5B.
  The combo player takes over when the medium starts.
  Other 2A starters and recoil guard replies keep their usual behavior.
- Against Mai, level 4 ExNanase walks forward when an uncovered far
  5B would rely on Mai continuing to walk into its 82-pixel reach.
  After Mai's 6C hits, ExNanase can recover just before the familiar
  attacks. On the ground she holds down-back through frame 30 of
  Mai's 623A/B/C until the attack comes into the guard forecast.
- Against sleeping Nayuki with four or more jam levels, level 4
  ExNanase takes a KO first. Otherwise, removing a level is worth
  600 extra points when comparing simulated damage. Four levels
  unlock Nayuki's faster roll. At three or fewer the usual scoring
  applies. The community combo planner tries air recovery on the
  defender's copy. If she is down when the combo ends or the simulation
  reaches its limit, the planner waits up to 72 more frames to verify
  that her gauge decreases on wake-up. It stops scoring at the 41236
  hold because Nayuki can escape the follow-up. The same checks apply
  when replanning later hits.
- [ExNanase](cpu-matrix.md#exnanase-level-4-baseline) uses 6C without IC
  only within nine pixels of maximum reach against a stationary target.
  The limit depends on the opponent's standing or crouching hurtbox.
  At closer ranges she reserves IC for a blocked 6C or dash 2B. Without
  IC she runs closer for dash 2A. A walking opponent projected to enter
  214A's range in 20 frames can draw a shot. Jump startup rules it out.
- When the opponent has at most 55 pixels behind them, level 4 ExNanase
  can link 6C, IC, 6C. The rules retain control through the first standing
  frame after IC and hand the follow-up to the combo controller. In
  midfield the launch carries the opponent out of reach, so the combo
  controller receives the first hit immediately.
- On a fresh grounded 2B hit, level 4 ExNanase chooses 5C or 6C using
  the opponent, hit reaction, distance at contact and her awakening state.
  She hands off when 6C starts. On the closer route she confirms 5C into
  214A, then yields unless she can dash and afford both IC and one bar.
  With those resources she waits for 214A to hit, cancels into IC, runs
  to within 81 pixels (74 awakened) and confirms 662C into 214214A.
  The combo controller takes over as soon as the super starts. Airborne
  2B hits and unmeasured 2B matchups go straight to the controller.
- Against ExNanase, every level 4 rules CPU guesses a grab escape at
  the hold and again on each A, AA or AB follow-up. Each state remembers
  its own branch frequencies, starting with one count each. The CPU
  presses C to escape A or B to escape B, releasing between presses.
  It learns the branch from the next animation or a successful escape.
  A release without a follow-up cannot be escaped this way.
- When level 4 ExNanase lands the A slam, the knockdown hands control
  back to the rules CPU. With one bar she favours AB. With two she can
  follow AA or AB with a second paid branch, favouring AAB and ABA.
  Each stage keeps one choice through its input window. If the opponent
  escapes, she favours the other branch next time at that stage. The
  initial hold and juggles after a B toss stay with the combo controller.
- Kaori's 66 has a 20-pixel hurtbox on animation frames 2–5 (ticks
  12–44). She can slip under high attacks and projectiles, but low hits
  and throws still connect. Levels 3 and 4 check the visible boxes and
  allow time for both forward taps and the four-frame startup. During
  the follow-up window she can stay low through an incoming hit, then
  use 66A up close, 66B for extra reach or 66C at level 4 against a
  grounded opponent farther out.
- Level 4 Akane cancels blocked ground normals into 214 or 412 and
  uses both leaps on wake-up. She can dive with C or delay 4C until
  the defender loses throw protection. After crossing over with 214
  she lets C turn her around. The three 412 hops travel about 53,
  112 and 160 pixels. Their 2C drill hits on either side. After a
  drill, the rules check whether the grounded hurtbox will still be
  in reach when 2A becomes active five frames later. If so, Akane
  picks the opponent up with 2A and hands the hit to the combo player.
  On a jump-in she mixes a descending j.236A/B overhead with an
  empty jump into 2A. B pulls back when she is close or just crossed
  over. With RF available she uses air IC on contact. On hit she
  links 5C on landing before handing off the launch. On block she
  goes low if the opponent is still close and it is safe to attack.
- Level 4 Mai uses both fighters to keep pressure after a block.
  A plain D or 6D can cancel a grounded normal into a recall or summon.
  With the familiar already out, Mai checks its distance to the opponent
  and gives it independent orders, even during her own recovery. She
  times 412D for wake-up, sends 214D across a gap, uses 236D from
  farther away and can catch an attempted RG reply with 22D while
  keeping her own defensive input. At the wall she can cancel into
  236B or 623A/B, then hop back in behind the attack.
  After a blocked close 5B she can continue low, walk in for a throw
  once throw protection expires or jump-cancel into low-altitude
  j.623A. She can also time j.623A for wake-up and save the familiar
  to cover her landing on block. Hits still go to the combo player.
- Level 4 Nagamori prefers corner carry when a combo starts midscreen.
  She simulates air recovery and takes a KO first, then a route that
  leaves the opponent within 60 pixels of the wall behind them without
  an air recovery. Damage breaks ties. She keeps this goal when replanning
  the same combo. A starter already in the corner uses normal scoring.
  She sets a persistent note with 214214A near the wall
  during knockdown or after a blocked 2C. She checks the note's height
  and distance before triggering it with 2C. The note takes 40 frames
  to recharge. She can place up to six consecutive 214A notes.
  Each placement takes 24 frames while successive explosions can be
  just 17 frames apart. If the short note would appear too late, she
  checks whether the next explosion will retrigger the persistent
  note in time to keep the chain going. She can use 662A to close
  the gap under the last explosions and start another string.
  With IC available she times the 6B overhead against the remaining
  blockstun and the next explosion. She uses IC to continue pressure
  on block, walking in and repeating 2A when she needs to wait for
  the note to descend. On a crouching hit she links 236A after IC, leaving the
  follow-up to the combo player if a blast already launched the target.
  Without a persistent note she can cancel a blocked 2C into a moving
  214B and follow with 236A if the opponent stays in range.
- Sleeping Nayuki (`nayuki`, also `nayuki2`) eats jam with 5D when
  she has fewer than nine levels and can finish safely. She gains a level
  on frame 28 and needs 46 frames to regain control. The CPU counts
  the opponent's remaining knockdown and wake-up time, allowing for a
  dash and a poke if they can move sooner. At 250 px or more she can
  also eat after observing a pause or retreat on the ground. An opposing
  object on screen prevents the attempt, even before its hitbox appears.
  At level 4 she can end a combo early with 5C into 41236B when the
  opponent will land before they can air recover. The roll takes about
  70 frames at jam levels 1–3 and 55 frames at levels 4–8. With the
  faster roll she also probes from 115–160 px with 5C and can roll
  back on ordinary ground block or a single grounded hit.
  After a high j.C combo she can roll back on landing instead of
  chasing a recovery. She leaves low relaunches to the combo player
  and avoids rolling into a corner or through a forward tech. She
  checks the gap and remaining time again before pressing 5D.
  After 214214 she can start 5D as soon as she regains control if
  the opponent is still airborne and cannot recover.

  When a follow-up is still in reach she weighs the damage against
  another jam level. She keeps likely finishes, keeps attacking at
  1,200 HP or less, and keeps the combo from seven jam levels up.
  Otherwise she is more willing to break off with a life lead, low
  jam, a long combo or less meter than the opponent. Each full super
  bar and a usable IC count towards the meter comparison. The finish
  estimate uses hit count and available resources. It does not simulate
  the remaining combo. A completed knockdown, an opponent who has
  already teched or a distant j.C or 214214 finish at 190 px or more
  leaves no expected damage to trade. The safety checks still apply.
  She projects jumps and rising dashes to the first active frame of
  2C. Jam shortens its startup from 15 to 11 frames. The swing reaches
  overhead and behind her, so she can catch cross-ups. Awake Nayuki
  (`nayukib`) keeps her own anti-air choice and has no jam gauge.
- Mayu can use 214A near a wall against a walking opponent. On the rebound
  she aims A almost straight down or B diagonally at a grounded target.
  At level 4 she can start 214A in the air and choose C from a high
  rebound at intermediate range. With RF she can also reach the opposite
  wall with 214C when the opponent is cornered. She can finish a wall
  jump that the combo CPU started.
- Reversals can be armed during RG freeze or wake-up. The command stays
  pending through the first free frame, and clears on interruption or
  handoff. Timing and costs come from EFZ's command handlers and the tests in
  [motions.py](../runs/human-ayu/motions.py). For example, Mishio can use
  623A without meter, Ayu's 623C needs RF, and Kano's 236D needs RF and a
  charge gauge below 10000. Minagi falls back to defence and normals.

For diagnostics, the fight log reports rule-controlled frames, RG successes
and attempts at dashes, anti-airs, punishes and reversals. The fight recorder
stores controller inputs, direct command overrides and CPU ownership for playback. The
`neutral` CTest exercises the decisions without a game installation.

## Player combo assist

Enable **OPTIONS → NATIVE → PLAYER COMBO** to let the community combo
planner follow up your hits. The setting defaults to off and is saved as
`player_combos=1` in `options.ini`. For a single session from the repository
root with the [combo files](#the-cpus-combos) in `agents/cpu/`, run

```powershell
.\tools\run.ps1 --data "D:\EFZ" --save "$PWD" --player-combos on
```

The game looks for the character's file in the save folder's `agents/cpu/`
first and then in the game data folder's. If it can't load a file, it shows
a message and leaves you in control. Use `--player-combos off` to override a
saved setting for one run.

* Use VS CPU, ARCADE, PRACTICE or VS HUMAN. To test an agent, pick it with
  F5 or F6 in VS HUMAN and play the other side. The switch applies to every
  local human side. CPU COMBO and CPU RULES are independent.
* **COMBO ASSIST** shows which side has the feature. Land a hit and let
  the assist take over. **AUTO COMBO** appears while it sends inputs. It
  starts on the first frame after contact, using the level 4 planner's
  queued inputs while the library search runs. Blocking won't activate it.
* Hold or release the starter as usual. A fresh direction or attack button
  immediately passes your controls through and cancels the queued inputs.
  The assist stays off for the rest of that hit reaction and can take over
  again on the next opening. The opponent recovering, going down or hitting
  you also returns control.
* Netplay and replay playback never activate the assist. Fight records
  contain the inputs that actually played, so replaying needs no combo file.

## The CPU's combos

The game's own CPU (`CpuInput`) guards, recoil-guards and wakes up well at level 4, but its
combos are short. With **CPU COMBO** on in OPTIONS, the CPU of ARCADE (with score or not)
and VS CPU plays its combos from an agent file of its character, planned on copies of the
fight as an agent's are. This is the training's level-4 CPU with combos
(`evaluate.py --p2-cpu-combos`, the benchmark's `cpu` drill), in the game.

**The files.** One for each character, in the `cpu` folder of an agents folder
(`agents/cpu/` in the save folder or the game's; the first by name of each character is
the one played). The Hub has the 22 of 20 November in its `cpu` folder, and its card
says how to set them up:

```sh
hf download sakuya9t/efz --include "cpu/*" --local-dir agents   # into agents/cpu/
python runs/hub.py download cpu                                  # the same
```

`league_combos.py cpu` gathers them from the league's trained opponents, each the newest
exploiter's model with its character's combo library (`league_combos.py files`), and
`hub.py upload --into cpu` sends them up:

```sh
python runs/human-ayu/league_combos.py cpu --out ~/dev/efz/tmp/cpu-combos
#   kano: kano/exploiter18/combos.efzagent -> .../cpu-combos/kano.efzagent (5.2 MB)
#   ...  (22 characters on 20 November: all but Kanna, Mizuka and Nayuki's other form)
python runs/hub.py upload --into cpu ~/dev/efz/tmp/cpu-combos/*.efzagent \
    --names ~/data/efz-replays/player_names.csv   # (edit runs/hub-card.md's list with it)
```

A character with no file there keeps the CPU's own combos; the log says so at the fight.

**How it plays.** The file's player watches the whole fight, including neutral played
by either the original CPU or CPU RULES. After handoff the file supplies the
controls with `CPlayer::m_cpu` off. Once the opponent is out of the hit
reaction, down, or the round over, the CPU has the side back. The file's player sees what
the CPU pressed in the frames it played, as its own inputs (`Player::Played`).

The CPU queues 8 frames of input after a hit. A longer `route_confirm` takes
precedence, capped at the policy's observation delay. At level 4, the planner
uses spare time between frames. When those inputs run out, the player picks
from completed simulations without waiting for more. If none finished, it
continues with the next unplayed input on the current route or falls back to
the file's chooser or live policy. Levels 1–3 can spend up to another 8 ms
planning. The native game's `--fast` mode and the CPU matrix finish the search
without a real-time deadline.

**Level 4** tries the current continuation first and considers up to 96
library entries for the move that hit. With the replay context files below,
the first six keep the library's victim and damage order. The rest are ranked
across the whole starter pool by spacing, heights, motion, corner, resources,
animation, opponent and remaining damage. With legacy files, different
18-frame input prefixes get priority after the first six. The network plays
last. Ties favor continuing the current route, then the library. If the
network wins, the CPU reuses the exact inputs that scored through the last hit.

To add context to existing `routes:1` CPU files, use the matching archive
with `combos/<character>.npz`, `datasets/<character>/matches.csv` and the
per-side replay observations. The converter checks the library digest, input
sequences and contact frames. It writes new `routes:2` files to a separate
directory and refuses to overwrite existing files.

```sh
python runs/human-ayu/route_context32.py --cpu --base tmp/cpu-combos \
    --archive ~/data/efz-replays --out agents/cpu
```

**Difficulty** comes from OPTIONS or the stage in scored ARCADE
(`m_cpuSkill`). Level 4 takes the highest scoring continuation. Levels 3, 2
and 1 use the file's candidate limit and aim for three quarters, half and a
quarter of the best score respectively. At each new move's hit, these levels
aim for the remaining portion of the original target.

**Records.** A fight's record names the file (`cpu_combos`, and `cpu_combo_share`) and has
a `cpu` line at each tick the side changed hands ([logging.md](logging.md)); replaying the
record hands the side over at the same ticks, so it plays as it was played. A network
match has no CPU, and a record being watched or converted runs none of this.

**The setting** is in `options.ini` in the save folder (`cpu_combos=1`), not in
`key.ini`: that file is the original's, which config.exe and EfzRevival also read and
write. `--cpu-combos on` or `off` sets it for one run. In OPTIONS it is CPU COMBO on the
fourth page, NATIVE (Tab or C turns the pages: the game's own first, then EfzRevival's
two, then the native game's; [native.md](native.md), "OPTIONS").

Before the level 4 search change, on 20 November (Linux, Akane against an idle
Nagamori in VS CPU), with no time limit on the plans (`--fast`), the combos' damage rose with the
level, a mean of 400, 489, 688 and 1,244 HP from level 1 to 4 (the CPU's first hit
included); in real time at level 4, 51 plans in a minute's fight, a route played in 48,
49 of them chosen from the routes played by then, the game waiting 8 ms a plan.

**In the original game.** [mods/CpuCombo](../mods/CpuCombo/README.md) is this for
`efz.exe` 4.02, with EfzRevival 1.02h or without: an EfzModManager mod, a 32-bit DLL that
compiles this code (`port/agent`) against `src/efz.h`'s 32-bit layouts and hooks the
fight's frame, the players' input read and the frame wait. Its level and settings are
in `mods/CpuCombo/CpuCombo.ini`, and it reads the same files (`agents/cpu/` in its own
folder or the game's). The mod writes no fight records.

Building the DLL needs the whole repository (it compiles `port/agent` and `src/efz.h`) and an
x86 target. On Windows with Visual Studio 2022 (or `vs2019-x86` with 2019):

```
cd mods\CpuCombo
cmake --preset vs2022-x86
cmake --build --preset vs2022-x86 --config Release   # build\vs2022-x86\Release\CpuCombo.dll
```

On Linux, cross-compiled with MinGW-w64:

```sh
cd mods/CpuCombo
scripts/build.sh                                     # in the efz-native docker image
# or, with the toolchain installed (apt install cmake ninja-build
# g++-mingw-w64-i686-win32 binutils-mingw-w64-i686):
cmake --preset mingw-x86 && cmake --build --preset mingw-x86
# either way: build/mingw-x86/CpuCombo.dll; scripts/package.sh makes the release zip
```

Its README's "Build from source" has the packaging and installing steps.

## Checking it

- `python/tests/test_agents.py`: an exported EfzPolicy and an exported MlpPolicy give the
  model's log-probabilities; a damaged file is refused, so is one with a module (or a
  module's version, or a format) the library doesn't play, by name, and a format 1 file
  is read; the header says where each part came from; a chooser gives the chooser's
  values and NetPlanner's picks; a pack goes in whole (model, library, join points,
  chooser), each file accounted for, one it can't carry refused unless dropped; and over a
  match against the CPU,
  the exported agent run as the game runs it makes the same decisions as
  `efz_env.agent.Agent`, frame for frame, with a delay, a history, and with and without a
  frame skip.
- `python/tests/test_agents.py`'s `PlansAsRedteam`: at each hit of a match, the game's
  planner (`efz_env_agent_plan`) and `redteam.py`'s, run as `combo_support.py`'s
  `_live_worker` runs it, on the same game with a library of random routes: the same
  routes tried, the same damage from each and from its own play, the same route chosen,
  the same view expected; and the game left byte for byte as it was. `test_same_replans`:
  the same with round 15b's planner (`replan=True`, which this checkout's
  `runs/human-ayu/redteam.py` has once round 15b's code is in it; skipped before), at
  each new move's hit: the same pools, the same routes joined, the extra option and a plan
  made late; run against round 15b's pack's code, it passes.
- Round 15's agent and its library (848 routes), at its hits against the CPU's Mai,
  Nayuki (B) and Misaki: 40 plans of the game's planner beside `redteam.py`'s, as
  `_live_worker` makes them. Every route dealt the same, but 5 KOs before the last round
  (above); the same route chosen in all 36 that could be compared; its own play on the
  copies the same in 36 of 38 (two near-ties of its likeliest action, which the network's
  float differences from PyTorch, 5e-5, tip). A plan took 77 ms at the median in the
  library (whose copies are whole games), the Python planner's 139.
- Round 15b's pack as one file, at each new move's hit of round 15's agent against the
  CPU's Mai: 60 plans of the game's planner beside round 15b's `redteam.py`
  `Planner(replan=True)` (33 at a later move, 15 made 2 frames late, 33 with the rest of a
  route as an option), on its real library (848 combos, 10,110 joined at their join
  points; the pools the same, entry for entry). Every route dealt the same but KOs before
  the last round (above); the same choice in all 52 without one (33 routes, among them
  joined ones, and once the rest of the route); its own play the same in all of them. The
  chooser's pick was NetPlanner's at all 12 first hits. A plan took 100 ms at the median
  in the library (194 at most), the Python planner's 291, on a machine busy with training.
- `tests/headless_test.cpp`: the routes read from an agent file, and the player and planner
  on a game of a few numbers: the inputs chosen at the hit, then the route that deals the
  most; dropped when the game is elsewhere, or when there's no time to plan; the same plan
  worked on in pieces. Replanning: at a new move's hit a route joined there is chosen over
  the rest of the route and its own play, or the rest of the route over a shorter one; a
  first plan late plays the chooser's pick, or its own play if the pick doesn't promise
  the margin. Format 2: a module this game doesn't play refused by name, format 1 read.
- The library's observations are byte for byte what they were before the view moved to
  `port/agent/observe.cpp` (4,000 frames of 8 matches compared).
- Round 15's agent (`agent-league15-s1`), exported, against the CPU for a whole match:
  6,078 decisions, every one the same as `efz_env.agent.Agent`'s (both choosing their
  likeliest action).
- In the game, `--agent-p1` and `--agent-p2` with `--keys` through the title play a match
  of two agents from character select (both pick Ayu) to the results: 7,503 frames of
  fight, 3 ms a frame with both agents deciding.
- The same with round 15's agent and its library (`efz-round15-pack.zip`, 848 routes) at
  the game's speed: 5,817 frames of fight at 64 a second; 25 plans, a route chosen in 6,
  none dropped; a plan took 46-49 ms on average (111 at most) in the time between frames,
  and the game never waited for one.
- Round 15b's file in the game (P1) against round 15's format 1 file (P2), from the title.
  With `--fast`: 67 plans for P1 (55 at a later move's hit), a route chosen in 42; P2's 13
  plans once a combo. At the game's speed, on a machine running training (load 150 on 32
  threads): 62 plans asked for P1, 36 made, 26 late (the chooser's route for 2 of them),
  the game waiting 6 ms a plan (41 at most); P2's 11, none late.
- Two games on one machine (Linux, November 2026), each a network match from the title:

  | Sides | Link | Delay | Frames | Rollback | Sync records |
  |---|---|---|---|---|---|
  | An agent each (`--host --agent`, `--join --agent`) | Loopback | 0 | 15,661 | every frame | all the same |
  | An agent against scripted input | Loopback, 60 ± 20 ms each way from the joiner | 2 | 8,642 | 3,504 rollbacks, 3,505 and 5,749 frames run again | all the same |
  | An agent with routes each (round 15's, 848 routes) | Loopback, 60 ± 20 ms each way from the joiner | 2 | 11,644 | 8,332 rollbacks, 9,298 and 8,336 frames run again | all the same |

  | Round 15b's file each (replanning, the chooser) | Loopback, 60 ± 20 ms each way from the joiner | 2 | 11,650 | 10,183 rollbacks, 10,206 and 20,391 frames run again | all the same |

  With round 15's routes: 39 plans, a route chosen in 11; 6 dropped, all for the game
  elsewhere; the game waited 2.6 ms for a plan at most. With round 15b's, on the busy
  machine: 71 and 60 plans asked, 39 and 34 made; 24 and 18 late (the chooser's route for
  4 each), 8 and 8 for the game elsewhere; the game waited 8.7 ms for a plan at most.

- The compatibility suite (`tools/compat.py check`): 254 of 254 cases as the reference,
  in the game and headless: with no agent chosen, the game is the same.

## Not yet

- **Other modules**: of an `agent.json`'s modules the file takes `routes` and, through
  `--okizeme`, `--pressure` and `--air-throw`, the planned okizeme and pressure and the
  catch; not `oki` (people's okizeme played by a second network), routes chosen by the
  chooser alone (`by: chooser`), or `airplan`'s and `jumpplan`'s options tried against
  answers (measured in evaluations only: docs/training-v2-log.md, "The air").
- **A real EfzRevival 1.02h peer**: the network matches above are this game against
  itself.
- **A controller's button** for F5 and F6: the keyboard only.
