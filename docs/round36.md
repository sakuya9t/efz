# Round 36 · The okizeme that was not being planned

**`round36-okizeme` is staged for a human test.** It is round 32's policy, combo routes and
okizeme library with new settings for the okizeme planner (`okiplan:4`), and it needs a game
built from this tree: the largest part of the change is a fix in the game's route planner. No
policy was trained. [Windows staging bundle](../tmp/round36/ayu-round36-windows-staging.zip) ·
[Agent file](../tmp/round36/round36-okizeme.efzagent)

The tester's point, after round 32: the agent seldom pressures or does okizeme, it is effective
the few times it does, and it fails when it "doesn't land on the correct timing, too early or
too late". Rounds 33 to 35 looked for the answer at the wake-up itself and after a first block.
This round reads the same records for where an okizeme is lost before that, and finds three
places, in this order of size.

## What rounds 33 to 35 established, and what they missed

The three rounds are sound as measurements. Their test suite passes on the tree as they left
it (249 tests), and an independent count with `tactics.wakeup` over the same 29 November
recordings agrees with theirs within the two definitions: 58 knockdowns risen from (theirs 66,
which keeps risings near a round's end), Ayu within 100 pixels at 71% of them (74%), a touch
within four frames at 24% (29%). Their conclusion also stands: a scripted button at the
wake-up, a second attack after a block and a last-layer imitation of people's sequences each
moved a count and none moved results on fresh seeds.

What they did not do:

- **Read the game's own log.** Round 32's write-up notes that the client "settled 855 plans
  using the options evaluated by the deadline" and that 19 of 66 okizeme plans were dropped
  with "the opponent up too soon". The two are one fault (below), and it is in the game, not
  in the policy.
- **Compare volume before timing.** Per knockdown the agent's okizeme against the tester is
  worth about what people's is. What differs is how many it gets and from where.
- **Train at a scale that can answer.** The PPO pilots were 32,768 steps, four rollouts; the
  rounds before trained 20 million. Their null result says nothing about the reward.
- **Judge against a riser that behaves as a person.** Every match panel used the league's
  opponents, which answer an okizeme with a move where people guard
  ([training-v2.md](training-v2.md), "What misleads").

## Where the okizeme goes

`tactics.wakeup` and `tactics.endings` over the tester's two sessions (Ayu the agent) and the
community's 1,908 in-sync Ayu matches; the strongest player is the one with the best record
over 40 matches or more. [Per-source figures](../tmp/round36/diag.json)

| | round 28 file, 28 Nov | round 32 file, 29 Nov | people | the strongest |
|---|---:|---:|---:|---:|
| knockdowns a minute | 1.90 | 1.68 | 3.05 | 4.22 |
| Ayu within 100 pixels as the opponent rises | 66% | 71% | 95% | 97% |
| close knockdowns a minute | 1.26 | 1.19 | 2.89 | 4.08 |
| a touch within 4 frames of the rising | 15% | 24% | 33% | 29% |
| no touch within 96 frames | 50% | 33% | 25% | 23% |
| HP swing a knockdown over 3 seconds | -390 | +179 | +118 | +160 |
| combos a minute | 4.7 | 4.3 | 6.8 | 8.9 |
| bigger combos that end in a knockdown | 45% | 46% | 84% | 87% |

1. **Plans not made.** On a third to half of its knockdowns the agent never touches the riser.
2. **Knockdowns that begin far away.** 53-60% of the agent's knockdowns begin more than 100
   pixels from the opponent (people's 34%), 14-23% more than 240 (people's 3%). From 160 to
   240 pixels people are beside the riser 87% of the time and the agent 56%; from further the
   agent never is. Half of people's Ayu are free within 8 frames of the knockdown's start
   and moving by its 21st (the agent by its 29th to 31st); from 220 pixels or more they jump
   and fly in at once (176 of the library's 206 entries from there). The agent plays 11 frames of its own play and holds a guard for 14 more while the
   planner works.
3. **Entries that touch late.** The okizeme library keeps what touched within 20 frames of
   the rising: 36% of its 8,499 entries touch in the first three frames, 46% after the fifth.
   The planner replays them as recorded. Against the tester's wake-up buttons the agent hit
   first 11-14% of the time and was hit 29-61%.

Fewer knockdowns to begin with (the first and last rows) is the part this round does not
change; see "What did not pay".

## The fault in the game

The game's log has a line a fight for the routes and one for the okizeme. Summed a session:

| session | file | route plans not done when due | okizeme played, of knockdowns | "the opponent up too soon" |
|---|---|---:|---:|---:|
| 20 Nov | rounds 18, 20 | 24% | 55 / 76 (72%) | 5% |
| 21 Nov | rounds 20, 21 | 52% | 35 / 53 (66%) | 26% |
| 22 Nov | rounds 20, 22 | 31% | 22 / 27 (81%) | 11% |
| 23 Nov | rounds 22, 25 | 28% | 55 / 70 (79%) | 9% |
| 28 Nov | rounds 25, 28 | 77% | 55 / 94 (59%) | 26% |
| 29 Nov | rounds 28, 32 | 74% | 35 / 66 (53%) | 29% |

A plan not done when due is chosen from the options played by then, the rest of the route the
agent is on played first (`Planner::Settle`). That choice kept the route whether or not it
still dealt anything. At a combo's last hit it deals nothing, and what a recording goes on to
press kept the agent "on a route": the okizeme is planned only when no route is on, and the
route ended when the combo counter cleared, 54 frames into a knockdown of 73. With 12 to 29
frames left the planner says "the opponent up too soon". A whole plan never had the fault: it
takes a route only if it beats the agent's own play.

Rounds 28 and 32 have wider networks than round 25 (528 and 544 units for 512, and round 28 a
433-wide input for 369), and a route plan takes the tester's machine 120 ms where it took 101.
The 11 frames a plan has are about that long, so most plans tipped over.

The rule now: a plan chosen from part of its options takes a route only if it still deals
something from there (or more than its own play, where that was played), and cuts it one frame
after its last hit on the copy. `evaluate.py --p1-plan-budget` gives the routes' plans the
tester's machine's time; round 32's file against Kano's `exploiter18` with its combos, 16
matches an arm:

| the routes' work limited to | game | route plans not done | okizeme played, of knockdowns | "up too soon" |
|---|---|---:|---:|---:|
| no limit | before | 0% | 96% | 3% |
| 7,700 frames (own play 27) | before | 37% | 91% | 4% |
| 5,000 | before | 87% | 49% | 47% |
| 5,000 | fixed | 88% | 96% | 3% |
| 3,500 | before | 80% | 51% | 44% |
| 3,500 | the first half of the rule alone | 81% | 80% | 15% |
| 3,500 | fixed | 84% | 96% | 0% |

`tests.test_agents.PlansAsRedteam.test_a_settled_plan_lets_go_of_a_route_that_deals_nothing`
fails on the game before and passes on this one.

## The planner's settings (`okiplan:4`)

All are off unless a file sets them; a game older than the module refuses the file.
[What each does](agents.md#its-okizeme-planned-from-peoples)

| setting | in the file | what it does |
|---|---|---|
| `oki_meaty` | 2 | Each library option is first played once against a guarding riser. If its first touch comes more than two frames after the riser's first free one, the entry is taken from that many steps further in, where its player still stood as the agent stands. |
| `oki_ready` | 1 | A knockdown that comes 11 frames or more after the agent's own hit is one it saw coming (the tester's begin 39 frames after the last hit, 17 at the least in twenty): no 11 frames of its own play before the plan. |
| `oki_lead` | 1 | The 14 frames the planner works in are the inputs of the library's entry whose player was nearest to where the agent is, that long before the rising, instead of a guard. |
| `oki_walk` | 70 | Where no entry is near, a walk in from further than 70 pixels. |
| `oki_touch` | 150 | An option that met the riser's guard and left nobody hit is worth 150 HP more against that answer: the turn kept. |
| (with any of them) | | An okizeme plan not done when due is drawn from the options already played against every answer, the library's first, instead of being dropped. |

## Against the tester's recorded risings

The 32 fights of 28 and 29 November are played again from their records. At each of 148
knockdowns the game is taken back 60 frames; the game's own player (routes, okizeme planner,
guard) sees those frames with the recorded inputs played for it, then plays Ayu itself from
the knockdown's first frame, while the tester's recorded inputs go on, to 64 frames past the
rising; three draws a knockdown. A touch is a hit, a throw or a guard begun; the swing is HP
dealt less HP lost by 64 frames after the rising.
[Script](../runs/human-ayu/oki_tape36.py) · [Results](../tmp/round36/play-e-free.jsonl)

| | recorded | staged game and file, routes' work 3,500 | fixed game, round 32's file | `round36-okizeme` | the same, routes' and okizeme's work 3,500 |
|---|---:|---:|---:|---:|---:|
| a planned okizeme played | | 83% | 81% | 82% | 100% |
| touch within 2 frames | 18% | 17% | 16% | 44% | 45% |
| touch within 16 frames | 41% | 48% | 47% | 61% | 64% |
| Ayu hits first by rise + 40 | 17% | 29% | 29% | 36% | 41% |
| Ayu is hit first | 18% | 16% | 15% | 14% | 13% |
| HP swing a knockdown | +6 | +129 | +127 | +193 | +224 |

With the work limited the new file plays a plan at every knockdown: the plan not done is drawn
from the library's options, which are played first, and the agent's own play, the last and
the dearest to play on copies, is not among them.

`round36-okizeme` against the staged game and file, each knockdown paired, 95% intervals from
resampling whole fights, both with the work limited to 3,500: a touch within two frames +28.6
points (+22.9 to +33.8), within 16 frames +16.0 (+10.0 to +21.4), Ayu hitting first +12.4
(+4.7 to +19.8), being hit first -2.9 (-6.3 to +0.6), the swing +96 HP a knockdown (+14 to
+173).

By where the knockdown began (no limit on the work):

| pixels from the opponent | knockdowns | recorded: touch within 16 frames | fixed game, round 32's file | `round36-okizeme` | its distance as the opponent rises (recorded) |
|---|---:|---:|---:|---:|---:|
| up to 100 | 62 | 60% | 60% | 67% | 24 (24) |
| 100 to 160 | 32 | 50% | 48% | 62% | 26 (36) |
| 160 to 240 | 25 | 28% | 48% | 67% | 33 (88) |
| over 240 | 29 | 0% | 18% | 43% | 79 (255) |

What these numbers can and cannot say:

- The drill replays inputs; the tester does not react to what is new. A guard held low in the
  record is opened by an overhead that the tester would have stood up for, so "hits first" is
  generous where the recorded riser guards. The touch's timing and the distance covered do not
  depend on the riser.
- The drill's "staged" column does not reproduce the fault above (a player warmed up over 60
  frames is seldom on a route), so it understates the staged build's loss. The recorded column
  is what happened.
