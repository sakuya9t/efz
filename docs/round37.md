# Round 37 · Three reactions, and where the HP goes in the air

**`round37-reactions` is staged for a human test.** It is round 36's file (round 32's policy,
routes and okizeme library, `okiplan:4`) with a new module in the game, `react:1`: a standing
guard by sight against the overheads done on the ground, a guess out of EX Nanase's command
grab, and an account of its air recoveries that stops recovering next to an opponent that
hits them. On the tester's recorded moments the first two take 330 and 280 HP
less a moment; against the league's opponents, which do none of this, the file is level with
round 36's (wins 84.2% for 80.0% in one drill, 91.7% for 94.3% in the other, both inside the
noise).
No policy was trained. [Windows staging bundle](../tmp/round37/ayu-round37-windows-staging.zip) ·
[Agent file](../tmp/round37/round37-reactions.efzagent)

The tester played 19 matches against round 36's file on 30 November (session
`20261130-221518-9094`, all replayed to their recorded results) and named four faults:

1. its air recovery is caught, once every time in a corner against Nagamori, to a round lost
   from full HP;
2. where the opponent's air normals reach further than Ayu's (Kano's jumping B) its play in
   the air stays what it is, and it is pressed;
3. EX Nanase's command grab can be escaped with a press, and it never does;
4. it is always hit by the overheads done on the ground: Ikumi's 66C, Nagamori's 6B,
   Mishio's 623B.

And one judgment: its strength is what it does in complex situations and its stable combos;
it "doesn't get rewarded enough for its okizeme".

## Round 36 in the tester's game

Ayu won 13 of the 19 matches (round 32: 10 of 16; round 28: 7 of 16). The game's log has what
round 36 was for:

| the game's own count | round 28 and 32 files | round 36 file |
|---|---:|---:|
| knockdowns the okizeme was planned at | 53-59% | 59 of 60 |
| plans dropped, "the opponent up too soon" | 19 of 66 | 1 of 60 |
| route plans not done when due | 74-77% | 71% (settled, none dropped) |

and the records the same at the rising (`oki_diag36.py`):

| per knockdown risen from | round 28 | round 32 | round 36 |
|---|---:|---:|---:|
| Ayu within 100 px at the rising | 66% | 71% | 84% |
| first touch within 2 frames of it | 14% | 21% | 45% |
| first touch within 4 | 15% | 24% | 51% |
| Ayu hits first | 16% | 35% | 31% |
| the riser hits first | 44% | 19% | 29% |
| HP on net a minute, "my okizeme" | | | +724 |

The touch is where the replayed tapes of round 36 put it (45% within 2 frames). What the tapes
could not show is the riser's answer to it: of the 16 knockdowns after which the tester hit
first, 6 were wake-up reversals against an okizeme in the air (about 1,200 HP each) and 4 a
dash in from a knockdown that began 230 px or more away. And the knockdowns are fewer: 1.33
a minute (1.68, 1.90 before), because the tester recovers in the air out of 60% of its bigger
combos (50% before) and a quarter of them end in a knockdown. Per minute the okizeme is its
best situation on net and its rarest: that is the tester's "not rewarded enough", and it is
not this round's work (see Next).

## Where the HP goes

The ledger of the three sessions (`tactics.losses`: what the agent was doing when each loss of
HP began), HP a minute:

| | round 28 | round 32 | round 36 |
|---|---:|---:|---:|
| in the air, attacking | 3,329 | 3,025 | 2,839 |
| in the air, not attacking | 753 | 846 | 859 |
| thrown | 275 | 648 | 925 |
| opened after guarding | 678 | 792 | 546 |
| in a move, in neutral | 693 | 875 | 490 |
| in a move, after guarding | 701 | 194 | 357 |
| free on the ground | 720 | 343 | 251 |
| everything | 8,061 | 7,310 | 6,897 |

**More than half of what it loses, it loses in the air**, in every session, and nothing since
round 28 has moved it. By situation (`tactics.exchanges`), beside people's Ayu over 500
replays:

| HP a minute on net (gained / lost) | people's Ayu | the agent, 30 November |
|---|---:|---:|
| my okizeme | +456 (1,259 / 803), 3.0 a minute | +724 (1,034 / 311), 1.4 a minute |
| my pressure | +214 (1,277 / 1,063), 4.4 a minute | +359 (885 / 526), 2.6 a minute |
| its pressure | −384 | +712 |
| I came by air | −174 (915 / 1,089), 10.5 a minute | −411 (2,230 / 2,641), 11.8 a minute |
| both in the air | −193 | −32 |
| on the ground | −106 | +531 |

It comes by air as often as people do and both gains and loses 2.4 times as much there. By
opponent the same situation runs from +2,677 (Misaki) and +7,663 (Nanase) to −2,528 (Sayuri),
−3,223 (Nagamori), −2,340 (Mayu) and −1,580 (Kano, nothing gained): it is decided by whether
that character's player anti-airs.

What it is hit by (`tmp/round37/air.py`, the 29 and 30 November sessions): a move on the ground
while it attacks in the air, 1,948 HP a minute; a move in the air while it attacks, 890. In
100 of the first kind the picture is one: its jumping B, out for 12 frames (median), 42 px
up and falling, the opponent's normal out for 6. Only 9% of those moves had begun 11 frames
before its press: the rest are answers to the jump, not something it walked into. By the jump
it left the ground with (`tmp/round37/jumps.py`):

| the jump | a minute | hit first in it | HP a jump on net |
|---|---:|---:|---:|
| forward, no flight | 8.5 | 30% | −69 |
| back, no flight | 3.1 | 34% | −220 |
| forward, then a flight | 1.9 | 12% | +568 |
| straight up | 1.5 | 9% | +407 |

Its air normals at an opponent on the ground, beside people's (`tmp/round37/jumpin.py`):

| | people's Ayu | the agent |
|---|---:|---:|
| a minute | 4.7 | 6.7 |
| jumping B's share | 64% | 87% |
| height at the press, quartiles | 47 / 79 / 98 px | 82 / 114 / 144 px |
| pressed falling from 130 px or more | 5% | 25% |
| a hit | 23% | 13% |
| guarded | 24% | 10% |
| itself hit | 13% | 26% |
| nothing | 40% | 51% |

A quarter of its presses are from a height people almost never press at, and those are hit
38% of the time. (People's opponents are the community's, the agent's is one tester who
answers its jumps: the two columns are not one experiment.)

## The three reactions

`react:1` is three keys, each off unless the file has it, each acting on what the agent sees
11 frames late (docs/agents.md, "Its reactions"). Each was first measured on the tester's own
moments: `runs/human-ayu/tape37.py` replays a recorded game to 60 frames before a moment and
lets the game's player, a fresh one each draw, play it out against the tester's recorded
inputs. A replayed opponent does not answer what the agent changes, so a tape says whether
the reaction happens and what the first exchange is worth, not what the opponent does next.

**The overheads on the ground** (`react_high`). Its guard was the crouching one against
everything on the ground: its rising's guard stood only under an attacker in the air. The
table is `export.react_high`: from `framedata.json`, each character's moves that only a
standing guard stops and that hit 12 frames or later (45 moves of 15 characters; the three
the tester named hit 19 to 23 frames in). When it sees the opponent in one of them, a guard
of its own play's is the standing one. The 18 times the tester hit it with one in the three
sessions:

| 18 moments, 4 draws each | recorded | round 36 file | with `react_high` |
|---|---:|---:|---:|
| hit by an overhead of the table in the 24 frames around the recorded hit | 18 of 18 | 83% | 18% |
| a guard begun in those frames, and not hit | 0 | 0% | 62% |
| neither (the replay went another way) | 0 | 17% | 19% |
| HP lost in the moment | 607 | 505 | 172 |

333 HP less lost a moment (+336 on net with what it dealt; 235 to 433 over the fights). The
moves are Mishio's 623B (8), Nagamori's 6B (5) and Ikumi's 66C (5). The 18% still hit are
moments where it was not guarding at all when the move came out.

**EX Nanase's command grab** (`react_grab`). Her hold reads the first press of the one held,
on one sprite frame 30 game frames long (`src/exnanase_states.cpp`): C escapes if she then
takes the A follow-up, B if she takes the B one, and no press escapes nothing. Each follow-up
that has one after it reads a first press again, for up to three guesses a grab. The agent's
play never pressed in it. Seeing the hold or such a follow-up, it now guesses for that state:
one of the two buttons, four presses every other frame, then nothing, so that the next
state's first press is the next guess's. It presses B with the share of her B choices it has
seen after that state in the match, and an escape counts as the choice its button answers.
The 10 holds of the three sessions, 8 draws each, every draw its first guess of a match (in
71 of the 80 draws of each file the replay comes to the hold; the rest went another way
before it):

| of the 71 holds reached | recorded | round 36 file | with `react_grab` |
|---|---:|---:|---:|
| escaped | 0 of 10 | 1 (1%) | 26 (37%) |
| HP lost in the hold, over all 80 draws | 1,477 | 1,036 | 754 |

282 HP less lost a draw, +365 on net with the 82 more it deals once out (118 to 464). A
first guess is one in two, and two holds in ten she follows with nothing, which no press
escapes; against a player who favours one follow-up the share rises with each hold seen.

**Its air recoveries** (`react_recover`). An air recovery has no invulnerability and starts
the attacker's damage scaling again (docs/agents.md said "nothing touches it but an air
throw"; the records say otherwise). In the two sessions, after a recovery with the tester
within 130 px it was down 220 HP on net two seconds later, and 405 where the tester was free
to act as it began; after a knockdown instead, 126; after a recovery further away it was up
53. The corner game against Nagamori (fight 8) is the worst of it: four recoveries, each hit
1 to 11 frames in, 9,576 HP to none. But what a recovery costs is the opponent's doing: the
league's opponents rarely hit one, and a first version that judged recoveries alone stopped
half of them there and lost okizeme for it (below). So the account counts both ways out of a
fall near the opponent, the recovery and the knockdown, by the HP swing over the next 240
frames that are its own to play (the time it lies down or is in a combo does not count: a
plain 240 frames ended before the okizeme a knockdown buys had been paid for), and leans to
the one that has cost less in this match. It starts below where its own
play is (5% not recovered from); a recovery it is hit out of counts at once; and a round
that ends in one counts all the HP it had (the KO's frames are not the agent's to play, and
without this the lethal loops were the ones not counted). The account as a watcher of the
19 recorded games, in their order (`tmp/round37/account.py`; the games go on as recorded, so
this is what it would have believed, not what it would have changed; it is kept from match
to match at 0.7, so what Nagamori's player taught it is still there against Kano's, the
same person):

| the tester's | near recoveries followed, of them HP lost first in the 4 s after | falls it would not have recovered from |
|---|---:|---|
| Sayuri (3 games) | 8 of 19 | 0-11% |
| Mishio (3) | 6 of 11 | 1-10% |
| Nagamori, game 7 | 5 of 9 | 6% rising to 93% |
| Nagamori, game 8 (the corner) | 6 of 8 | 77-95% |
| Kano | 7 of 8 | 87-92% |
| EX Nanase (2) | 1 of 3 | 88% falling to 69% |
| Ikumi (2) | 9 of 20 | 65% falling to 7%, then 4-31% |
| Nanase, Misaki (3), Mayu, Mishio again | 9 of 20 | 5-31% |

No drill opponent hits recoveries the way the tester does (a scripted one built on the
anti-air table got 2 chances in 8 matches and hit neither), so what it is worth against a
player who does is the play-test's to say.

## Measured and taken out: holding an air normal until it touches

The tester's second fault, in part. A press in the air at an opponent on the ground was tried
on a copy of the game, the opponent pressing nothing; if it would touch nothing it was held
and tried again each frame until it touched or the jump was over. On the 188 jumps of the
session with such a press (3 draws each) the press was made 80% of the time for 92%, itself
hit first 28.2% for 30.1% (−2.0 points, −6.1 to +2.4), +12 HP a jump: nothing outside the
noise. And it broke the rule the agent is built under: the try ran on the game as it is, so
it knew where the opponent was 11 frames before the agent saw it, and a press already held
was let go when the opponent started a move the agent had not seen (238 of 340 held presses).
It is out of the code. What the count says stands without it: the hits it takes in the air
are answers to the jump, made after it is in the air, and a reaction of its own cannot take
a jump back.

## Against the league: what they cost

None of the league's opponents does what the three are for (they play no overheads worth the
name, no EX Nanase, and hit few recoveries), so the drills measure what the reactions cost
where they are not needed. Two drills, the game's own player, opponents with their combos
seeing 11 frames late, 24 matches an opponent, the same seeds an arm: `antiair` (five
opponents that anti-air every jump they can) and `risers` (eight that rise as people do and
recover in the air).

