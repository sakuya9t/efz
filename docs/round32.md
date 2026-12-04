# Round 32 combo selection

**Round 32 is ready for staging.** The frozen recovery and contextual-route checkpoint beat round 25 on both independent panels and a second roster. [Windows staging bundle](../tmp/round32/ayu-round32-windows-staging.zip) · [Standalone checkpoint](../tmp/round32/round32-recovery-context.efzagent)

Rounds 29–31 improved particular matchups or replay metrics and fell short on ordinary opponents. Round 32 asks whether Ayu can earn more damage from hits she already lands across the roster. [Round 30](round30.md) · [Round 31](round31.md)

## What changed

Round 25 tries up to 24 recorded continuations at a hit. It gives priority to recordings against the current victim and to damage in the source combo. The source combo can start at another spacing, height or animation frame. The new selector replays Ayu’s own inputs through the 11-frame sight delay on a copy, as round 25 does. It keeps six options from the prior ordering and fills the remaining slots with recordings close to the predicted position. The native planner simulates the candidates and chooses by damage. It can reconsider at a later hit in the same combo.

The original library has 848 routes with 10,958 possible entry points. A second pass mined 4,521 more continuations from 1,475 in-sync Ayu-side records in 1,444 distinct community games against 19 characters. It excluded Ikumi, Makoto, Mayu and Nayuki B from the new pass. The original policy and materials may have seen all four. The combined library has 5,369 routes and 15,479 entries. Each extra entry added at least 350 further HP of observed damage after the blind prefix in its source. The route-only version retains the round 25 actor. [Library builder](../runs/human-ayu/route_context32.py) · [Native file format](agents.md)

## Recorded combo positions

We sampled 16 hits in each of 28 fights by the same tester, 12 against round 25 on Nov 23 and 16 against round 28 on Nov 28, reconstructed the native position and checked it against the recording. Both planners received the same starting state, Ayu input history and subsequent 11 recorded Ayu inputs. Each simulated its continuations against a defender holding back. The values below are additional HP available on the simulated copies. A person could respond differently in play.

| Tester session | Hits | Improved | Reduced | Mean extra HP per hit |
|---|---:|---:|---:|---:|
| Nov 23 | 192 | 80 | 11 | +251 |
| Nov 28 | 256 | 130 | 9 | +306 |
| Both | 448 | 210 | 20 | +282 |

The 95% interval from resampling whole fights was +239 to +327 HP for these recorded positions. The first hit of a combo averaged +391 HP over 103 samples. Other hits averaged +250 over 345 samples. [Paired trial script](../runs/human-ayu/route_trials32.py) · [Results by session](../tmp/round32/route-summary.json)

A controlled replay comparison separates retrieval from library size. Searching only the original 848 routes with contact features gained 267 HP per hit. Ranking the expanded library by recorded remaining damage alone lost 38 HP per hit. Adding the new examples to contextual retrieval yielded a further 15 HP per hit, with a fight-bootstrap interval from −9 to +40. On these fights the clearest gain came from finding a better continuation among options already available. [Library comparisons](../tmp/round32/ablation-summary.json)

## Full-match evaluation

The development panel has three paired seeds per opponent and three matches per seed. The two frequently challenging opponents are Mishio and Nagamori. Six ordinary agents form the transfer panel. The independent panel uses 12 new seeds, generation 16 for 11 opponents and the same generation-one Nagamori policy. It includes the four characters omitted from mining. A second roster uses eight further seeds against nine ordinary generation-one opponents absent from both match panels. For a given build and seed, match memory carries across the three games against the same opponent.

Selection uses the smaller of the two development gains in mean net HP, among candidates that gained wins overall, held wins on each panel and met the input-rate limits. Independent confirmation requires increased wins and a positive lower 95% paired bound for mean net HP on both panels, a gain on a majority of the ten transfer characters and positive mean gain across the four excluded from mining. Intervals resample paired seed groups across the fixed opposing roster. The separate nine-character roster must show more wins, a positive lower bound for mean net HP and gains against a majority of its characters. [Evaluation design](../tmp/round32/design.txt) · [Selection code](../runs/human-ayu/select32.py)

