# Round 30 transfer test

**Hold round 30.** On the independent ten-character transfer panel, 30s gained two wins in 240 and improved net HP on three of the ten characters. Round 25 is the community reference. Round 29p gained wins against two jump-in defenders and lost two wins in 36 matches against three other opponents. To test whether training can improve both, this experiment gives the two panels separate votes. [Round 29 results](round29.md)

## Training and selection

Both candidates start from the same native round 29p file. Round 30 continues PPO for 196,608 environment frames at seed 1930. Four of the 16 environments keep the Mishio and Nagamori practice opponents, with either a 15% or 85% chance of challenging a jump. The other twelve play two ordinary opponents per character across EX Nanase, Sayuri, Kano, Mizuka B, Nanase and Mishio. All seven characters use generation 14 in this training stage.

Round 30s tests another explanation for the losses on transfer. Sampling the policy every frame can give a low-probability action many chances to interrupt a good decision. This candidate multiplies the round 29p actor's final weights and biases by 1.12. This preserves the ordering of its proposed actions while increasing the probability of the more likely ones. Both builds use the existing native planners, an 11-frame sight delay and the same action repertoire.

The development panel comprises three seeds, 2101–2103. Each seed plays three matches against each of eight opponents. Mishio and Nagamori challenge 85% of eligible approaches. The six ordinary opponents are EX Nanase, Sayuri, Kano, Nanase, Mizuka B and Kaori. Mishio and the six ordinary opponents use generation 18. Nagamori uses the only available alternative to its training opponent, generation 1. The original round 29p also plays this panel as a reference.

Before examining confirmation outcomes, choose between the two new candidates on development. Require 1.2–2.1 button presses per second overall and at most 2.2 when hit or guarding. Rank eligible builds by the smaller of their two mean net HP gains against round 25, one for the two jump-in opponents, one for the six others. Freeze the selected file before playing its confirmation matches.

## Development results

| Build | Challenge wins, 18 matches | Other wins, 54 matches | Change in net HP per other match vs round 25 |
|---|---:|---:|---:|
| Round 25 | 8 | 42 | Reference |
| Round 25 with the same sampling adjustment | 10 | 46 | +171 |
| Round 29p parent | 10 | 43 | −1,517 |
| Round 30, broader PPO | 10 | 41 | −1,446 |
| Round 30s, adjusted sampling | 15 | 50 | +1,369 |

The PPO run moved the action head by 0.128 in weight norm and exported with a maximum log-probability difference of 0.000046 from PyTorch. On 9,392 sampled observations from the historical tester games, the mean probability of the policy's most likely action was 80.8% for round 29p, 79.2% for the broader PPO model and 83.6% for round 30s. The calibrated native file matched the intended probabilities to within 0.000001. These figures describe the actor when called on the recorded states.

As a separate development control, applying the same scale directly to round 25 yielded 56/72 wins. The unscaled round 29p parent won 53/72, while round 29p with the scale won 65/72. Both changes contributed on this development panel. The scaled round 25 control was excluded from selection.

Round 30s met the development input-rate limits and ranked first. It is the only candidate used for confirmation. Its SHA-256 is `50202424ca26527a0519ee847fe7e0f4f429862519142303795831c49d46c942`. [Frozen selection](../tmp/round30/selection.json)

## What qualifies

Confirmation uses eight fresh seeds, 3201–3208, with three full matches per set. Switch from generation 18 to 19 and add four ordinary opponents, Ikumi, Makoto, Mayu and Nayuki B. Nagamori keeps its single alternative generation. Both agents carry opponent memory between matches within a set. Each build therefore plays 48 challenge matches and 240 transfer matches.

To qualify as broader benchmark progress, the candidate must win more matches on each panel, have a positive lower 95% bound on mean net HP change on each, gain net HP against a majority of the ten transfer characters, and stay within the press-rate limits. Intervals use 20,000 bootstrap samples of whole paired seed groups across the fixed roster. They describe seed variation for these particular opponents. They do not measure differences across human players.