| | round 36 file | + `react_high`, `react_grab` | + `react_recover`: the file |
|---|---:|---:|---:|
| **`antiair`** (120 matches an arm): won | 80.0% | 78.3% | 84.2% |
| own HP lost a round | 55.9% | 56.2% | 53.9% |
| HP on net a minute | 3,732 | 3,657 | 4,116 |
| ... of it "I came by air" | 498 | 432 | 1,542 |
| ... of it "its okizeme" | 471 | 447 | 173 |
| **`risers`** (192 matches an arm): won | 94.3% | 92.7% | 91.7% |
| own HP lost a round | 42.9% | 44.2% | 43.7% |
| HP on net a minute | 6,125 | 5,870 | 5,758 |
| ... of it "its pressure" | 194 | 168 | −43 |
| ... of it "its okizeme" | 169 | 55 | −3 |

The file less round 36's, paired by opponent: `antiair` won +4.2 points (standard error 2.9),
HP on net +385 a minute (484); `risers` won −2.6 (2.4), HP on net −367 (460).

Nothing is outside the noise, and one arm's HP a minute against one opponent moves by 600
from the draw alone. What the counts say: the standing guard was used on 233 and 1,693
steps; the account left 21% and 15% of the falls near the opponent without a recovery (225
of 1,081 and 184 of 1,214), because these opponents do hit after half of its recoveries
(199 of 378 within four seconds, 113 of 329), and what it took for that shows where a
knockdown is paid for, under their okizeme and pressure. Two earlier settings of the same
account were measured the same way and are why it is as it is. Judging recoveries alone,
without the knockdown's side, it left 48% of the falls and lost 6 to 7 points of wins in
`antiair` on three opponents. With both sides but a window of 240 plain frames, which ends
while it still lies down, and a start at 12%, `risers` lost 590 to 690 HP a minute (290 to
390) with wins level. The file's starts at 5% and counts frames it can play in. (The first
two columns ran on an earlier build of the same code, the third on the build before the
double KO's rule, which acts only at a double KO.)

