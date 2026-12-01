# Round 34 · Earning and converting pressure

## Playing through the defender’s response

Round 33’s fixed standing B often touched the opponent on wake-up. The open question was whether Ayu could earn the knockdown and win the exchange after that touch. This experiment starts earlier, on the second confirmed combo hit or the first guarded move. Both sides then play up to 320 frames (five seconds at 64 Hz), or until the round ends.

For each start, the drill restores the game 40 frames before the decision, warms both native agents with the actual recorded inputs, and checks both observations against the recording at the decision. After that point a native agent plays the defender’s character and reacts to the changed game. Ayu retains round 32’s combo and wake-up planners, 11-frame observation delay and a 7,700-unit route budget. The resulting branches measure responses from the native opponent, rather than predicting how the tester would react.

There are ten combo choices. Ayu can leave her ender to the native planner or try one crouching C from a grounded normal within 120 pixels. If she sees the defender lying down, she can leave the setup to the native planner, approach with a low, jump in high, delay a standing B, or approach and crouch-block to bait a reversal. The five setup choices are also available after a guarded opener. A requested sweep can fail to come out. The clock for each character’s rise comes from the previous round’s community observations.

Both selection policies fit on the same 125 round 28 positions from 16 fights. The immediate control ranks choices by HP through the original combo’s end or the first 32 frames after a block. The sequence policy uses net HP through the whole branch and adds bounded credit of 350 HP-equivalent for a close rise, 140 for contact within four frames, 200 for another forced block from a distinct attack, and 300 for a follow-up that hits. It fits separate close and far choices, shrinks each toward the pooled result and accounts for correlation within fights. Both policies retained round 32’s choice in every context.

On the 116 separate round 32 starts, the individual alternatives explain why the timing scripts fell short.

| Intervention against a responsive opponent | Positions | Change from round 32 |
|---|---:|---|
| Try the sweep, then use native okizeme | 61 combo starts | Two additional close rises, two fewer four-frame contacts, −133 net HP per start |
| Use native ender, then walk in low | 61 combo starts | Two additional four-frame contacts, −134 net HP per start |
| Delay standing B after a guarded opener | 55 guarded starts | +8 net HP at 32 frames, −456 net HP at 320 frames or round end |
| Approach and block after a guarded opener | 55 guarded starts | +84 net HP per start on test, after −584 on training |

Only 15 of 61 held-out combo branches reached the native-ender wake-up decision inside the plan’s lifetime. Spending more training on a button selected after that decision would reach a small share of the original openings. The unchanged fitted policies and frozen round 32 also produced identical per-set HP on the 36-match comparison, with 33 wins each.

## Learning the approach from human Ayu

The second experiment learns movement and button timing leading into the opening as well as the follow-up. It sampled 400 in-sync, KO-ended community replay rows. A guarded or damaging opener needed 32 preceding frames without either side in guard, hitstun or knockdown. A successful guard sequence required a distinct subsequent attack that connected or forced another guard before Ayu took damage. A successful combo sequence required the opponent to rise within 100 pixels and Ayu to hit or force guard within 16 frames, before taking damage. An air recovery, interruption or new combo cut off attribution to the previous combo.

For each selected example, training takes 12 frames scattered over the approach and 12 over the end of the sequence. Intermediate movement and frames without a button are represented. The control draws ordinary openings from the same replay and type, using the same number of frames and the same offsets. The sequence actor draws openings that met the conversion condition. Both actors start from round 32, train the last action layer for 220 updates and use the same penalty for drifting from its behavior on ordinary live frames. The inputs contain the 11-frame-delayed observation and Ayu’s 16-frame input history.

The training split contained 224 converted combo examples and 620 converted guarded examples from 278 contributing replay sides, for 20,256 labeled frames in each arm. Validation used 5,064 frames from 65 separate replay sides, split by replay ID. On the same successful human validation frames, mean action negative log-likelihood fell from 0.898 to 0.801 for the control and 0.795 for the sequence actor. Both exported files retained round 32’s modules and all native tensors except the final action weights and bias. The gameplay evidence below determines whether the change helps against an opponent.

