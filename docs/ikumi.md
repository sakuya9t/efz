# The Ikumi agent

**An Ikumi that plays in the game exists; it is not yet strong.** Her file is people's Ikumi
(an imitation model at an 11-frame reaction time) after three league rounds, with her combo
routes, her okizeme, the game's reactions and a way in against Kano. Against six of the
league's opponents with their combos it wins two matches in three (94 of 144 on two sets
of seeds; 75 before the way in, all 19 of the difference against Kano) and takes 84% of
their HP a round; the imitation model in the same file wins one in nine. The first round
brought it from 8 of 72 to 29. The second, with her routes played during training, ran six
chunks at reduced size and did not move that (its last chunk on two sets of seeds: 65 of
144, for 62 of 144 where it started). The third, the full league for 20M steps, ends ten
wins in 144 above its start, which is the edge of what seeds alone do. Against the
league's Kano her trained play has won one match of the 156 in the table's rows above the
last: training taught her to stand in guard there (Where her HP goes, below), and neither
a longer discount, a decided cut, an opponent that walks in and throws nor training
matches begun in front of Kano has changed it. A module of her file does (`approach:1`,
Her way in, in her file): walking in with a crouching guard held whenever Kano is seen
starting her spell, then a low hit, all read from her own 11-frame-late view, wins 19 of
the panel's 24 matches against Kano and 32 of 48 on other seeds, where the file without
it wins 0 and 1. It is an answer to that one opponent, written by hand, not something
she learned. Nothing here has been played by a person yet.

| her file (policy + routes + okizeme + reactions), 12 matches a pairing | wins | opponent's HP taken a round | own HP lost a round |
|---|---:|---:|---:|
| people's Ikumi (`bc-d11`) | 8 of 72 | 51% | 93% |
| league round 1, mean of chunks 1-4 | 17 of 72 | 61% | 87% |
| league round 1, mean of chunks 5-6 | 24 of 72 | 67% | 77% |
| league round 1, chunk 6 | 29 of 72 | 69% | 78% |
| league round 2, chunk 1 | 26 of 72 | 67% | 79% |
| league round 2, chunk 2 | 23 of 72 | 68% | 82% |
| league round 2, chunk 3 | 28 of 72 | 69% | 79% |
| league round 2, chunk 4 | 30 of 72 | 70% | 80% |
| league round 2, chunk 5 | 27 of 72 | 68% | 77% |
| league round 2, chunk 6 | 37 of 72 | 74% | 72% |
| league round 3 (full size), chunk 1 | 29 of 72 | 67% | 75% |
| league round 3 (full size), chunk 2 | 30 of 72 | 71% | 77% |
| league round 3 (full size), chunk 3 | 38 of 72 | 73% | 70% |
| ... with her way in against Kano (`ikumi-round3-way`) | 48 of 72 | 83% | 66% |

The six opponents are the league's Kano, Sayuri, Mizuka (b), Nayuki (b), Ikumi and Mishio
(`exploiter18` with their characters' combos, at an 11-frame delay, no scripted habits, normal
damage), the same seeds for every row, so the rows are paired match by match and not
independent draws. Seventy-two matches a row: the same file on a second set of seeds
moved by four wins (round 1's chunk 6: 29, then 33), by nine (round 2's chunk 6: 37,
then 28), by one (round 3's chunk 3: 38, then 37) and by two (the last row: 48, then 46), so a difference under ten wins between two rows says nothing; the HP columns
move by three to eight points the same way. Every row is the whole file; the modules' own share is
measured apart (Her file, below).

## Beside the Ayu agent

**She is about where Ayu was at rounds 18 to 20.** Her file (`ikumi-round3-way`) against
Ayu's files of four rounds, 12 matches each, and those files on her panel (the same six
opponents and seeds; `tmp/ikumi/ayu-row.sh`):

| Ayu's file | Ikumi against it: won / lost | that Ayu on the six-opponent panel | HP taken / lost a round |
|---|---:|---:|---:|
| round 18 (`18k4`, a 14-frame view) | 6 / 6 | 21 of 72 | 67% / 85% |
| round 20 | 1 / 11 | 39 of 72 | 77% / 79% |
| round 22 (`22d`) | 2 / 10 | 57 of 72 | 88% / 61% |
| round 37 | 0 / 12 | 64 of 72 | 93% / 45% |
| Ikumi herself | | 48 of 72 (38 without her way in against Kano) | 83% / 66% |

Played against each other she is level with round 18 and loses to every file from round
20 on. On the panel she stands between rounds 20 and 22, but ten of her 48 wins are the
hand-written answer to Kano, and the panel's opponents are exploiters of Ayu's round 18
model: they were trained against that Ayu (its 21 of 72 is theirs) and have never met
her. Twelve matches a row.

## What she needed first: her gauge in the view

Ikumi's specials are their stronger versions at 3 and at 6 stocks, and at 8 she starts a
powered mode on a 1,260-frame timer. The HUD shows both; the agents' view had neither. The
view is now 172 numbers: the 168 before, unchanged, then each player's own gauge and mode
(`self_char_gauge`, `self_char_mode`, `opp_char_gauge`, `opp_char_mode`; Ikumi: (stocks +
charge/100)/8 and timer/1260, zero for the other characters). A file made on it says so
(`view=172`, module `policy:2`); a file without the key is on the 168 and plays as before
(round 37's Ayu: an identical 24-match drill on the new build). The level of her stored
21436 super is not on the HUD and was left out on purpose.

## People's Ikumi

`~/data/efz-replays/datasets/ikumi`, extracted again with the new view: 4,535 sides (4,434 in
sync), 43.4M steps. 82% of the matches reach 3 stocks, 48% reach 6, 14% the powered mode.
People jump 13 times a minute with her, get an okizeme 3.1 times a minute (with an object out
in 73%) and their combos take 1,099 HP (`ikumi/people.json`).

The imitation model `runs/human-ayu/ikumi/agent/bc-d11.zip` (`bc.py --char ikumi --delay 11
--history 16`, four epochs on the CPU): held-out nll 0.3151, the action right 91.6% of the
steps, the direction 93.8% (held out by replay: new matches of familiar players). It is the
league's start and its prior.

Her libraries, from the same replays (`league_combos.py libraries`): 892 combo routes of
42,058 combos, and 19,466 okizeme of 35,532 knockdowns, in
`~/data/efz-replays/ikumi-agent/{combos,oki}/ikumi.npz`.

## Her file

`runs/human-ayu/ikumi_file.py MODEL.zip OUT.efzagent` builds it:
`policy:2,routes:1,okiplan:4,airthrow:1,rise:1,react:1,approach:1`.

- Routes: 24 tried on copies of the game at a hit, re-planned, as Ayu's.
- Okizeme: `okiplan:4` on her own library with round 36's timing (`meaty`, `ready`, `lead`,
  `walk`, `touch`). With the whole view (below) every knockdown is planned: 92 of 92 against
  the league's Ikumi, 86 played.
