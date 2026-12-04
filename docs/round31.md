# Round 31 ground-attack experiment

**Hold round 31.** The model that learned which ground attack to use stayed within the human input-rate limit. Against the four omitted characters, it tied round 25 in wins and lost 360 net HP per match. Neither candidate passed the screen.

The round 30 transfer test exposed a specific failure. All four characters added at confirmation reduced Ayu's net HP. This experiment withholds those four from a new source of training, then asks whether learning to land ground attacks carries over to them. Each candidate starts from the frozen round 30s actor. [Round 30 transfer results](round30.md)

## Training data

The replay loader draws up to 24 completed, in-sync Ayu records per opposing character with seed 3131. It excludes Ikumi, Makoto, Mayu and Nayuki B. The 432 source records cover 19 other characters. For a training example:

- Ayu was grounded and free in both her current state and her view 11 frames earlier. The opponent was within 200 pixels in the delayed view. At the decision there was no active Ayu combo and the opponent was outside hitstun.
- The player pressed an attack button and Ayu entered a grounded character move on the next frame. The first HP change in the following 64 frames favored Ayu, and she stayed grounded through that change. This label can include chip or damage from an object that was already active.
- Each replay supplies at most 16 such presses, plus up to 64 randomly selected live states where the learner is penalized for changing the parent policy. The network sees only the delayed state and its own last 16 inputs. The future HP is used to select training examples.

The learner updates the final action layer for 180 Adam steps at a learning rate of 0.00008. The features, critic and native planners come from 30s. There were 1,208 labeled attacks and 27,648 states used to limit changes to other decisions.

One model learns the entire action, including the decision to press. A second learns the choice conditional on a press and is penalized for changing the parent's probability of pressing at the example states. This control was added when the first model almost doubled its button probability on uniformly sampled replay frames, before examining the full-match scores.

## Replay check on omitted characters

A separate 96-replay sample against the four omitted characters supplied 237 successful ground attacks and 6,144 other live positions. Given that the human pressed, the parent ranked the recorded attack first 43.9% of the time, the unconditional model 51.1%, and the conditional model 53.2%. On the broader position sample, the probability assigned to any attack button was 6.1%, 11.1% and 6.3%, respectively. These measure agreement with the recorded attacks and the actor's probability distribution, before any native planner chooses an input. [Replay likelihood and button probabilities](../tmp/round31/heldout.json)

## Full-match screen

Both models, the parent and round 25 play three-match sets with seeds 4301–4303. The roster comprises Mishio and Nagamori at 85% challenge, ordinary Sayuri and Kano, and the four characters omitted from replay training. Opponents use generation 17, except Nagamori who uses generation 1. Each build plays 72 full matches. The underlying ancestors of these models have prior league experience. The four omissions apply specifically to the replay training in this round.

Advance a candidate to independent confirmation only if it gains net HP against both the parent and round 25 on the omitted group and the full transfer group, at least ties both in transfer wins, and meets the established overall and defending press-rate limits. Both builds use the same screen. [Recorded screen criteria](../tmp/round31/design.txt)

## Screen results

| Build | Challenge wins /18 | Transfer wins /54 | Omitted-character wins /36 | Transfer net HP change vs 25 | Omitted net HP change vs 25 | Presses/s overall / defending |
|---|---:|---:|---:|---:|---:|---:|
| Round 25 reference | 13 | 44 | 29 | 0 | 0 | 1.64 / 0.74 |
| Round 30s parent | 7 | 45 | 28 | +713 | −1,505 | 1.55 / 0.64 |
| Round 31g, entire action | 11 | 45 | 33 | −1,033 | −165 | 2.44 / 1.84 |
| Round 31c, attack choice | 9 | 46 | 29 | +538 | −360 | 1.60 / 0.66 |

Round 31g exceeded the 2.1 overall press-rate limit. Round 31c matched more of the successful human attack choices and stayed within the rate limit. It gained two transfer wins over round 25, both against Kano. Its four omitted-character matchups split on HP: gains against Ikumi and Nayuki B, losses against Makoto and Mayu. It won exactly as many games as round 25 against each of those four. Across all eight opponents it won 55/72 to round 25's 57/72. The distinction between choosing a productive attack and recognizing when to start one remains important. The replay training explicitly selected frames on which a human already chose to press.

The 288 complete screen matches rejected both candidates under the stated criteria. Neither advanced to confirmation. [Parent results](../tmp/round31/parent-result.json) · [Entire-action results](../tmp/round31/ground-result.json) · [Conditional-attack results](../tmp/round31/conditional-result.json)

## Reproduction

Use the training Python environment and set `DATA` to the EFZ installation, `ARCHIVE` to the replay archive and `BASE` to the round 25 file.

```bash
export PYTHONPATH=python OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
PY=.venv-llm/bin/python
OUT=tmp/rebuild31
PARENT=tmp/round30/sharp/ayu-round30s.efzagent
mkdir -p "$OUT"
"$PY" runs/human-ayu/replay_ground31.py --dataset "$ARCHIVE/datasets/ayu" --agent "$PARENT" --out "$OUT/ground"
"$PY" runs/human-ayu/replay_ground31.py --dataset "$ARCHIVE/datasets/ayu" --agent "$PARENT" --conditional --out "$OUT/conditional"
"$PY" runs/human-ayu/league30.py --data "$DATA" --stage ground --agent "$BASE" --out "$OUT/screen/base"
"$PY" runs/human-ayu/league30.py --data "$DATA" --stage ground --agent "$PARENT" --out "$OUT/screen/parent"
"$PY" runs/human-ayu/league30.py --data "$DATA" --stage ground --agent "$OUT/ground/ayu-round31g.efzagent" --out "$OUT/screen/ground"
"$PY" runs/human-ayu/league30.py --data "$DATA" --stage ground --agent "$OUT/conditional/ayu-round31c.efzagent" --out "$OUT/screen/conditional"
"$PY" runs/human-ayu/league30_report.py "$OUT/screen" ground conditional
```