## Native match results

Every arm used the same seeds, round 32 planners and client route budget. Each character played two three-game sets. The first panel comprised Mishio, Nagamori, Sayuri, Kano, Ikumi and Mizuka B. The second used fresh seeds, the anti-air challenge for Mishio and Nagamori, and native Misuzu and Shiori. Opponents keep their observations of Ayu between games in each set. Neither panel contains human matches.

| Six-character panel | Wins | Net HP / match | Close rises / min | Four-frame contact | Guarded neutral openers / min | Second attack after an early wake-up block¹ |
|---|---:|---:|---:|---:|---:|---:|
| Frozen round 32 | 36/36 | +12,955 | 2.98 | 72/197 (36.5%) | 2.44 | 32 |
| Matched opening control | 32/36 | +11,541 | 2.55 | 65/197 (33.0%) | 2.29 | 28 |
| Converted sequences | 35/36 | +12,501 | 3.04 | 79/203 (38.9%) | 1.83 | 33 |

¹ A distinct attack that hits or forces an ordinary guard before Ayu takes damage. The first guard must have been within four frames of the rise. The counter credits one continuation per string. The neutral-opener rate requires 48 preceding disengaged frames, matching the earlier human comparison. Full-match event counts use observed live transitions within rounds. Match HP and win counts also include the terminal step.

Selecting human sequences by conversion earned 0.49 more close rises per minute than equal-volume imitation of ordinary openings (paired 95% bootstrap interval +0.09 to +0.89). Against frozen round 32 the gain shrank to 0.06 (−0.31 to +0.44). The new actor gained 959 net HP per match over the matched control (−1,090 to +2,831) and lost 454 against round 32 (−2,222 to +1,260). Its neutral hits rose from 2.56 to 2.80 per minute, while its guarded neutral openers fell by 0.61 (−1.16 to −0.02). Opponents can be hit or can block an opener, so both counts matter. The pilot’s average button rates were 1.97/s overall and 1.76/s while defending. Against Ikumi its defensive rate reached 2.27/s, above the 2.2/s target.

| Anti-air and transfer panel | Wins | Mishio | Nagamori | Misuzu | Shiori | Net HP / match | Close rises / min | Four-frame contact |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Frozen round 32 | 16/24 | 1/6 | 3/6 | 6/6 | 6/6 | +5,355 | 3.19 | 58/140 |
| Matched opening control | 21/24 | 3/6 | 6/6 | 6/6 | 6/6 | +8,149 | 3.26 | 66/141 |
| Converted sequences | 23/24 | 5/6 | 6/6 | 6/6 | 6/6 | +10,547 | 3.27 | 63/146 |

The challenge pilot gained 5,193 net HP per match relative to round 32 (eight-set bootstrap 95% interval −236 to +11,025) and 2,398 relative to the matched control (−849 to +6,094). All seven additional wins over round 32 came against the two anti-air opponents. Its neutral guarded opener rate was 0.60/min beside 0.64 for round 32, and it hit within 16 frames of wake-up 50 times beside 55 for round 32. The extra wins alone cannot establish that its okizeme improved.

## Fresh-seed repeat on the two anti-air opponents

The 11/12 result against Mishio and Nagamori prompted a repeat with four new three-game sets per character. The agents and challenge settings were frozen before the repeat.

| Checkpoint | Mishio | Nagamori | Combined | Net HP / match | Guarded neutral openers / min | Close rises / min | Four-frame contact | Converted early blocks |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Frozen round 32 | 6/12 | 11/12 | 17/24 | +5,670 | 0.69 | 2.79 | 63/142 (44.4%) | 19 |
| Matched opening control | 9/12 | 12/12 | 21/24 | +9,259 | 0.93 | 3.20 | 71/136 (52.2%) | 11 |
| Converted sequences | 9/12 | 8/12 | 17/24 | +4,707 | 1.12 | 2.90 | 55/126 (43.7%) | 6 |