- The air throw of a recovery, the rising guarded by sight, round 37's reactions.
- Her way in against Kano (`approach:1`; Her way in, in her file). Against every other
  character the file plays as it does without it. A game built before the module does
  not load the file.
- Not in it: the instant confirm the league's opponents have (`route_confirm`: not within a
  person's limits), the risk accounts and the route contexts (fitted to Ayu), and an answer
  to a recoil guard on her rising: she has no reversal without meter.

What the parts are worth, the same checkpoint (round 1's chunk 6) and the same seeds on the
six opponents:

| chunk 6 as | wins | opponent's HP taken a round | own HP lost a round | HP a combo |
|---|---:|---:|---:|---:|
| the policy alone | 6 of 72 | 52% | 90% | 790 |
| with her routes | 17 of 72 | 63% | 85% | 1,260 |
| with the other modules, no routes | 3 of 72 | 51% | 91% | 730 |
| the whole file | 29 of 72 | 69% | 78% | 1,150 |

Her routes are the first half of what the file adds (her combos go from about 790 to 1,260
HP). The okizeme and the reactions are the second half, and only on top of the routes:
without them they add nothing (3 of 72). It is not that the okizeme goes unplayed without
routes (it is played as often, 126 and 135 times against Sayuri and Mishio for 126 and
117); what it opens is then worth a policy's combo, 730 HP. The policy alone loses to these opponents nearly
always, which is also what the evaluation inside training shows (below). Against Kano
nothing helps yet: 0 of 12 in all four rows (16-36% of Kano's HP), with a quarter of the
combos a minute she gets against the others (Where her HP goes, below).

## A fault found by counting her plans

Her first file planned 5 of 19 okizeme; the rest were dropped as "the game is elsewhere".
Every planner in the game compares the view it planned from with the view the player is
given, all 172 numbers. `native_agent.py`, which hands the game's player its view in
evaluations and in training's file-played opponents, still cut it to the first 168 and the
library filled the rest with zeros. With an Ikumi in the match the gauge then read empty to
the player and full on the copies, and plans were dropped once she had any charge: her own,
and those of any file that played against her (an opponent's routes: 178 dropped, 0 after).

Fixed (`VIEW = _native.OBS_DIM`, test `NativeAsOpponent.test_the_whole_view_reaches_the_player`).
Two consequences: the first numbers of people's Ikumi were measured half blind and are
replaced by the table above; and the first four chunks of league round 1 trained against
opponents that lost most of their combos.

A second one of the same family, found by the copilot's review: where a scripted habit (an
anti-air, a reversal) writes its input over a file-played opponent's own, the opponent's
input history kept the input it had chosen, not the one sent. Fixed for round 2 (the player
is told, `NativeAgent.played`; test
`NativeAsOpponent.test_an_input_written_over_its_own_is_the_one_it_remembers`). Its effect on
earlier rounds is not measured.

## League round 1

The recipe is Ayu's league turned around: round 27's 90 opponents (every character's
exploiters as agent files with their combos, played by the game's code) and Ayu's round 37
file, round 27's habits, the sparring profile with an anti-air on six chances in ten in two
thirds of the matches with habits, people's Ikumi as the prior at 0.05, 2M-step chunks,
PFSP by the evaluation's wins. No modules for the learner. Run
`runs/human-ayu/ikumi/agent/league1-s1` (its `config.json` has every option).

The evaluation inside training plays the mean of the chunks so far, the policy alone (no
routes, no module), two matches against each of the 91 as agent files, without habits and
at normal damage:

| steps | opponents | wins | their HP taken | own HP lost | rounds won a match |
|---:|---|---:|---:|---:|---:|
| 0 | combos mostly dropped | 0.5% | 42% | 98% | 0.09 |
| 2M | | 8.8% | 59% | 92% | 0.43 |
| 4M | | 12.6% | 64% | 90% | 0.55 |
| 6M | | 13.2% | 67% | 86% | 0.67 |
| 8M | | 25.3% | 68% | 83% | 0.80 |
| 10M | at full strength | 2.7% | 48% | 97% | 0.16 |
| 12M | | 2.7% | 48% | 96% | 0.25 |

The 25% was against opponents without most of their combos. Between 8M and 10M two things
change at once, the opponents (whole from there on) and the mean (a fifth chunk in it), and
the same checkpoint was not played against both, so the fall to 3% is not all the
opponents'. These numbers are also far below the table at the top, which is the whole file:
the policy alone against the league's files wins almost nothing, with or without the round.

The round was stopped after chunk 6: four chunks in the weak regime, two in the right one.
As her file on the six opponents chunk 6 wins 29 of 72 where the mean of chunks 1-4 wins 17
(against Sayuri 10 of 12 for 3 of 12); the mean of chunks 5 and 6 wins 24. Kano stays at 0
of 12 in every row.

## League round 2 (six chunks, reduced)

`league2r-s1`, from round 1's chunk 6, 2e7 steps, with one change of design: the learner
plays with her routes during training and in its evaluations (`--module
routes:library=...`, 24 tried and re-planned as in her file; the routes' steps are kept out
of the loss), so the policy learns the game her file plays. Ayu's round 15 found no gain
from this (80-81% with, 81% without);
Ikumi starts much lower, so it is measured again. The opponents' input histories are right
in this round (above).

It is a reduced run, because the machine is shared with video renders that take most of its
memory at night: 48 matches at a time instead of 128, 2,048 steps a rollout, and 36 of the
91 opponents, each character's first and last. Of the six opponents of the table at the top
two are among the 36 (Mizuka (b), Nayuki (b)) and four are not, so the table also says
whether what it learns carries to files it did not train against. The full league at 128
matches is the same command without `SMALL`, `SUBSET` and `ENVS`.

Measured on its first chunk: 3.8 GB at most, 465 steps a second (round 1's full chunks:
950-980 at 128 matches), so a chunk is 74 minutes and its evaluation 20. Her routes were
planned 11,775 times in the chunk, a route chosen over the policy's own play in 55% (934 HP
for 445), and they drove 10% of the steps.

Its evaluation inside training plays the mean of its chunks with her routes, one match
against each of its 36 opponents, without habits and at normal damage:

| steps of round 2 | wins | their HP taken | own HP lost | rounds won a match |
|---:|---:|---:|---:|---:|
| 0 (round 1's chunk 6) | 39% | 69% | 80% | 0.97 |
| 2.1M | 44% | 76% | 79% | 1.14 |
| 4.1M | 33% | 69% | 87% | 0.89 |
| 6.2M | 36% | 73% | 84% | 1.08 |
| 8.3M | 56% | 76% | 80% | 1.25 |
| 10.3M | 39% | 71% | 84% | 1.03 |
| 12.4M | 39% | 73% | 82% | 1.00 |

One match an opponent, 36 matches a row, so these move by ten points on nothing. Its
chunks are on the table at the top, the same six opponents and seed: 26, 23, 28, 30, 27
and 37 of 72 for the 29 it started from. The return in its own training matches (habits
on, raised damage) rises all along, -1.50, -1.37, -1.20, -1.06, -1.15, -0.92 a match. That
shows nowhere in her file's results. The sixth row stands apart from the rest (37 of 72,
74% taken, 72% lost), and a second set of seeds takes it back: there chunk 6 is 28 of 72
(66%, 77%) and the file it started from 33 of 72 (69%, 77%). Over both sets it is 65 of
144 for 62, on the pair it trains against (Mizuka (b), Nayuki (b)) 20 of 48 for 17, on the
other four 45 of 96 for 45. So six chunks of playing her routes during training, on 36
opponents, have not made the file stronger. The round was stopped at chunk 6 to give its
memory to the discount test (below); it continues from that chunk by the same command.

## Where her HP goes

HP a minute won less lost, by what was going on, the mean of the six opponents (the whole
file; `net_ledger` in the evaluations' json):

| | her okizeme | its okizeme | her pressure | its pressure | she came by air | it came by air | on the ground | her raw specials |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| people's Ikumi | +680 | -340 | -960 | -1,640 | -680 | -30 | -1,350 | -10 |
| round 1, chunk 6 | +730 | +40 | +30 | -880 | -320 | +360 | -360 | -30 |
| round 2, chunk 3 | +780 | +70 | -120 | -750 | -380 | +370 | -430 | -10 |

Round 1 is in the columns it changed: her own pressure stopped losing, the ground and the
opponent's jumps turned. Her okizeme is the planner's and is the same in every row. What is
left is the opponent's pressure, her own jumps and the ground. Her raw specials cost
nothing, so an account of them (Ayu's `risk:1`) has nothing to remove.

Most of "its pressure" is two opponents, Kano (-2,600) and Mizuka (b) (-1,400 to -1,800).
That column is every HP lost from a guard or within 45 steps of one, at any range: against
Kano at least 44% of it is chip from where Kano stands, not a string up close. Kano is the
clear case, and it is not her jumps:

| against the league's Kano | presses a second | free time waiting | in a move | combos a minute | HP lost a minute | of it chip | a match, steps |
|---|---:|---:|---:|---:|---:|---:|---:|
| people's Ikumi | 0.98 | 53% | 31% | 2.9 | 12,570 | 10% | 6,050 |
| round 1, mean of chunks 1-4 | 0.69 | 63% | 17% | 1.8 | 8,960 | 22% | 8,820 |
| round 1, chunk 6 | 0.38 | 73% | 11% | 1.4 | 5,230 | 52% | 15,490 |
| round 2, chunk 3 | 0.25 | 80% | 8% | 0.8 | 4,440 | 62% | 17,270 |

The imitation model attacks this Kano and is hit in every way there is (free on the ground,
opened after a guard, in a move, in the air, dashing). The league taught her to stop: she
waits, guards 23 to 29 times a minute (single contacts, with its objects out) and is worn
down by chip, in a match three times as long. This Kano is then left alone: it spends half
its free time charging and has an object out in 85% of it (people's Kano: 6% and 33%;
people's Ikumi against people's Kano guards as often, 24 times a minute, and gets 4.9
combos a minute to her 0.8).

Where that ends is what explains it. A guarded hit takes HP down to its last point and no
further (in one match she stood at 1 HP of 9,999 through a round that lasted the whole five
minutes), the game has no round clock, and this Kano has nothing that opens a guard from
where it stands. So once she is at 1 HP the round does not end, and the match runs into the
five-minute cut: 65 of her 228 matches against this Kano over all the rows measured, 48 of
them with her at her last HP when it came (the other five opponents have one such match
between them). How long
she had stood there is measured in that one match only; the others are where they ended.

**In training the match ends even earlier than the cut, at the end of a chunk.**
`finetune.py` builds its environments anew for every chunk (new opponents by PFSP, new
copies of herself), and a match in play then is dropped, its last step valued as any
rollout's end. At full size a chunk of 2M steps is 16,384 of her decisions for each of the
128 matches' places. The five-minute cut is 19,200 game frames, which on the panel were
18,090 to 19,200 decisions (all 217 cut matches of its rows; frames in which nobody acts
pass inside a decision), so in rounds 1 and 3 hardly a match can have been cut by the
clock, and none longer than 16,384 decisions could end at all; those rounds kept no count
(the trainer now prints one for each chunk: matches ended, cut, and dropped with their
steps, by opponent). By the lengths of her matches on the panel (mean 8,500 steps for the
imitation model, 13,200 to 13,700 for chunk 6 of rounds 1 and 2), about 29% of round 1's
first steps were in matches that never ended and about half of them by its chunk 6. The
reduced runs (24 matches, chunks of 1M: 43,008 steps a place) drop about 17% and do reach
the cut.

What a dropped match takes away is its result, a win as much as a loss: its steps are
trained on all the same. Of the panel's matches longer than 16,384 decisions, in all its
rows, 48 were won, 90 lost and 217 cut; against Kano none won, 43 lost and 85 cut; against
the other five 48 won, 47 lost and 132 cut. Those are the matches no chunk of 2M could
end; a shorter match is dropped as well when it begins late in its place's chunk, a win
among them (in round 2's chunk 6 against Kano a loss of 10,444 decisions and then the win
of 12,120 leave that win 5,940). So none of the long matches against Kano was a win, but
what the chunks' ends removed there was not losses only, and against the others as many
wins as losses: that it paid for longer matches is not shown for either. What it does is
leave the late part of a long match without any result to learn from.

To training a cut match is not a lost one. The reward is HP taken less HP lost, and 1 for
the match; at a cut the match is not paid, and the value of the step after it stands in for
the rest. At her last HP guarding can lose nothing more, and an attack risks the round and
the match: by that reward standing there is the best she can do, and what came before it
(lose the HP slowly, to chip) is the way there. So the 0 of 12 is made by the cut and by an
opponent that cannot open a guard, as much as by her: a person throws a player who only
guards, and plays without a five-minute limit. What a person would meet of it is that she
does not get in on a Kano with objects out, and gives up trying.

## The discount, and a cut that is decided

**The discount alone changes nothing.** A trainer from round 2's chunk 6 with the discount
a step at 0.9997 for 0.999 (`out-g9997-s1`, `finetune.py --gamma`; a loss a minute later
then weighs 32% of the same now and not 2%), 24 matches against 20 opponents: eight of the
league's Kano and two Mizuka (b), the files she stands in guard against, and the last file
of ten other characters (`SUBSET=out` in `tmp/ikumi/league.sh`, started by
`tmp/ikumi/arms.sh GAMMA`); six chunks of a million steps, her routes on. Her file against
the panel's Kano after each chunk, 12 matches:

| chunk | wins | presses a second | free time waiting | cut | of them at 1 HP |
|---|---:|---:|---:|---:|---:|
| start (round 2, chunk 6) | 1 | 0.30 | 82% | 7 | 6 |
| 1 | 0 | 0.14 | 88% | 8 | 6 |
| 2 | 0 | 0.40 | 72% | 2 | 1 |
| 3 | 0 | 0.37 | 77% | 3 | 1 |
| 4 | 0 | 0.21 | 81% | 5 | 3 |
| 5 | 0 | 0.14 | 83% | 6 | 5 |
| 6 | 0 | 0.19 | 81% | 8 | 6 |

In its own evaluations (one match against each of its eight Kano files) it won 0, 0, 0, 1,
0 and 0 of 8, with 2 to 5 of the 8 cut. On all six opponents its chunks are 32, 27, 22,
22, 27 and 31 of 72, for 28 and 37 at its start on the two sets of seeds: not better. The
same trainer at 0.999 (`out-g999-s1`, run later as the walk-in throw's control, below)
gives 31, 34, 41, 26, 30 and 35 of 72 with Kano at 0, 1, 0, 0, 1 and 0: the two discounts
are not told apart on either count, and the 20 opponents cost neither arm more than seeds
do. That the discount alone does nothing fits the account
above: with nothing paid at the cut there is nothing later for a larger discount to weigh.

**The same with the cut decided: four chunks, not shown to help** (`out-g9997cut-s1`,
`finetune.py --cut-result`, `focus.Decided`): a match cut at five minutes is lost by the
side behind in rounds, or level in rounds and behind in HP, and won by the other, with the
match's own reward, and the cut is the match's end (no value after it). Standing at 1 HP
then costs the match as a knockout does, and at 0.9997 that weighs for the last minutes
before the cut. Against the panel's Kano:

| chunk | wins | knocked out | cut | of them at 1 HP | presses a second | free time waiting |
|---|---:|---:|---:|---:|---:|---:|
| 1 | 0 | 6 | 6 | 6 | 0.36 | 81% |
| 2 | 0 | 7 | 5 | 5 | 0.40 | 78% |
| 3 | 0 | 9 | 3 | 2 | 0.38 | 76% |
| 4 | 0 | 6 | 6 | 3 | 0.20 | 82% |

Of those 20 cuts 19 are cuts with her behind, one of chunk 4's with her ahead (the cuts
of a row judged as the option judges them, `tmp/ikumi/adjud.py`; in the other arm's six
rows two cuts of 32 against Kano were ahead, one each in chunks 2 and 3): it is not a lead
she sits on. The cuts fell through chunk 3 and became knockouts, not wins, and in chunk 4
they are back with the waiting, as in the other arm, which had as few cuts in its chunks
2 and 3. On all six opponents: 20, 28, 29 and 34 of 72 (for 28 and 37 at the start on the
two sets of seeds), with 4 cut matches of 72 in chunk 3 and 9 in chunk 4 for 16 at the
start. A knockout a minute later still costs only 0.32 of one now at this discount, so
outlasting can go on paying, and about a sixth of this arm's steps are in matches dropped
at a chunk's end, which the option does not reach. The arm stands at chunk 4 (stopped for
the video renders) and goes on to six when a trainer fits again.

## An opponent that walks in and throws

What a person does to a player who only guards is in the league's opponents now as a habit
of their inputs (`grab` in `advantages.py`, `--p2-advantage grab=1` in an evaluation,
`--vs-extra grab=0.5` or in a profile in training). An agent that has started nothing for
90 steps (on the ground, in no move of its own, not dashing or walking forward: guarding or
standing) is a chance; on its share of the chances the opponent walks forward, and within
28 pixels presses forward + C every other step, which is the throw. It lets go when the
agent starts a move near it, leaves the ground or hits it, when another of its habits has
an input to play, or after 300 steps, and then waits 90 steps for the next chance. It
walks and never runs, so a move started in time stops it.

Round 2's chunk 6 against the panel's Kano, 12 matches each:

| Kano's habit | won | knocked out | cut | decisions a match | presses a second | free time waiting | Kano's HP taken |
|---|---:|---:|---:|---:|---:|---:|---:|
| none | 1 | 4 | 7 (6 at 1 HP) | 16,628 | 0.30 | 82% | 0.27 |
| `grab=0.5` | 0 | 12 | 0 | 8,811 | 0.81 | 70% | 0.38 |
| `grab=1` | 0 | 12 | 0 | 8,070 | 0.97 | 65% | 0.37 |

At every chance Kano walked in 160 times, got to press the throw 88 times and landed all
88; ten walks were hit on the way and 62 let go. At half the chances: 244 chances, 111
walks, 62 throws pressed, 58 landed, 4 walks hit. So the stand at 1 HP is over (no match
reaches the cut and the matches are half as long), she presses three times as often and
takes more of Kano's HP, and she loses all twelve: thrown out of her guard she has no
other game against this Kano yet, and stops fewer than one walk in ten. It is the opponent
her guard needed, not a gain of hers.

On all six opponents with the habit at half the chances she wins 29 of 72 for 37 without
it (Kano 0 for 1, Sayuri 7 for 5, Mizuka (b) 2 for 5, Nayuki (b) 5 for 9, Ikumi 5 for 7,
Mishio 10 for 10; the opponents' HP taken 68% for 74%, her own lost 76% for 72%), within
what two sets of seeds differ by and on the losing side of it: the habit hands out no
wins. The opponents walked in 17 to 48 times in their twelve matches for Kano's 111, and
their throws landed nearly every time they were pressed (69 of 71 outside Kano).

Whether training against it teaches more than hitting the walk is to be read where the
habit is off: on the panel's Kano as it stands, and by counting her own ways in from
range to a first clean hit while Kano holds the ground, on the same seeds (`ways_in` in an
evaluation's report: the times the two come from 200 pixels apart to within 90 with the
opponent making no more than a quarter of the way, and whether her hit, a guard or a hit
on her came first). Where she starts, against the panel's Kano without the habit: 19 ways in
of her own in twelve matches (0.37 a minute; Sayuri, Nayuki, Ikumi and Mishio see 1.2 to
1.4 a minute), 11 of them to her hit first, a quarter through the air.
`finetune.py` prints the habit's counts with each chunk (`vs grab: N walks in of M
chances, ...`, `vs_habits` in the record), and a profile that holds one habit only plays
through the habits as any other does.

Training against it (`out-g999grab-s1`: the discount test's reduced trainer at 0.999, 24
matches, its 20 opponents of which eight are Kano, six chunks of 1M steps from round 2's
chunk 6, the habit at half the chances in both profiles), each chunk on the panel without
the habit:

| | six opponents | Kano won / lost / cut | waiting against Kano | her ways in against Kano (a minute, to her hit first) | in training: walks in, throws landed |
|---|---:|---:|---:|---:|---:|
| start (round 2's chunk 6) | 37 of 72 | 1 / 4 / 7 | 82% | 19 (0.37, 11) | |
| chunk 1 | 34 | 0 / 6 / 6 | 84% | 23 (0.43, 10) | 392, 25 |
| chunk 2 | 29 | 0 / 7 / 5 | 83% | 25 (0.47, 11) | 289, 9 |
| chunk 3 | 29 | 0 / 6 / 6 | 84% | 25 (0.50, 14) | 321, 7 |
| chunk 4 | 31 | 0 / 6 / 6 | 90% | 13 (0.24, 5) | 284, 6 |
| chunk 5 | 22 | 0 / 2 / 10 | 96% | 2 (0.04, 0) | 430, 8 |
| chunk 6 | 27 | 0 / 0 / 12 | 96% | 2 (0.03, 1) | 488, 10 |

It does not pay, and from its fifth chunk it has gone the other way: against Kano she
presses 0.03 and 0.02 times a second (0.30 at the start), takes 3% of Kano's HP (27%),
comes in twice in twelve matches, and ten and then all twelve end at the cut, eight and
ten at 1 HP; cuts spread to the other opponents too (in chunk 6, 26 of the 72 matches,
7 with her ahead).

The habit did that, not the reduced trainer or its discount. The arm's control, the same
trainer at 0.999 without the habit (`out-g999-s1`), on the panel: 31, 34, 41, 26, 30 and
35 of 72 over its six chunks, and against Kano 79 to 88% of her free time waiting, 0.12 to
0.35 presses a second, 15 to 30 ways in of her own in twelve matches (3 to 11 to her hit
first). The discount test's arm at 0.9997 on the same 20 opponents read the same (72 to
88% waiting, never under 0.14 presses a second). Neither mends Kano: the control won 2 of
its 72 matches against her, with 7 to 12 of every twelve cut, and in training its matches
at the cut rose from 5 of 102 in its first chunk to 14 of 78 in its last.

In training the
walk seldom ends in the throw (6 to 25 landed in 83 to 110 matches a chunk, for 58 in
twelve evaluation matches against Kano with the habit alone): nine walks in ten are let
go, which counts her own move or jump at the walker together with another habit of the
profile taking the step (the profile's own throw among them, counted apart: 136 and 128
presses a chunk), so the count does not say how often she is thrown at the end of a walk.

## League round 3 (three chunks, full size)

`league3-s1`, from round 2's chunk 6: the full league (128 matches at a time, all 91
opponents, her routes on) with the settings and profiles of rounds 1 and 2. The tests
above gave no reason for another discount or a decided cut, and the walk-in throw is not
in it. Three chunks of 51 rollouts (6,684,672 steps, 52,224 a place, so that a match can
reach the five-minute cut inside a chunk) for ten of 2M, the same 20M steps: 3 December
18:59 to 4 December 04:44, about 2.5 hours a chunk at 700 to 750 steps a second and half
an hour its evaluation. The trainer took 6.3 GB at most (2.8 GB through an evaluation),
and the machine never had less than 15 GB available beside it. A first start on
2 December was stopped an hour in for the video renders with nothing recorded.

Its evaluation inside training plays the mean of its chunks with her routes, one match
against each of the 91 opponents, without habits and at normal damage:

| steps of round 3 | wins | their HP taken | own HP lost | rounds won a match | return a training match | training matches ended (at the cut) |
|---:|---:|---:|---:|---:|---:|---:|
| 0 (round 2's chunk 6) | 30% | 67% | 86% | 0.81 | | |
| 6.7M | 20% | 60% | 88% | 0.70 | -1.32 | 685 (27) |
| 13.4M | 37% | 69% | 84% | 0.95 | -0.99 | 651 (28) |
| 20.1M | 46% | 75% | 79% | 1.15 | -0.87 | 604 (28) |

Ninety-one matches a row. In its first chunk 12 of Kano's 60 matches ended at the cut; the
128 matches in play at a chunk's end are dropped with 9 to 11% of its steps.

Her file on the six opponents, each chunk and the mean of the three, wins of 12:

| | start | start, second seeds | chunk 1 | chunk 2 | chunk 3 | chunk 3, second seeds | mean of the chunks |
|---|---:|---:|---:|---:|---:|---:|---:|
| Kano | 1 | 0 | 0 | 0 | 0 | 0 | 0 |
| Sayuri | 5 | 6 | 7 | 5 | 6 | 6 | 7 |
| Mizuka (b) | 5 | 3 | 5 | 4 | 5 | 5 | 3 |
| Nayuki (b) | 9 | 3 | 4 | 5 | 8 | 7 | 4 |
| Ikumi | 7 | 5 | 4 | 7 | 7 | 7 | 6 |
| Mishio | 10 | 11 | 9 | 9 | 12 | 12 | 10 |
| of 72 | 37 | 28 | 29 | 30 | 38 | 37 | 30 |
| opponent's HP taken a round | 74% | 66% | 67% | 71% | 73% | 73% | 71% |
| own HP lost a round | 72% | 77% | 75% | 77% | 70% | 72% | 75% |

The last chunk is 75 of 144 over the two sets of seeds for 65 where the round started,
with her own HP lost 71% for 74%. Nine of the ten wins come from one of the two sets, and
a row of 72 has moved by nine on seeds alone, so the gain is not established; what the
row has that no earlier one had is the same result twice (38 and 37, Mishio 24 of 24).
The first two chunks sit below it (29 and 30), and so does the mean of the three (30),
although the mean is what scored 46% in training's own evaluation: one match an opponent
does not rank checkpoints. The return in its training matches rises as it did in round 2.

Kano is as she was: 0 of 60 in the round's rows, six to nine of every twelve cut at five
minutes, 80 to 87% of her free time waiting. In the last chunk she comes in more often on
her own (39 and 25 times in twelve matches for the start's 19) and no more of those end
in her hit first (10 and 5 for 11).

Her file is this round's last chunk: `tmp/ikumi/files/r3c3-full.efzagent`, and the same
checkpoint as `ikumi-round3.efzagent` in `~/dev/efz/tmp` for the game.

## Kano: what she is up against, and the ways in tried

How a way in is made is in the measure now (`ways_in`'s `how` in an evaluation's report:
by air, a run, behind an object of her own, through one of the opponent's, the opponent in
a move as she arrives, the opponent charging on the way; each with those that came to her
hit first). For Ikumi "an object of her own" is mostly an attack of hers on the way (her
moves' effects are objects, made 30 to 60 pixels out), so that column reads "she came in
attacking". Her round 3 file, twelve matches an opponent, and people's Ikumi in the 4,434
replay sides:

| | own ways in a minute | to her hit first | came in attacking (to her hit) | through its object (to her hit) | recoil guards of her ground guards |
|---|---:|---:|---:|---:|---:|
| her file against Sayuri, Mizuka (b), Nayuki (b), Ikumi, Mishio | 1.0 to 1.8 | 32 to 69% | 59 to 74% (35 to 75%) | 0 to 40% | 5 to 8% |
| her file against Kano | 0.70 | 26% | 10% (1 of 4) | 90% (8 of 35) | 2.6% |
| the imitation model's file against Kano | 2.11 | 35% | 15% (4 of 6) | 80% (10 of 32) | 7.3% |
| people's Ikumi, all opponents | 1.05 | 48% | 37% (62%) | 31% (38%) | 14% |
| people's Ikumi against people's Kano | 1.30 | 41% | 31% (69%) | 46% (25%) | 16% |

Against five opponents she comes in as often as people do and mostly attacking; against
Kano she comes in half as often, nearly always through Kano's objects and without an
attack out. She is free while Kano is in a move for 1,843 frames of every minute (285 to
580 against the others) and waits through 80% of that. People's replays do not show the
answer: nobody plays Kano as this one does (it charges in 52% of its free windows and has
an object out in 84%; people's Kano 6% and 33%).

What this Kano does, from four of her matches recorded frame by frame
(`tmp/ikumi/record.py`): two things fill its match, the charge (29% of the frames) and
214C (27%, 18 times a minute), with 236C and a shower from above (0x106) between. 214C is
five shots at staggered heights (from 95 pixels up to the ground) that start 224 pixels
from her and come at 4.5 pixels a frame: they reach her 57 to 75 frames after the move
begins, and Kano is free again at frame 52 and charging. 236C is a row of pillars that
rise where they stand, each 25 pixels nearer, every 8 frames. On her guard that is 29
strings a minute, about 100 HP each, 95% of them with Kano 150 pixels away or more. A
recoil guard takes no chip (the game's own code: only a plain guard subtracts it, never
below 1 HP), but its pose guards the string's later hits as a plain guard does.

Whether any answer pays was tried on kept moments (`tmp/ikumi/entries.py`: the game as it
stood, every option played from it against the live Kano with paired seeds, HP taken less
HP lost in the seconds after, against her own play from the same moment):

| answer | moments, seconds scored | against her own play (95%) | she is hit first |
|---|---|---:|---:|
| from the spell's start: run in and hit | 60, 4 | -1,580 to -1,660 | 95% |
| from her guard of it: run in and hit | 60, 4 | -1,100 (-1,280 to -920) | 83% |
| ... jump in | 60, 4 | -360 (-510 to -220) | 28% |
| ... forward in dashes with a guard for each shot, then 2A / 2B | 60, 7 | -580 / -220 | 60 / 56% |
| ... the same, then a throw | 60, 7 | -20 (-310 to +280) | 58% |
| ... in dashes, every shot guarded from 75 pixels at any height, then a throw | 60, 9 | +900 (+430 to +1,390) | 29% |
| ... walking, guarded the same, then a throw | 60, 9 | +770 (+300 to +1,220) | 34% |
| ... walking, then 2B | 60, 9 | +310 (0 to +670) | 32% |

So from the moment she has guarded the spell there is a way that beats standing: forward
with a guard for every shot, and a throw (a low hit is guarded and punished). Those trials
read the shots' places from the current frame, which is more than her 11-frame-late view
gives. Laid over her policy in whole matches with the late view only (`tmp/ikumi/overlay.py`:
from 150 pixels she goes forward, guards each shot where its speed should have brought it,
throws from inside the reach; her policy plays otherwise), twelve matches on the same seeds:

| | won | lost | cut | net HP a match | frames a match |
|---|---:|---:|---:|---:|---:|
| her file as it is | 0 | 7 | 5 | -16,200 | 17,200 |
| with the way in laid over | 2 | 10 | 0 | -9,200 | 7,200 |
| ... the pillars guarded too | 1 | 11 | 0 | -13,700 | 6,000 |
| ... her policy's from 100 / 140 pixels | 0 / 0 | 12 / 12 | 0 | -16,900 / -13,100 | 6,300 / 11,200 |

It ends the standing (no match reaches the cut) and wins two matches where her files
have won one in 156, but as it stands it is no answer: of 154 tries 101 end with her hit
while she holds forward, half of them inside 100 pixels, and one reaches the throw. Two
things were wrong with it, found below: the throw (a low hit from 85 pixels is the button
that pays), and what the late view is asked (a shot let go in front of her is on her
before she sees it; the move that sends it she does see).

## Training from kept moments in front of Kano

**Experience of that ground, given in training, did not give her a ground game.** The
trainer can begin matches from kept moments (`finetune.py --moments CHAR:SHARE`,
`runs/human-ayu/moments.py`; the environment's part is `EfzSB3VecEnv.keep_moment` and
`begin_from`): her whole matches against CHAR's files are watched for both players standing
free on the ground 80 to 200 pixels apart with 30% of her bar left, and each time it
comes about the game is kept with what both players had seen and input. SHARE of those
matches' environments then play from kept moments only: one drawn from the pool (300 held,
a new one replacing an old with one chance in four), played for 600 steps and ended there
as at a time limit, with the value of the last view for the rest; the rewards, the
opponent's file and the reaction time are the match's own. Her matches against Kano come
to that situation 8 to 42 times each, for one to five steps in a hundred.

The arm (`out-g999mom-s1`): the walk-in throw's control (`out-g999-s1`: 24 matches, 20
opponents, six chunks of a million steps from round 2's chunk 6) with `--moments kano:0.5`,
four of its eight matches against Kano, a sixth of its steps; 285 matches from moments a
chunk; 3.9 GB at its most for the control's 3.3.

| chunk | in a match from a moment: HP dealt | taken | her file against the panel's Kano, 12 matches: won | knocked out | cut | free time waiting | own ways in a minute | all six opponents, of 72 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 285 | 1,350 | 0 | 8 | 4 | 74% | 0.83 | 26 |
| 2 | 395 | 1,216 | 0 | 9 | 3 | 76% | 0.71 | 32 |
| 3 | 519 | 1,492 | 1 | 11 | 0 | 67% | 1.06 | 29 |
| 4 | 612 | 1,418 | 0 | 7 | 5 | 75% | 0.83 | 27 |
| 5 | 459 | 1,261 | 0 | 6 | 6 | 81% | 0.70 | 28 |
| 6 | 401 | 1,159 | 0 | 3 | 9 | 83% | 0.61 | 34 |
| control, chunks 1-6 | | | 0, 1, 0, 0, 1, 0 | 4, 4, 4, 0, 2, 1 | 8, 7, 8, 12, 9, 11 | 79-88% | 0.27-0.57 | 31, 34, 41, 26, 30, 35 |

She goes in more and stands less (27 cuts in 72 for the control's 55; in the training's
own whole matches against Kano 8 of 69 ended at the cut for the control's 38 of 119), and
what that buys is knockouts: one win in 72 for the control's two, and she loses HP faster
(a net 2,400 to 4,200 a minute against Kano for the control's 2,100 to 3,400). In the
matches from moments she is 760 to 1,070 HP down after ten seconds in every chunk; what
improves is mostly what she takes, and by chunk 5 the waiting is back. On all six
opponents the arm is not told from its control (a mean of 29 for 33). The option stays in
the trainer: the fault was not in the experience but in what there was to find by trying
buttons, which the next section measures.

The arm ran with a fault since mended: the reward of a match's last step was lost when
the next began from a moment (the game's own array, emptied by the load). Of its 1,712
matches from moments 1,692 ended at the limit, one step's reward in 600 each, and six by
the game, all lost, whose result she was not charged. Too little to change the reading;
`tests.test_agents.FromKeptMoments` now holds the last step's reward and the match's own
return.

## The way in that works

**Walking in with a guard held whenever Kano is seen in her spell, then a low hit, wins
half her matches against Kano with her own late view.** From the same kind of moment
(both free on the ground 80 to 200 pixels apart; `TRIGGER=front SET=front
tmp/ikumi/entries.py`, 60 moments, three seeds each, four seconds scored, the current
frame's view), each option against her own play from that moment:

| option | against her own play (95%) | her hit first | hit first |
|---|---:|---:|---:|
| her own play | (-330 HP in the four seconds) | 2% | 8% |
| a crouching guard held a second | -30 (-90 to +20) | 1% | 9% |
| a standing guard held a second | -250 (-450 to -90) | 1% | 15% |
| walking back / a backdash / a jump back | -10 / +40 / -50 | 3 / 4 / 4% | 8 / 9 / 22% |
| forward with a guard for each shot, then a throw | -300 (-730 to +110) | 53% | 44% |
| a dash, then a throw / 2A / 2B | -630 / -690 / +110 | 36 / 19 / 32% | 60 / 53 / 43% |
| a jump in with B / C | -360 / -490 | 11 / 6% | 46 / 49% |
| forward with a guard for each shot, then 2B from 85 pixels | **+640 (+210 to +1,080)** | 43% | 26% |

Her own play there is to do nothing (her hit comes first in one moment in fifty). One
option pays: walk, guard the shots, and the low B from its full reach; the throw has to
cross the last 60 pixels, where Kano's 623A meets it.

Laid over her policy in whole matches (`BUTTON=B tmp/ikumi/overlay.py`, the round 3 file,
12 matches on the earlier table's seeds), by how late the script's view of Kano and her
shots is (`SIGHT`; her policy's own stays at 11 frames):

| the script's view, frames late | 0 | 3 | 6 | 9 | 11 |
|---|---:|---:|---:|---:|---:|
| won of 12 | 8 | 9 | 5 | 4 | 1 |
| net HP a match | +1,100 | +4,400 | -100 | -3,700 | -9,400 |
| tries that end with her hit going forward | 10% | 13% | 24% | 30% | 40% |

The way in is right and the late view of the shots is what fails it: a shot is 50 pixels
nearer than where she sees it, and one let go in front of her is on her within a few
frames of her first sight of it, so a guard timed on the shots she sees is late. (The
script read the shots' places and speeds at twice their size beside her own steps in
pixels: its guard for a shot seen came at 75 pixels, and its count of her own steps since
at half. The rows are that script's; the module below has the units right.) What the late view can be asked instead is the move:
Kano is in 214C for 52 frames and seen in it from its 11th. With a guard held whenever
Kano is seen in 214C or 236C within so many pixels, a shot in sight or not (`MOVES=103,100`, `MOVE_RANGE`), everything
read 11 frames late, 24 matches on other seeds:

| against Kano, 11 frames late throughout | won | lost | cut | net HP a match |
|---|---:|---:|---:|---:|
| her file as it is | 0 | 9 | 15 | -16,000 |
| the walk and 2B, a guard for the shots seen | 0 | 24 | 0 | -9,700 |
| ... and while Kano is seen in the spell within 260 pixels | 8 | 14 | 2 | -3,800 |
| ... the same, the guard crouching | 12 | 9 | 3 | -800 |
| ... within 200 pixels | 15 | 7 | 2 | -700 |
| ... within 340 pixels | 13 | 11 | 0 | -2,900 |
| ... within 260, a throw for the 2B | 2 | 21 | 1 | -8,700 |

On the first seeds the 260-pixel rule won 4 and 6 of 12 (standing and crouching guard)
for the file's 0. About half her matches against the league's Kano, from none, with
nothing a person could not do: it reads a move's start 11 frames late and holds a guard.
The settings are not told apart at 24 matches (a guard from the current frame's view,
crouching, won 11 of 12, so there is room left in the timing). The script also ended its
presses on the frame her hit landed, which her late view does not show; the module does
not.

It is an answer to Kano and not a way to play. The same walk and 2B (a guard for the
shots seen; no move of the opponent's named) over her policy against the panel's other
five, 12 matches each on the 24-match table's seeds, 11 frames late:

| opponent | her file: won / lost / cut | net HP a match | with the walk and 2B | net HP a match |
|---|---:|---:|---:|---:|
| Sayuri | 8 / 3 / 1 | +4,600 | 7 / 5 / 0 | +1,300 |
| Mizuka (b) | 7 / 5 / 0 | +1,800 | 4 / 8 / 0 | -2,900 |
| Nayuki (b) | 6 / 4 / 2 | +4,100 | 5 / 7 / 0 | -1,200 |
| Ikumi | 5 / 2 / 5 | +3,700 | 10 / 0 / 2 | +9,800 |
| Mishio | 10 / 1 / 1 | +10,100 | 9 / 3 / 0 | +6,100 |
| the five | 36 of 60 | +4,900 | 35 of 60 | +2,600 |

The wins are level and the HP is lower against four of the five: where her policy
already has a game the script takes its place with a worse one (against Sayuri and Mishio
she is hit going forward in a quarter to a third of its tries). The mirror looked like
the other case where it pays; on 24 matches of other seeds it does not (17 / 3 / 4 for
her file, 17 / 2 / 5 and 15 / 5 / 4 with the module in its two builds). The walk is for
the opponent she does not approach, named in her file, not a habit.

## Her way in, in her file

**As a module of her file it wins two matches in three against the league's Kano, where
the file without it wins one in fifty.** `approach:1` (`port/agent/policy.h`'s `Approach`,
docs/agents.md) is the script in the game's own code: against the characters the file
names, from 150 pixels or more and on a step of her own play, she holds forward; holds a
guard while a shot she sees should be within 75 pixels of her by now, or while Kano is
seen in 214C or 236C within a range; and from 85 pixels presses 2B three times. Kano, the
shots and her own hit are read 11 frames late (the three presses are played out whether
the first has hit); her own place is the game's. Its settings against Kano, 24 matches on
the seeds of the script's table (`tmp/ikumi/overlay.py` with `OVERLAY=0`, the file's own
play):

| against Kano | won | lost | cut | net HP a match |
|---|---:|---:|---:|---:|
| her file without it | 0 | 9 | 15 | -16,000 |
| a standing guard, the spell within 200 pixels | 6 | 15 | 3 | -5,800 |
| ... a shot guarded from 110 pixels | 9 | 13 | 2 | -2,200 |
| a crouching guard, within 200 | 16 | 7 | 1 | +3,200 |
| ... a shot guarded from 110 pixels | 15 | 6 | 3 | +2,100 |
| a crouching guard, within 260 | 17 | 7 | 0 | +4,000 |

The guard's height is the setting that counts: crouching wins 48 of 72, standing 15 of
48, and the module's first build (the script's units) said the same on these seeds (30 of
48 for 16 of 48). The crouching rows are not told apart; the file has the last. On seeds
it was not chosen on, and on the panel (`evaluate.py`, the rows of the table at the top):

| against Kano | her file without it: won / lost / cut | net HP a match | with it | net HP a match |
|---|---:|---:|---:|---:|
| 48 matches, two other seeds | 1 / 18 / 29 | -15,400 | 32 / 14 / 2 | +1,300 |
| the panel's 12 | 0 / 3 / 9 | | 10 / 1 / 1 | |
| the panel's second seeds | 0 / 6 / 6 | | 9 / 3 / 0 | |

On the panel she takes 87% of Kano's HP a round for 22% and loses 71% of her own for 94%;
her net against Kano goes from -2,900 and -3,400 HP a minute to +1,700 and +800; the
frames a minute she is free while Kano is in a move go from 1,870 to 880, and she comes
in 2.2 to 2.4 times a minute for 0.5 to 0.7. The other five rows of the panel are her
file's as they were: the module is off against them.

What this is and is not: a hand-written answer to one opponent's one pattern, measured
against one Kano (the league's `exploiter18` with her combos). Her policy has not learned
it, and a Kano that plays otherwise has not been met.

## Next

1. Kano beyond the one file: the module against the league's other 12 Kano files and
   against a person's Kano, and the 14 matches of 48 she still loses to this one (hit in
   one walk in eight). Taught in the matches from moments (`--moments`, the module playing
   a share of them for her policy to learn from) the way in would become her own; that
   is worth a run only if it should carry to opponents no module names.
2. Her jumps: still lost against nearly every opponent (-320 to -380 HP a minute over the
   six). The league's opponents anti-air them when told to (142 attempts in three drills,
   49 first hits), and she jumps as much as people do (7-13 a minute).
3. The file's parts that are still Ayu's or missing: route contexts of her own, her
   okizeme's timing fitted to her objects, an answer on her rising.
4. A person's games against her (`ikumi-round3-way.efzagent`, on a game built with the
   module; `ikumi-round3.efzagent` is the same file without it).
5. Another full round only with one of the above in it: 20M steps of the same league
   bought at most ten wins in 144.
