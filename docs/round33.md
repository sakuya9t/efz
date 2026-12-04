# Round 33 experiments on Ayu’s pressure and okizeme

## Where round 32 loses the opportunity

All 16 November 29 staging matches replayed frame for frame. The comparison sample comprises 64 in-sync community Ayu games, drawn at four games per tester fight with the same opposing character. It measures human Ayu play across different players. The skill of the opponents and their defensive habits can differ between samples.

| Per live minute unless otherwise specified | Round 32 vs tester | Community Ayu |
|---|---:|---:|
| Guarded opener after 48 frames with neither fighter down, guarding or in hitstun | 1.19 | 1.60 |
| Guard runs with a measurable attacker recovery | 4.18 | 7.68 |
| Opponent rises from knockdown | 1.92 | 3.29 |
| Ayu within 100 pixels when the opponent rises | 49/66 (74%) | 497/528 (94%) |
| Ayu hits or forces guard within 4 frames of the rise, before taking damage | 19/66 (29%) | 208/528 (39%) |
| Same, within 16 frames | 32/66 (48%) | 335/528 (63%) |
| Ayu hits or forces another guard within 64 frames after a guard run with even or positive frame advantage | 67/96 (70%) | 574/877 (65%) |

The rise is the defender’s first observed frame outside the common wake-up action. A reversal can extend invulnerability beyond that frame. Contact uses actual guard transitions and HP loss. A jump button, a landing, or an attack animation alone cannot establish contact. In this session 38 knockdowns had a nearby Ayu landing. The nearest landing fell more than four frames before the rise in 20 cases, within four frames either way in 13, and more than four frames after in five. A jump-in can connect before Ayu lands.

The client asked for an okizeme plan 66 times. It finished 47 plans, chose Ayu’s own play 12 times and played 35 plans, including two waits. All 19 dropped plans carried the “opponent up too soon” outcome. None recorded a compute deadline miss. The native planner waits for outstanding combo work and requires at least 24 frames of predicted lead after its queued inputs. The logs do not identify which pending work delayed each request. The route selector in this checkpoint ranks by immediate combo damage with zero bonus for a knockdown ending.