| Development build | Challengers, wins / 18 | Change in net HP per match | Ordinary opponents, wins / 54 | Change in net HP per match | Presses/s overall | Presses/s defending |
|---|---:|---:|---:|---:|---:|---:|
| Round 25 | 8 | — | 42 | — | | |
| Recovery | 10 | +2,023 | 44 | −987 | 1.85 | 1.57 |
| Close grounded throw | 10 | +881 | 42 | −447 | 1.57 | 0.62 |
| Contextual routes | 13 | +5,709 | 46 | +2,620 | 1.63 | 0.56 |
| Recovery and contextual routes | 15 | +6,870 | 50 | +4,350 | 1.88 | 1.45 |
| Round 30s actor and contextual routes | 17 | +8,440 | 45 | +1,351 | 1.59 | 0.48 |

**Recovery and contextual routes won selection.** The recovery addition biases the actor toward back plus A when its delayed view shows airborne hitstun with a low untech timer, an empty guard gauge and no recent attack presses. The actor retains its trainable weights. Its development advantage over the runner-up came on ordinary opponents. The frozen artifact has SHA-256 `6acdefe1d2f2eefa49b433bced2e7da2fcb9f7c155faaee02f15987caa07c32f`. Unpacking and re-exporting reproduced all 40 native play tensors exactly. This file requires a game with support for `routes:2`. [Development selection](../tmp/round32/selection.json) · [Training round trip](../tmp/round32/trainable-check.json)

At the previously calibrated budget of 7,700 simulated-frame units per hit, with an actor frame costing 27, the route-only model retained +272 HP per hit on the 448 tester positions (fight-bootstrap interval +231 to +315). The planner chose from partially evaluated sets on 124 positions, against 72 for round 25. All other plans completed. [Budgeted results](../tmp/round32/budget-summary.json)

The selected build also runs on 160-frame branches from the tester tapes at fresh combo starts and at positions sampled outside combos. A further check branches from community replays against the four characters excluded from mining, takes at most one game per recorded opposing player ID and excludes every game in the original route library. It uses the calibrated planning budget on both sides of the comparison. A fixed opposing input tape measures what the two agents could do against the same recorded response. A fresh human match would also measure how the person adapts.

Across 23 community fights with distinct recorded opposing player IDs, the frozen model gained 78 net HP per 160-frame branch beginning at a first hit, with a 95% fight-bootstrap interval of +7 to +148. At exchange starts outside combos it gained 5 HP, with an interval of −50 to +48. These comparisons used 182 and 184 paired draws respectively, at the calibrated planning budget. The tester’s two sessions gave +32 HP after first hits across 876 paired draws, with an interval of +12 to +54. The direct route trial allows the entire simulated continuation against a defender holding back. These shorter branches give the opponent its recorded inputs and include damage returned to Ayu. [Community branches](../tmp/round32/community-summary.json) · [Tester combo starts](../tmp/round32/tester-first-summary.json)

The rebuilt Linux client completed a full match in fast mode and a full match on its normal clock with the frozen file. Under concurrent compute load the normal-clock client completed or settled 15 of 51 route requests, choosing a route 13 times. It dropped 36 for lateness. Summed across the two tester logs, the older builds dropped zero for lateness in 1,954 requests. The finite-budget full-match panel tests performance when Ayu has less compute per route than in the main benchmark. The measured machine and the reproducible frame-cost limit describe different deployment conditions.

## Staging decision

Both builds played the same three-match sets on each seed. For each comparison below, the HP interval is a paired 95% bootstrap interval over seed groups on its fixed roster. Net HP is cumulative damage dealt minus taken over a full match.