- The limit on the okizeme's own plans is harsher than the tester's machine was: there every
  okizeme plan of the old files was done in time, where at 3,500 none of round 32's is (and
  the file then plays no planned okizeme at all, which is why that column is not shown for
  it). What the last column shows is that the new file loses nothing when its plans are cut
  short.
- Against the 23 risings on which the tester pressed a move the agent is still hit first 39%
  of the time (35% with round 32's file; it hits first 29% for 20%). Most are reversals; the
  planner baits by what it has counted of the opponent, and a drill that starts each knockdown
  afresh has counted nothing.

Each setting's part, with the fixed game and no limit on the work, `oki_meaty` at 1
([results](../tmp/round36/play-a.jsonl)): `oki_meaty` alone takes a touch within two frames
from 16% to 30%; `oki_ready` to 38%; `oki_lead` and `oki_walk` to 41%, and a touch within 16
frames from 52% to 60%, nearly all of it on knockdowns begun more than 100 pixels away;
`oki_touch` changes nothing measurable (42%).

**How many frames after the rising.** A riser cannot be hit on its first two free frames, so
an option timed to touch a guard on the first can be over before a button is hittable.
Against Kano's and Sayuri's `exploiter18` made to press their fastest normal on every rising
(`wbutton=1`, 12 matches each, 71-88 such risings an arm):

| `oki_meaty` | Ayu hits first | Ayu is hit first | HP swing a knockdown |
|---|---:|---:|---:|
| off (round 32's file) | 49% | 39% | -191 |
| 1 | 69% | 23% | +269 |
| 2 | 77% | 13% | +641 |
| 3 | 81% | 14% | +474 |
| 4 | 55% | 40% | -49 |

The file has 2. On the tape 1 and 2 touch equally often.

## Against risers as people are

A new scripted habit set makes an opponent wake up as people do
(`advantages.py`'s `wbutton`, `wjump`, `sight`, `fuzzy`, with `wake`, `blind` and `patient`):
a reversal on 11% of its risings, a button on 18%, a jump on 6.5%, otherwise a guard by what it
saw 14 frames before, 45% of those guards holding an empty jump's low; and it recovers in the
air out of combos. Against it round 32's file gets 1.5 knockdowns a minute with 38% of its
bigger combos ending in one, as against the tester. It is `bench.py`'s drill `risers`.

Eight opponents (`exploiter18` with their characters' combos, seeing 11 frames late), 24
matches each, the same seeds for both files, the fixed game; ± is a jackknife standard error,
and the last column the difference in errors (3 or more is real, 2 to 3 likely).
[Results](../tmp/round36/riser)

| | round 32's file | `round36-okizeme` | in errors |
|---|---:|---:|---:|
| wins | 94.8 ±1.7% | 94.3 ±1.5% | -0.2 |
| own HP lost | 45.3 ±2.0% | 42.9 ±1.7% | -0.9 |
| HP ahead a minute | 5,632 ±372 | 6,125 ±296 | +1.0 |
| its okizeme, HP a minute net | 541 ±114 | 972 ±129 | +2.5 |
| knockdowns a minute | 1.5 ±0.1 | 1.4 ±0.1 | -0.6 |
| a move out as the opponent rises | 48.4 ±2.1% | 75.2 ±1.8% | +9.6 |
| it hits first after a knockdown | 35.2 ±2.2% | 44.8 ±2.4% | +3.0 |
| it is hit first | 13.3 ±1.5% | 10.6 ±1.3% | -1.3 |

By what the riser did, hit first / hit back: a guard 32% / 3% to 38% / 4% (379 and 363
risings); a button 49% / 31% to 68% / 22% (70 and 82); a reversal 25% / 53% to 28% / 56% (59
and 36); a jump 39% / 24% to 45% / 18% (38 and 11). Wins do not move: against these opponents
the agent already wins 19 matches in 20 by its jumps, which they do not answer.

The habit set is the planner's own model of a riser with one addition (the low held), so this
measures that the plans are carried out in whole matches, not that people answer as the model
does.

## What did not pay

- **A knockdown valued at a combo's end** (`route_ending`), again: at 200 HP the bigger
  combos end in a knockdown 57% of the time for 38%, knockdowns go from 1.53 to 1.95 a minute
  and a combo loses 79 HP of 2,245; at 400 HP, 69%, 2.49 a minute and about 200 HP a combo.
  That is 400 HP or more of combo damage for each knockdown gained, more than an okizeme
  returns. The agent's bigger combos are air combos whose last hit leaves the victim to
  recover; people's deal half as much and end on the ground.
- **The library cut to its early entries** (first touch within 4, or 2, frames): no better on
  the tape than the whole library, and fewer options where the agent stands far. Timing an
  entry on a copy does the same without losing any.
- **A guarded touch's worth**: no measurable change. It stays in the file at 150 HP as the
  planner's reason to prefer a guarded meaty to a wait where both are worth nothing.

## Checks

- The Python suite: 251 tests with the two new ones, against the fixed library.
- The compatibility suite (`tools/compat.py check`): 254 of 254 cases agree with the
  reference in the game and in the headless runner. The simulation is untouched.
- The native Linux client played a full match with the file in fast mode (5 knockdowns, 5
  plans, none dropped) and on its normal clock on a loaded machine, where 59 of 90 route
  plans were not done when due: 5 knockdowns, 5 plans, each drawn from the options played by
  then, none dropped, and the game waited for none.
- The staged round 32 file plays in the fixed game as before, with the route fix; the new file
  is refused by a game without `okiplan:4`, which says so.

## Next

1. A human session with the bundle. Read the log's okizeme line first: plans made, how many
   were drawn from part of their options, none "up too soon".
2. The riser that reverses. Against the tester's wake-up moves the agent is hit first as
   often as before. The counts that feed the planner's bait are kept through a set; whether
   they move fast enough is a question for a session, not for this drill.
3. More knockdowns without paying for them in combo damage: routes that end on the ground at
   equal damage, or what the agent does after an air recovery (it catches 37-40% of them with
   an air throw and is hit back after 9-23%).
4. What follows the touch. A guarded meaty begins a string; the pressure after it is the
   policy's, and the planner for it (`pressplan`) was a leak.
5. The two larger leaks in the same records are untouched: 650-740 HP a minute lost where the
   agent came by air (11 jumps a minute at the tester, 60-70 HP lost each), and 525-610 on its
   own rising.

## Reproducing

From the worktree, with the headless library and the native client built from this tree,
`DATA` the EFZ install, `ARCHIVE` the community's `datasets/ayu`, and the tester's two session
folders extracted with their `recordings/` (`from_record.py`).

```sh
export PYTHONPATH=python:runs/human-ayu OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
T=tmp/round36
R=runs/human-ayu
# the agent beside people, knockdown by knockdown
python $R/oki_diag36.py rec:tmp/tester1128/recordings rec:tmp/tester1129/recordings "$ARCHIVE"
python $R/oki_setup36.py rec:tmp/tester1128/recordings rec:tmp/tester1129/recordings "$ARCHIVE"
# the file: round 32's with the planner's settings
python $R/agent_keys36.py tmp/round32/round32-recovery-context.efzagent $T/round36-okizeme.efzagent \
    oki_meaty=2 oki_ready=1 oki_lead=1 oki_walk=70 oki_touch=150 version=round36-okizeme \
    modules=policy:1,routes:2,okiplan:4,airthrow:1,rise:1,risk:1
# the routes' work limited, before and after the fix (EFZ_ENV_LIBRARY picks the library)
python runs/human-ayu/evaluate.py --p1 tmp/round32/round32-recovery-context.efzagent --p1-native \
    --p2 runs/human-ayu/kano/exploiter18/combos.efzagent --p2-delay 11 --chars ayu kano \
    --matches 16 --seed 7 --folds 8 --data "$DATA" --p1-plan-budget 3500,27 --json OUT.json
# the tester's recorded knockdowns
python $R/oki_tape36.py --session tmp/tester1129/20261129-205704-89b3 --recordings tmp/tester1129/recordings \
    --session tmp/tester1128/20261128-173830-bfdc --recordings tmp/tester1128/recordings \
    --file old=tmp/round32/round32-recovery-context.efzagent --file new=$T/round36-okizeme.efzagent \
    --draws 3 --out $T/play.jsonl [--budget 3500,27]
python $R/oki_tape_report36.py $T/play.jsonl
# risers as people are
python runs/human-ayu/bench.py jobs $T/round36-okizeme.efzagent --tag r36 --drills risers --p2-delay 11
```
