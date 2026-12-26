# CPU version matrix

[tools/cpu_matrix.py](../tools/cpu_matrix.py) runs offline CPU matches in the headless
game. The Python 3.9+ driver uses only the standard library. The game, both CPU
controllers and the optional combo planners run natively.

## Run a comparison

From the repository root, point `EFZ_DIR` or `--data` at the game folder containing
`system/effect/effect.dat`.

```sh
cmake -S . -B build/headless -DEFZ_GAME=OFF -DEFZ_HEADLESS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build/headless --target efz-cpu-matrix -j
export EFZ_DIR=/path/to/EFZ
python3 tools/cpu_matrix.py --versions rules stock --chars all --rounds 1 \
    --seeds 3 -j 6 --out tmp/cpu-matrix/roster
```

Open `tmp/cpu-matrix/roster/report.html` locally. Click a cell in the version table to select a CPU pairing, swap the
perspective, choose a metric and click a cell for counts. The report is self-contained.
For a multi-configuration build, build with `--config Release` and point `--build`
at the directory containing both libraries, typically `build/headless/Release`.

- `rules` runs the [native neutral rules](agents.md#rule-based-neutral).
  `stock` uses the original CPU. By default both use the game's built-in combos.
- `--chars ayu ikumi` is the default. `all` covers the 22 characters with community
  combo files. The other character IDs are available by name as `kanna`, `nayuki2`
  and `mizuka`.
- Two different CPUs play every ordered character pairing, including mirrors,
  with the same seed once in each seat. Three seeds on 22 characters give
  22 × 22 × 3 × 2 = 2,904 matches. Each cell has only six matches, so repeat with
  more seeds before relying on a specific matchup. `--mirrors` limits comparisons
  to the same character. `--dry-run` counts matches without a build or game data.
- Three or more CPUs play a round robin. A single CPU plays each distinct character
  pair in both seats. Identical CPU and character mirrors run once per seed.
- `--levels 2 3 4` runs separate comparisons at equal difficulty. To compare
  across levels use `--versions rules:3 rules:4 stock:4`. The default level is 4.
- `--seed` sets the first seed (default 1), `--seeds` the count (default 1).
  `--rounds` sets rounds required to win (default 2). Stage defaults to 0.
  `--max-frames` caps each match at 60,000 frames by default.

To keep both sides on the same community combo library, use the following command.
Each selected character needs a matching file such as `agents/cpu/ayu.efzagent`
with routes. A missing or mismatched file stops the run. The planner uses the CPU
level's damage share and runs without a real-time deadline, like the game's
`--fast` mode. Level 4 tries up to 96 library entries per starter and accepts
both legacy files and [replay context files](agents.md#the-cpus-combos).
Real-time play may finish only a subset, so matrix results measure the full
search. To enable it for one CPU only,
use a suffix such as `--versions rules+combo:4 stock:4` and omit `--combos`.

```sh
python3 tools/cpu_matrix.py --chars all --mirrors --rounds 1 --seeds 3 -j 6 \
    --combos --combo-dir agents/cpu --out tmp/cpu-matrix/mirrors
```

## ExNanase level 4 baseline

`--focus exnanase` fixes the first CPU in `--versions` to ExNanase. Each
remaining CPU plays every character in `--chars` against her, in both seats.
The opponents never play each other. The focus character can be outside the
opponent list. Use `--mirrors` for the focus character alone. Choose one level
group per run, or specify a level on each CPU. Use `--agent` separately.

```sh
python3 tools/cpu_matrix.py --focus exnanase --versions rules stock \
    --chars all --levels 4 --rounds 1 --seed 1 --seeds 6 --combos \
    --combo-dir agents/cpu -j 8 --out tmp/cpu-matrix/exnanase-stock
```

The [matchup counts](exnanase-lv4.csv) compare ExNanase before and after
adding the replay tactics and grab defence. The CSV's `current` columns
refer to that baseline, before adding offensive grab continuations.
Each opponent has 12 games per
column, including the mirror. Both sides use the same community combo files.
The reference opponents are the original CPU (`stock`) and a frozen rules
CPU (`previous`) from before the replay tactics. That snapshot already
includes air throws against rising dashes, sleeping Nayuki's 2C and Mayu's
grounded wall approach. To include it, add `previous` after `stock` and
`--load previous=path/to/before.so` to the command above. The two columns
each cover 264 games. Treat small matchup differences as leads for review.

| Opposing level 4 CPU | Before | Baseline |
|---|---:|---:|
| Original + community combos | 224/264 (84.85%) | 222/264 (84.09%) |
| Frozen rules + community combos | 133/264 (50.38%) | 149/264 (56.44%) |

The last change only affects the player facing ExNanase. Both reference
opponents stayed frozen, so the baseline counts reuse the 21 other matchups
and replace both mirrors with fresh runs. No game reached the frame cap.

### Checking command grab damage

In these 528 games the baseline ExNanase reached 511 holds. There were
330 A follow-ups, 167 B tosses, 13 releases and one escape. None reached
AA, AB or a third branch. Of the 330 A follow-ups, 238 had at least one
bar at the hold. The A slam puts the victim into knockdown on sprite frame
6. This ends `ComboWindow` before the frame 10 follow-up check. At baseline
the CPU submitted no further special during this move. The B toss can still lead
to a regular juggle. The largest observed loss from the hold onward was
2,788 HP against stock Nayuki, seed 6, ExNanase in seat 1. The separate
236236 super has no such escape window.

Both reference opponents lack the new defence. In a separate comparison
the same ExNanase faced the rules CPU with and without grab defence
(22 opponents, seeds 1–3, both seats, community combos). Escapes went
from 0/104 holds to 42/90. ExNanase won 69/132 games before and 62/132
after. The two runs can diverge as soon as a defender gets grabbed.

### Offensive grab continuations

After the baseline, level 4 ExNanase can submit 236A/B on the first tick
of A's sprite frame 10. AA and AB spend a bar on frame 1. She checks the
remaining gauge before submitting 236236A/B on AA frames 2–7 or AB frame 8.
An escape ends this sequence. Each choice uses only the visible state and
the last branch escaped at that stage.

With the baseline rules CPU defending, seeds 1–3 in both seats and community
combos, ExNanase won 63/132 games before the change and 61/132 after.
Both ExNanase versions here have grab defence, including in the mirror.
Of 20 attempts to extend A, nine were escaped and eleven reached AA or AB.
One continued to ABA. Three wins became losses, each with a second-stage
escape. One loss became a win. This sample shows the tradeoff between
extra damage and keeping the knockdown.

### Follow-up spacing and guard checks

The next comparison kept the same level 4 rules opponent with grab
defence and community combos on both sides. Each seed played one round
in each seat. Seeds 1–10 supplied the initial traces. Seeds 11–20 were
run separately after changing the decisions. Counts are ExNanase wins
out of 20 for each matchup and seed range.

| Opponent | 1–10 before | 1–10 after | 11–20 before | 11–20 after |
|---|---:|---:|---:|---:|
| Akane | 4 | 7 | 4 | 10 |
| Shiori | 7 | 6 | 6 | 8 |
| Mio | 9 | 13 | 14 | 12 |
| Mishio | 6 | 9 | 6 | 3 |

Across the 160 rounds per version, direct transitions from crouch RG
to hit reaction fell from 81 to zero. The affected moves were Akane 5C,
Shiori 623C and Mio 2B. All 48 blocked neutral 6Cs and dash 2Bs in the
new sample went into IC. Mishio still won 28 of 40 rounds in each version.

Separate stationary tests started 6C at integer distances against each
standing and crouching opponent. The last connecting distance ranged
from 171 to 183 pixels standing and 170 to 190 crouching. At the wall,
against crouching Ayu, Akane, Shiori, Mio and Mishio, 34 connecting
setups in each seat all linked a second 6C after IC. The same follow-up
missed in all 34 first-seat midfield setups with forced IC. The rules
reserve this link for the corner. These checks do not cover every moving
target or powered-up state.

### Defensive RG replies

A separate run compared the rules immediately above with the jab-only
normal reply. Both versions used the updated threat forecast, which
skips the current box of a strike already guarded and checks later
frames for another hit. This changes the reference result to 64/160.
The opponents, seats, seeds and combo files stayed the same.

| EX Nanase after RG | Previous rules | Jab or reversal or guard |
|---|---:|---:|
| Ground normal attempts directly out of RG | 175 B | 167 A |
| Ground normal hits | 146 | 161 |
| Ground normals interrupted | 18 | 0 |
| Wins against Akane | 14/40 | 11/40 |
| Wins against Shiori | 13/40 | 15/40 |
| Wins against Mio | 25/40 | 29/40 |
| Wins against Mishio | 12/40 | 6/40 |

Against Mishio the distance matters for the follow-up. On hits starting
more than 65 pixels apart, damage through the end of the opponent's
uninterrupted hit reaction averaged 1,362 HP for B (50 hits) and 268 HP
for A (91 hits). This includes the community combo controller's follow-up.
The restriction on B ends after the first free frame out of RG.

### EX Nanase's 2B confirm

The next revision allowed level 4 ExNanase to punish Mishio's spent far
5B with 2B after RG. It also added a distance check on grounded 2B hits
from neutral or a punish. With the same community files, seeds 1–20
and both seats, the revision won 67/160 rounds, up from 61/160.
Wins went from 6 to 12 against Mishio, 29 to 30 against Mio, 15 to 14
against Shiori and stayed at 11 against Akane. These are paired samples
from four matchups.

Against Mishio, all 64 direct RG replies with 2B connected. Of those,
63 linked 6C and one linked 5C. Mean damage through the uninterrupted
hit reaction was 1,341 HP. The community controller took over on 6C
startup. In a separate handoff test on 78 close setups where 5C reached,
handing over on 214A startup produced no IC. Handing over on dash 2C
startup produced no 214214A. The rules therefore confirm the super
themselves when resources allow, then let the controller continue.

The distance test used 22 standing and crouching opponents at every
integer distance from 40 to 101 pixels, in midfield and at the wall.
It forced the opening 2B and stopped on recovery, knockdown or the
super hit. With 600 RF and one bar, 4,152 setups reached the super,
1,270 linked 6C and 34 missed the opening 2B against standing Ayu.
With awakening, 600 RF and three bars, 3,616 reached the super and
1,840 linked 6C. Blue RF gave the same counts in both states.
For standing Mishio at 80 pixels in midfield, the five hits dealt
3,114 HP before awakening with 600 RF, or 3,738 HP with blue RF.

### Approaching Mishio

The next revision changed only level 4 ExNanase's approach to Mishio.
Both sides used community combos. Each seed played one round per seat.
The reference rules opponent stayed fixed. Seeds 51–60 were run after
selecting the approach and rebuilding the game.

| Mishio controller | Seeds | EX wins before | EX wins after |
|---|---|---:|---:|
| Reference rules | 1–20 | 12/40 | 39/40 |
| Reference rules | 21–40 | 20/40 | 36/40 |
| Reference rules | 51–60 | 5/20 | 20/20 |
| Stock | 41–50 | 20/20 | 20/20 |

In the first 40 rounds, Mishio's openings against a forward run, dash B
or dash 2B dropped from 186 to zero. Openings against 2B dropped from
70 to 10. Walking let ExNanase guard or RG far 5B. Her 2B immediately
after RG connected in all 112 attempts, including four finishing blows.
The previous version connected in all 64 attempts.

A separate test restored 147 positions from the original 40 rounds
where Mishio started an attack during a run. It tried a single response
on the first observation, then held down-back and checked the first
damage within 15 frames. Dash 2A won against 5A in 118/118 cases
(83–116 pixels) and far 5B in 14/14 (129–133 pixels). It lost all
15 cases against dash A. Those counts describe these saved positions.

### Ayu's far 5B and air approaches

Both sides used level 4 rules with community combos, one round per
seat and seed. The control kept the revised anti-air choices and 214A
hit confirms, with the reply to a blocked far 5B disabled.

| ExNanase wins | Seeds 1–32 | Additional seeds 33–48 | Total |
|---|---:|---:|---:|
| Before | 37/64 | 20/32 | 57/96 |
| Control | 51/64 | 27/32 | 78/96 |
| With 214A reply | 60/64 | 30/32 | 90/96 |

After guarding far 5B at 112–132 pixels, ExNanase tried 214A 165 times.
It hit 150 times, was blocked 13 times and missed twice. Of 88 ICs,
86 led to another hit. Across the same 96 rounds, 2C attempts fell
from 281 to 145 and hits taken on exit from 2C fell from 123 to 11.

### Air-to-air j.A from replay 198

The replay test resumed at a first j.A hit with both players airborne.
The opponent held back and pressed A on alternate frames to attempt
recovery. Of 197 paired starts, the planner chose the new route six
times. Follow-up damage increased by 57–1,324 HP in those six and
was unchanged in the other 191. Five reached landing 5A and one
switched to 2A. Replay 198 itself went from 2,846 to 2,903 HP after
the opening j.A. Enabling the route left all 96 Ayu match results
above unchanged. The replay test measures conversion after contact.
It leaves the frequency of air-to-air openings unmeasured.

### EX Nanase against Mai

Both sides used level 4 rules and community combos, with one round per
seed in each seat. Mai's familiar pressure stayed fixed. The baseline
already used 2A on leaving ordinary blockstun. The close-range change
also favors 2A in neutral within 65 pixels, including after both
fighters have recovered from RG. The full change adds the far 5B
range check and waits for the familiar during Mai's 623.

| EX Nanase wins | Seeds 1–48 | Seeds 49–96 | Fresh seeds 97–144 |
|---|---:|---:|---:|
| Baseline | 47/96 | 49/96 | 46/96 |
| Close-range change alone | 84/96 | — | — |
| Full change | 89/96 | 93/96 | 95/96 |

Across seeds 1–96, counting combo starters and excluding simultaneous
hits, Mai caught a standing or crouching B with close 5B 333 times
before the change and 10 times after. Mai's 2B caught far 5B 131 times
before and 10 times after. The familiar's 623 opened 68 combos before
and four after. These results measure play against this CPU version.

## Test a trained agent

```sh
python3 tools/cpu_matrix.py --agent tmp/ayu-round37.efzagent \
    --versions rules+combo stock+combo rules stock --combo-dir agents/cpu \
    --chars all --rounds 1 --seeds 3 -j 8 --out tmp/cpu-matrix/ayu37
```

The agent always plays the character in its file. Each CPU plays every character
in `--chars` against that agent. Use `--mirrors` for the agent's own character only.
The four CPU configurations above each play 132 matches, with both seats for each
character and seed. This mode skips CPU vs CPU games. The agent uses its own
policy, reaction delay and planners throughout. `--combos`, `+combo` and the
difficulty setting apply only to CPU opponents.

The agent starts fresh in each match. Planning runs to completion, with sampled
decisions seeded per seat as in the normal matrix. The agent file is included
in the run's hash checks. The default HTML view shows the agent's results
against all CPUs. Select a pairing for detailed metrics or the reverse perspective.

## Keep a baseline

Save the current rules library before changing `port/agent/neutral.cpp`. Use a fresh
filename for each snapshot. On Windows use `.dll`, on macOS use `.dylib`.

```sh
python3 tools/cpu_matrix.py --save-version tmp/v1.so
# After changing the rules
cmake --build build/headless --target efz-cpu-matrix -j
python3 tools/cpu_matrix.py --load v1=tmp/v1.so --versions rules v1 stock \
    --chars ayu ikumi akane --seeds 10 -j 4 --out tmp/cpu-matrix/revisions
```

Repeat `--load NAME=FILE` for more versions. Only load trusted native libraries
built for the same platform and CPU interface. The snapshot preserves the decision
logic. All versions use the current game, perception in `exchange.cpp` and combo
implementation. The loader accepts both pad-only v1 snapshots and v2 snapshots
that also submit direct special commands. Snapshots with the hit-confirm
fields in `Exchange` can take EX Nanase's 2B confirm before the combo
controller. Sleeping Nayuki's 5C cancel also needs the appended jam
and object fields. Snapshots from before the opposing HP and meter
fields were added retain their original decisions about ending a combo.
Incompatible changes to `Exchange` require a new entry point
suffix in `cpu_version.h`, the module and the loader.

## Results and resuming

Rerun the same command with `--resume` to continue after the last complete row or
regenerate reports. The worker count can change. The driver checks the recorded
settings, engine, rules and combo file hashes and the saved schedule prefix.
Keep the game data at the same path and unchanged. Use a new output directory
for a different configuration.

| File | Contents |
|---|---|
| `run.json` | Settings, paths and SHA-256 hashes of the build and selected combo files |
| `matches.csv` | One row per match in schedule order, actual P1 and P2, winner seat 1 or 2 or `timeout`, frames and per-seat stats |
| `win_rates.csv` | CPU vs CPU percentages, or the fixed CPU's or agent's win percentage by opposing character and CPU version |
| `versions.csv` | Total counts and win percentage for each CPU pairing, P1 perspective in self-play |
| `matrix.csv` | Same statistics per row character and opposing character in both directions |
| `report.md`, `report.html` | Static win tables and interactive matrices |

Win percentages exclude frame caps. Combat totals include capped matches.
HTML differences show row minus column **per match**. Damage counts decreases in
the opponent's HP across rounds. Openings count transitions into the combo
handoff window, including when the original CPU handles the combo. RG counts
entries into recoil guard animations. Routes count planner routes, which can
include multiple routes in one combo. Final HP is in the raw match log.