| Confirmation panel | Matches per build | Round 25 wins | Round 32 wins | Change in net HP per match | 95% interval |
|---|---:|---:|---:|---:|---:|
| Frequent challengers | 72 | 48 | 60 | +3,823 | +1,423 to +6,078 |
| Ten ordinary opponents | 360 | 314 | 339 | +1,881 | +1,122 to +2,676 |
| Nine additional characters | 216 | 200 | 208 | +2,024 | +1,118 to +2,854 |
| Finite budget, challengers | 24 | 15 | 21 | +6,966 | +2,624 to +11,050 |
| Finite budget, ordinary opponents | 72 | 67 | 67 | +1,883 | +737 to +2,752 |

Round 32 gained net HP on eight of ten ordinary opponents and six of nine additional characters. All four characters omitted from the new route mining improved in mean net HP. Together they went from 131/144 to 138/144 wins, with an estimated +1,208 HP and an interval from −365 to +3,083. Kano and Nanase lost margin in the main panel. Mai, Minagi and Misaki lost margin in the second roster. The three primary panel win-rate differences also had positive paired lower bounds. [All matchups, intervals and gate checks](../tmp/round32/verification.json)

For a direct read on HP lost where wins approach the ceiling, we replayed the first listed seed of each independent roster with extra HP accounting on every frame. All 126 match records reproduced their original wins, net HP, inputs counted and frame totals exactly. Across the 30 ordinary-opponent matches per build in that sample, Ayu lost 10,583 HP per full match with round 25 and 9,148 with round 32. On the nine additional characters (27 per build) the figures were 8,112 and 7,998. On this seed’s six challenger matches per build, Ayu took more damage with round 32, 19,468 versus 17,319. The full 12-seed challenger result is in the table above. [Paired HP audit](../tmp/round32/hp-lost/sample.json)

On the main independent panel the selected agent made 1.95 presses/s overall and 1.65 while hit or guarding. On the second roster those rates were 1.94 and 1.51. One individual matchup, Nayuki, reached 2.285 defensive presses/s against the 2.2 aggregate target. The finite-budget panel went from 82/96 to 88/96 wins overall, with a tie in ordinary-opponent wins. The 11-frame observation delay is preserved.

The improvement repeated outside development and clears the staging gate. The clearest playing gain is converting an existing opening. The fixed-input branches outside combos averaged −3 HP on the tester tapes (95% interval −10 to +5) and +5 HP on the separate community sample. Fresh matches against people will measure the effect on live win rate and adaptation. [Tester exchanges](../tmp/round32/tester-exchange-summary.json)

The Windows x64 bundle contains the frozen checkpoint and a matching game executable. The Windows game played a full match against Mishio under Wine's desktop renderer, won 2–0, chose a route in 65 of 83 requests and logged a clean exit. A separate 600-frame desktop run entered the fight and exited normally at its frame limit. Wine's optional forced-offscreen test hit an assertion in vkd3d during renderer initialization. Linux completed both normal-clock and fast-mode matches. A rebuild from the source replay archive reproduced all 52 tensors and 78 checked gameplay settings. The native test suites passed and the Python suite reported 238 tests with one skip. [Rebuild check](../tmp/round32/rebuild/result.json)

## First live staging session, November 29

All 16 fight headers in session `20261129-205704-89b3` identify P1 as `Ayu round32-recovery-context` and P2 as human. The client briefly selected round 28 in the menu before loading round 32. All 16 fights replayed to their recorded results, with matching action, position, HP and RF checks. Ayu won **10/16 matches and 21/36 rounds**. The earlier tester sessions yielded 7/16 matches with round 28 and 7/12 with round 25. The roster and number of games per character varied across sessions.