The sequence actor did create more guarded neutral openings than round 32 on the repeat (+0.43/min, paired 95% interval +0.15 to +0.75). Its gain against Mishio was offset by three losses against Nagamori. It lost 963 net HP per match relative to round 32 (−4,423 to +2,266) and 4,552 relative to the matched control (−8,775 to −280). Earlier contact, sustained pressure after an early block, and the original win gain did not repeat together.

To investigate the original gain, the first 12 anti-air matches for each of round 32 and the sequence actor were rerun with per-round observation traces. Every match result, HP margin and input count reproduced. The existing exchange classifier assigns damage to the situation preceding the first hit. Per match it attributed +334 HP of the difference to Ayu’s own okizeme and +1,479 to her own pressure. Larger differences arose after she had been guarding (+2,574) and when both fighters had been airborne (+2,370). This descriptive accounting covers classified exchanges and cannot isolate a causal effect of training any one tactic.

**Keep round 32 in staging.** The ordinary-opening control is worth retaining as a comparator. It did best on the repeat and lost four of the 36 standard matches that round 32 won. The next experiment can start from an actual guarded wake-up and train the second action against several responding defenders from that identical state. The repeat’s six conversions from early blocks give that drill a concrete failure to reproduce. Both pilots are experimental files and have yet to be played by the tester.

## Reproduction

From the checkout, activate the training Python environment, set `DATA` to the EFZ install, `ARCHIVE` to the community `datasets/ayu` directory and `BASE` to the round 32 agent. `START` is the directory containing the model and config unpacked from that same agent. `CLOCK` is round 33’s community wake-up and guard timing JSON. The following commands use this checkout’s verified recordings and a fresh output directory.

```sh
export PYTHONPATH=python:runs/human-ayu OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
R=runs/human-ayu
mkdir -p "$OUT"
python "$R/sequence34.py" --data "$DATA" --agent "$BASE" --clock "$CLOCK" \
    --session tmp/tester1128/20261128-173830-bfdc --recordings tmp/tester1128/recordings \
    --generation exploiter --out "$OUT/fit"
python "$R/sequence34.py" --data "$DATA" --agent "$BASE" --clock "$CLOCK" \
    --session tmp/tester1129/20261129-205704-89b3 --recordings tmp/tester1129/recordings \
    --generation exploiter17 --out "$OUT/test"
python "$R/sequence_fit34.py" --train "$OUT/fit" --test "$OUT/test" --out "$OUT/models.json"
python "$R/sequence_matches34.py" --data "$DATA" --agent "$BASE" --clock "$CLOCK" \
    --fit "$OUT/models.json" --out "$OUT/options"
python "$R/sequence_demos34.py" --archive "$ARCHIVE" --agent "$BASE" --start "$START" \
    --out "$OUT/demos"
CHECKPOINTS=("$OUT/demos/immediate/pilot.efzagent" "$OUT/demos/sequence/pilot.efzagent")
python "$R/sequence_matches34.py" --data "$DATA" --agent "$BASE" --clock "$CLOCK" \
    --checkpoints "${CHECKPOINTS[@]}" --seed 34531 --out "$OUT/main"
python "$R/sequence_matches34.py" --data "$DATA" --agent "$BASE" --clock "$CLOCK" \
    --checkpoints "${CHECKPOINTS[@]}" --seed 34891 --generation exploiter19 --anti-air \
    --chars mishio nagamori misuzu shiori --out "$OUT/challenge"
python "$R/sequence_matches34.py" --data "$DATA" --agent "$BASE" --clock "$CLOCK" \
    --checkpoints "${CHECKPOINTS[@]}" --seed 35041 --generation exploiter19 --anti-air \
    --chars mishio nagamori --sets 4 --out "$OUT/repeat"
python "$R/sequence_matches34.py" --data "$DATA" --agent "$BASE" --clock "$CLOCK" \
    --checkpoints "${CHECKPOINTS[@]}" --methods native sequence --seed 34891 \
    --generation exploiter19 --anti-air --chars mishio nagamori --trace --out "$OUT/traces"
for panel in options main challenge repeat; do
    python "$R/sequence_report34.py" --matches "$OUT/$panel" --out "$OUT/$panel.json"
done
```