What was built and checked: 255 tests pass (`tests.test_agents.Reactions` covers the three:
a guard that stands by sight, the account's two halves with a round and a match that end in
a fall, the grab's guess state by state); the compatibility suite agrees on 254 of 254
cases in the game and the headless runner; the Linux client plays the file against EX
Nanase's (its log line "P1's reactions: ..." counts each of the three); the Windows game
is built with the same sources.

## Next

What this round does not fix is the larger part of what the tester named.

- **The air.** More than half of its losses, unmoved since round 28, and not a reaction's to
  fix: the hits are answers to its jumps. It jumps 12 times a minute at the tester with one
  way in. What would change it is a policy that has another way in and an opponent in its
  training that answers jumps as the tester does, which is where an agent of another
  character starts from (below).
- **The reward of a combo.** The tester recovers in the air out of 60% of its bigger combos,
  and the agent answers with an air throw alone: of 69 recoveries on 30 November a throw
  that catches was found for 12. The tester's own answer to the agent's recoveries is a
  strike. A strike planned into the opponent's recovery, as the air throw is planned now, is
  the missing half of the same mechanic, and the nearest thing to the tester's "not rewarded
  enough for its okizeme".
- **Throws.** HP lost thrown: 275, 648, 925 a minute over the three sessions, now the third
  line of the ledger.
- **How it recovers.** The account chooses whether; the direction and the moment are still
  its own play's, at once and one way.

The user's next step is an agent of Ikumi. What Ayu's rounds say about how to begin it: the
view first (Ikumi's code keeps stocks, a stock charge, a mode timer and a stored super level,
none of which `observe.cpp` writes; only Akiko's seal is there), people's Ikumi measured
before anything is trained, opponents that anti-air and that hold a guard in the league from
the first round, and the player's planners on from the first round.