| Human character | Ayu match record | Ayu round record |
|---|---:|---:|
| Mishio | 1–2 | 2–5 |
| Nagamori | 0–2 | 0–4 |
| Sayuri | 1–1 | 3–2 |
| Kano | 2–1 | 4–3 |
| Ikumi | 2–0 | 4–1 |
| EX Nanase | 2–0 | 4–0 |
| Shiori | 1–0 | 2–0 |
| Mizuka B | 1–0 | 2–0 |

The game’s combo counter registered 157 Ayu sequences, including single hits. They averaged **1,941 HP**, up from 1,492 over 221 sequences with round 28 and 1,478 over 169 with round 25. Restricting rounds 28 and 32 to the five common characters gives 1,500 and 2,027 HP respectively, still with different matchup weights. On 256 sampled hit positions from the new session, the two planners received identical recorded blind inputs on game copies, with a defender holding back and a 7,700-unit budget. Round 32 gained 302 HP per hit over round 25 (95% interval +241 to +360 resampling whole fights). It improved 137 positions, tied 103 and lost damage on 16. The actual client chose a route on 1,004 of 1,159 requests. It settled 855 plans using the options evaluated by the deadline and dropped zero for lateness. [Paired route results](../tmp/tester1129/route-summary.json)

Mishio and Nagamori together started 81 combo sequences to Ayu’s 29. Against Nagamori alone, Ayu averaged 3,113 HP on contact, but started only seven sequences in four rounds while Nagamori started 29. Sequences beginning with Ayu attacking in the air accounted for 28,444 HP lost against Mishio and 20,780 against Nagamori. Those exchange totals do not say whether Ayu created a blockstring or arrived in time for wake-up. Counting those opportunities directly identifies underused pressure and okizeme as the next training target. [Opportunity counts and timing trials](round33.md) A head-to-head human comparison on a fixed roster would measure how much of the observed win-rate change carries across sessions.

Ayu entered air recovery 78 times, compared with 18 in the round 28 session. On live frames her attack-button rate was 1.78/s overall and 1.61/s while hit or guarding. Against Ikumi the rates reached 2.21/s and 2.61/s, above the respective targets of 2.1 and 2.2. A successful escape or damage prevented requires a separate comparison. [Live match measurements](../tmp/tester1129/metrics.txt)

## Reproducing the selected build

Set `BASE` to the original round 25 file, `ARCHIVE` to the community archive directory, `DATA` to the EFZ game data and `OUT` to a new output directory. Run from the checkout with the rebuilt headless library and the training Python environment. The actor is constructed from the round 25 weights and cue coefficients. A new PPO optimization run is unnecessary for this experiment.

```sh
mkdir -p "$OUT"
export OUT PYTHONPATH=python:runs/human-ayu
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
python runs/human-ayu/route_context32.py --base "$BASE" --archive "$ARCHIVE" \
    --expand --out "$OUT/round32-context.efzagent"
python runs/human-ayu/recovery32.py --base "$BASE" --out "$OUT/recover" --variant recover
python - <<'PY'
from os import environ
from pathlib import Path
from efz_env.export import export_agent

out = Path(environ["OUT"])
name = "round32-recovery-context"
export_agent(out / "recover/checkpoint/model.zip", out / (name + ".efzagent"),
             name="Ayu", version=name, parts_from=out / "round32-context.efzagent")
PY
for stage in independent roster timed; do
    python runs/human-ayu/league30.py --stage "$stage" --data "$DATA" \
        --agent "$BASE" --out "$OUT/$stage/base"
    python runs/human-ayu/league30.py --stage "$stage" --data "$DATA" \
        --agent "$OUT/round32-recovery-context.efzagent" --out "$OUT/$stage/recovery-context"
    python runs/human-ayu/league30_report.py "$OUT/$stage" "$stage" recovery-context
done
```

The exporter writes a timestamp and a source-model archive digest. To compare a rebuild with the frozen checkpoint, compare its play tensors and module options. Training can continue from an unpacked `model.zip` using the frozen `.efzagent` as `parts_from` when exporting.