Round 25 already paid for guarded contact and hitting after a guard, with extra weight in the corner. Round 24 had trained against opponents that apply pressure. Neither objective distinguishes an attack arriving as the opponent rises from an otherwise identical attack arriving late. [Prior pressure experiments](training-v2-log.md#round-24-judged)

## A test of timing

For each opportunity, restore the exact state and continue both recorded control streams as the reference. The original lane is checked against the recorded observation every frame until the round ends. Alternative branches use the same opponent controls. Ayu tries a walking low, standing B or jumping B, each at the predicted timing or six frames either side. The jumping variants shift takeoff and the button together. The defender-specific wake-up clock is the median from the community sample. The choices can use only information visible with the 11-frame observation delay.

Fit one choice per situation on all 16 older round 28 games. Score net HP over 96 frames, plus 300 for the first timely hit, 180 for a guard, and 250 for a new close knockdown. The latter bonuses are experimental HP-equivalent weights. Retain the original play unless the mean gain is greater than one training-fight standard error. Score the locked choices on all 16 round 32 games. Recorded inputs resume after each short intervention, so a changed opening can receive the wrong recorded follow-up.

| Opportunity | Training / separate test | Result |
|---|---:|---|
| Close neutral | 86 / 88 | The original play ranked first in training. |
| Start of a guard run | 221 / 149 | An earlier standing B gained 7.8 score units with a 19.9 standard error. The selection kept the original play. Forcing B in the test raised contacts from 101 to 105 and first punishments from 11 to 20. |
| Defender lying down | 94 / 66 | The fitted option walked forward and pressed B five frames before predicted wake-up. Contact within four frames rose from 19 to 38, hits within 16 frames from 11 to 14, and forced guards from 21 to 31. Net HP per opportunity fell from +112 to +88. The paired 95% interval for the difference was −89 to +37 HP, resampling entire test fights. |

Shifting the original wake-up input sequence six frames earlier rescued six missed contacts and lost 12 existing contacts within the 16-frame window. Shifting later rescued zero and lost seven. Among the 44 setups with Ayu airborne during the last 32 frames or on the rise, the earlier shift rescued three and lost eight. This measures the entire approach against those recorded defender inputs. It cannot assign an early or late error to all misses.

Against responsive native Mishio, Nagamori, Sayuri and Kano, each version played two three-match sets per character with the same seeds and the 7,700-unit route budget. Both won 22/24. The timed option raised four-frame contact from 43/133 to 89/127 and 16-frame contact from 85/133 to 101/127. Both earned 3.55 wake-ups per minute. The candidate gained 1,480 net HP per match with a paired 95% interval of −1,521 to +4,944 across eight complete sets. Nagamori went from 5/6 to 6/6 and Sayuri from 5/6 to 4/6. The fixed standing B establishes that timing is trainable. It supplies only one answer to an opponent who learns the setup.

## Training Ayu’s own follow-up

The opt-in PPO objective `--focus initiative` pays for a clean hit within four frames of an opposing wake-up. An ordinary guarded opener earns its bonus only when a subsequent distinct attack hits or forces another ordinary guard in the same string, before Ayu takes damage. A converted guard within four frames of wake-up earns double. Each string pays once, the allowed gap since the last block is 48 frames, and the regular damage, match reward and defensive button cost still apply. The objective accepts highs, lows, throws and airborne attacks. The learner sees the same delayed observations as before.

Two 32,768-step pilots started from round 32’s exported actor and critic, with the same seed, opponent profiles, optimiser settings and input delay. One enabled the initiative bonus and the control set its coefficient to zero. The training opponents were Mishio and Nagamori policies with patient guard and wake-up reversal profiles. The actors trained without Ayu’s native planners. Both evaluations restored the same round 32 modules, route pool and route budget.

The shaped run paid 58 events across four PPO rollouts. On fresh seeds the three native checkpoints gave the following results. Each row covers 24 full matches in eight three-game sets.

| Checkpoint | Wins | Net HP / match | Guards forced / minute¹ | Opposing wakes / minute | Contact within 4 frames | Attack presses/s, all / defending |
|---|---:|---:|---:|---:|---:|---:|
| Frozen round 32 | 24 | +12,514 | 8.79 | 3.58 | 44/138 | 2.10 / 1.83 |
| PPO control, zero bonus | 22 | +11,545 | 7.89 | 3.71 | 49/137 | 2.04 / 1.86 |
| PPO with initiative bonus | 23 | +11,554 | 8.43 | 3.62 | 46/130 | 2.04 / 1.76 |

¹ This full-match counter includes every opponent guard run. The human-session comparison above requires a measurable recovery for its guard-run count.

Against the matched training control, the bonus gained 9 HP per match (eight-set bootstrap 95% interval −3,417 to +3,970). Against frozen round 32 it lost 960 (−3,673 to +2,430). The pilot’s loss was against Mishio, also the matchup where its attack rate reached 2.15/s, above the 2.1/s overall target. Its rate while defending stayed below 2.2/s on all four opponents.

**Staging stays on round 32.** The timing drill improved early contact on both human tape and responsive opponents. A single standing B has limited mix-up value, and the short PPO run did not increase timely contact against the matched training control. For the next round, sample from the combo ender or guarded opener and play through the next exchange with a responding defender. Include Ayu’s air and ground setups, a deliberately delayed attack, and a bait for reversals. Judge the resulting close knockdowns, early hit or block, and who wins the follow-up together. This gives credit for creating and using a strong position even when the combo itself extends past the 96-frame replay test.

## Reproduction

Run from the worktree with the headless library built and the project training Python environment active. Set `DATA` to the EFZ install, `ARCHIVE` to the community `datasets/ayu` directory, `BASE` to the frozen round 32 agent, and `START` to the trainable model unpacked from that agent. `NOV28` and `NOV29` are the extracted tester directories, each holding the session subdirectory and its verified `recordings/` exports. Use a new output directory.

```sh
export PYTHONPATH=python:runs/human-ayu OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
R=runs/human-ayu
mkdir -p "$OUT"
python "$R/initiative33.py" --archive "$ARCHIVE" --recordings "$NOV29/recordings" \
    --out "$OUT/counts.json"
for date in 28 29; do
    if [ "$date" = 28 ]; then dir=$NOV28; session=20261128-173830-bfdc
    else dir=$NOV29; session=20261129-205704-89b3; fi
    python "$R/initiative_trials33.py" --data "$DATA" --clock "$OUT/counts.json" \
        --session "$dir/$session" --recordings "$dir/recordings" --out "$OUT/$date.jsonl"
done
python "$R/initiative_fit33.py" --train "$OUT/28.jsonl" --test "$OUT/29.jsonl" --out "$OUT/fit.json"
python "$R/initiative_matches33.py" --agent "$BASE" --model "$OUT/fit.json" \
    --clock "$OUT/counts.json" --data "$DATA" --out "$OUT/timing-matches"
for coef in 0 .02; do
    python "$R/finetune.py" --data "$DATA" --start "$START" --prior "$R/bc-d14.zip" \
        --prior-coef .01 --out "$OUT/ppo-$coef" --focus initiative --focus-coef "$coef" \
        --press-cost .002 --envs 32 --n-steps 256 --chunk 32768 --budget 366116864 \
        --cpu-share 0 --vs-share 1 --vs "$R/mishio/exploiter16/model.zip:mishio" \
        "$R/nagamori/exploiter/model.zip:nagamori" --vs-patient .65 --vs-wake .25 \
        --delay 11 --seed 33 --torch-threads 3 --old '' --eval-old 0 --eval 2 --lr .00001
done
export OUT BASE
python - <<'PY'
import os
from pathlib import Path
from efz_env.export import export_agent

out = Path(os.environ['OUT'])
for coef in ('0', '.02'):
    export_agent(out / f'ppo-{coef}/model.zip', out / f'pilot-{coef}.efzagent',
                 name='Ayu', version=f'pilot-{coef}', parts_from=os.environ['BASE'])
PY
python "$R/initiative_matches33.py" --agent "$OUT/pilot-0.efzagent" \
    --challenger "$OUT/pilot-.02.efzagent" --clock "$OUT/counts.json" \
    --data "$DATA" --seed 33321 --out "$OUT/trained-matches"
```