A separate diagnostic uses the 12 completed human fights on November 23 and 16 on November 28. Each fight supplies the middle position in each of eight equal-sized groups of eligible frames, ordered by time. Both players must be alive, the warm-up must stay within one round, and the decision must fall on a live frame with neither combo counter active. After replaying the warm-up exactly, let each native Ayu play for up to 160 frames while the opponent continues the recorded inputs. Use four paired random draws per position. These tapes come from one tester and already informed the earlier work.

## Confirmation result

| Paired panel | Round 25 wins | Round 30s wins | Change in win percentage points, 95% interval | Change in net HP per game, 95% interval |
|---|---:|---:|---:|---:|
| Two frequent jump-in challengers | 21/48 | 29/48 | +16.7 [0.0, +33.3] | +1,374 [−2,565, +5,318] |
| Ten transfer characters | 166/240 | 168/240 | +0.8 [−5.4, +7.5] | +282 [−962, +1,677] |
| Four characters added for confirmation, included above | 60/96 | 59/96 | −1.0 [−11.5, +10.4] | −970 [−2,804, +1,354] |

Only Sayuri, Mizuka B and Kaori gained net HP on transfer. The largest win increase was against Sayuri, from 10/24 to 16/24. All four characters added after development lost margin, including Ikumi and Nayuki B, against whom 30s won more often. The input rate stayed within the limits at 1.47 presses per second overall and 0.58 when hit or guarding. Both net HP intervals crossed zero. The broader gain required for a checkpoint did not reproduce. Keep 30s as a research parent. [Per-character confirmation results](../tmp/round30/confirmation.json)

The five development arms and the two frozen confirmation arms played 936 matches. A separate three-match parity check reproduced round 29's win, HP, duration and press count in every game. The selected file completed a Linux SDL match and the full headless Python suite ran 237 tests with one skip. [Client log](../tmp/round30/client/log/20261128-234519-0bb4/efz.log)

## Historical human positions

Round 30s and round 25 played 896 paired continuations from 224 positions. The tables below give each game equal weight and resample whole games within each session.

| Source | Games favoring 30s | Mean change in net HP per 160-frame exchange | 95% interval |
|---|---:|---:|---:|
| November 23 | 6/12 | −10 | −85 to +63 |
| November 28 | 9/16 | +61 | −6 to +131 |

The later session favors 30s against Mishio and Nagamori, and the earlier session favors 25 against both. The human held the original input tape in these counterfactuals. Neither session establishes how another player would respond to 30s. [Per-session and per-character results](../tmp/round30/human-summary.json)

## Reproduction

Run from the repository root with the training Python environment and installed EFZ game data. Set `DATA` to the game data directory and `BASE` to the round 25 agent file.

```bash
export PYTHONPATH=python OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
PY=.venv-llm/bin/python
OUT=tmp/rebuild30
PARENT=tmp/round29/ppo/ayu-round29p.efzagent
mkdir -p "$OUT"
"$PY" runs/human-ayu/finetune_approach29.py --broad --agent "$PARENT" --data "$DATA" \
  --seed 1930 --updates 48 --out "$OUT/broad"
"$PY" runs/human-ayu/scale_actor30.py --agent "$PARENT" --scale 1.12 --out "$OUT/sharp"
"$PY" runs/human-ayu/league30.py --agent "$BASE" --data "$DATA" --stage dev --out "$OUT/dev/base"
"$PY" runs/human-ayu/league30.py --agent "$OUT/broad/ayu-round30.efzagent" --data "$DATA" \
  --stage dev --out "$OUT/dev/broad"
"$PY" runs/human-ayu/league30.py --agent "$OUT/sharp/ayu-round30s.efzagent" --data "$DATA" \
  --stage dev --out "$OUT/dev/sharp"
"$PY" runs/human-ayu/league30_report.py "$OUT/dev" dev broad
"$PY" runs/human-ayu/league30_report.py "$OUT/dev" dev sharp
```

Run the same league runner with `--stage confirm` for the reference and the selected file, writing to `$OUT/confirm/base` and `$OUT/confirm/$ARM`. Then run `league30_report.py "$OUT/confirm" confirm "$ARM"`. The historical tape comparison uses `human_approach29.py --exchanges --agents "$BASE" "$SELECTED" --data "$DATA" --fight "$FIGHT" --recordings "$RECORDINGS" --out "$RESULT"` for each recorded game.
