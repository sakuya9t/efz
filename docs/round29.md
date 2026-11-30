# Round 29 training checkpoint

Round 29p remains experimental. It won three additional matches on each of two targeted panels and lost two wins across the three transfer characters. This falls short of the broader improvement required for a checkpoint. Keep round 25 as the community reference. [Playable round 29p](../tmp/round29/ppo/ayu-round29p.efzagent)

Round 29 tests the decision before Ayu jumps toward a nearby opponent. In the November 28 human session, Mishio repeatedly caught Ayu's jumping B with close standing B, while Nagamori met it with jumping C. Replaying a retreat before takeoff saved damage against the tester. Substituting it automatically in full matches cost 2,811 net HP per game. [November 28 records and takeoff trials](round28.md#testing-the-takeoff-decision)

## Can the training opponents reproduce the punish?

Both opponents are native combo agents. On an approaching jump the benchmark defender sometimes challenges and otherwise guards until Ayu lands or leaves range. Mishio waits for a close descending opponent and presses standing B. Nagamori jumps toward the approach and presses C in the air. The underlying policy plays between these opportunities. The scripted defender can see current positions. Ayu sees the game 11 frames late.

A signature hit counts when Ayu enters hitstun from jumping B while the opponent is in the specified move. The recorded tester produced 13 such hits in three Mishio games and 16 in four Nagamori games. Calibration used generation 14 and nine complete matches per cell, arranged in three-match sets. Each policy profile faced round 25 on identical seeds, 911–913.

| Defender | Plain policy, signature hits | 15% challenge, signature hits | 85% challenge, signature hits | Round 25 wins vs plain / 85% |
|---|---:|---:|---:|---:|
| Mishio | 2 | 8 | 25 | 9/9 → 5/9 |
| Nagamori | 2 | 1 | 10 | 9/9 → 8/9 |

Both challenge profiles reproduce the specific hits. The Nagamori drill remains easier for Ayu to win than the human matchup.

## Two training runs

**Paired decisions.** We split in-sync community replays by the opposing player's archive ID within each character. We restored positions in which Ayu proposed up-forward after 11 frames without up, the delayed view showed her free and grounded, and the opponent was outside hitstun and within 180 pixels. Each native player warmed up on 48 recorded frames. At the decision, both took control. For each position and challenging or patient opponent, four branches shared a sampling seed. They compared the original jump, removing forward from up for eight frames, guarding then attempting a crouching A, and stepping forward then attempting a crouching B. The last two offer the poke on frame 13 if the delayed view still shows a free Ayu in range. We scored damage dealt minus damage received for 160 frames, extending an ongoing combo to at most 320 frames.

The fitted model estimates the change in net HP for each option from visible state, with separate ridge regressions per character. It learned from 107 positions in 30 replays, against ten defender IDs across the two matchup splits. The held-out decisions covered 41 positions in 13 replays from five defender IDs and used different native opponent policies. In the 14 Mishio positions it always kept the original jump. In the 27 Nagamori positions its choices gained 275 net HP per branch, comprising 88 more HP dealt and 187 less taken. It chose a vertical jump in 36 of 54 Nagamori branches and kept the original jump in 18. Neither ground follow-up was selected there. Replaying the fitted choices against the original human input tapes yielded a mean change of 0 HP over 44 November 28 positions and −90 over 31 November 23 positions, measured through 120 frames.

**Playable policy.** A separate PPO run started from round 25's unpacked actor and critic. It trained for 98,304 environment frames against generation 14 Mishio and Nagamori. Sixteen environments were split evenly between the two characters and four opponent profiles: 85%, 50%, 15% challenge and plain. The learner received damage and match reward and trained its policy without the native planners. The export restored round 25's combo, okizeme, air-throw, rising-defense and raw-special modules for evaluation. This was one pilot seed and 24 updates. The exported actor matched PyTorch to within 0.000039 in log probability and retained 848 routes.

On the recorded tester positions, both native agents played freely after a 48-frame warm-up while the opponent continued the recorded controls. Each position had four paired sampling draws. Round 29p gained 53 net HP on average over 160 frames on November 28 and 105 on November 23. The November 28 result splits by matchup: all four Nagamori games favored 29p and all three Mishio games favored round 25. Both sessions were already used to identify the problem. These comparisons measure the new policy against fixed inputs from that tester.

## Full matches and checkpoint decision

Each build faced the same opponents and seeds. A set comprised three matches with opponent memory carried across them. We held Mishio generation 18 and Nagamori generation 1 out of training. The 85% confirmation used fresh seeds with the weights frozen. The three transfer opponents were ordinary generation 18 agents.

| Full-match panel | Round 25 wins | Fitted takeoff choices | Native round 29p wins | Mean net HP change per game, 29p vs 25 |
|---|---:|---:|---:|---:|
| Mishio and Nagamori, plain and 50% challenge | 35/48 | 32/48 | 38/48 | +625 |
| Same opponents, fresh seeds and 85% challenge | 12/24 | — | 15/24 | +4,797 |
| EX Nanase, Kano and Sayuri | 30/36 | — | 28/36 | +1,316 |

All three additional wins in the first panel came against defenders that sometimes challenged. Against 50% Mishio, the specific jumping-B punish fell from 83 to 56 hits over 12 matches. In the fresh 85% panel, Ayu improved from 3/12 to 5/12 against Mishio and from 9/12 to 10/12 against Nagamori. The corresponding changes in net HP were +6,336 and +3,259 per game. The strongest Mishio still won seven of twelve. Resampling the four shared seed groups gives approximate 95% intervals of +2,046 to +8,579 HP per game and −8 to +38 win percentage points on this panel. Four seeds and one training run leave substantial uncertainty about the size of the gain.

Transfer wins changed from 11 to 9 against EX Nanase, 11 to 12 against Kano and 8 to 7 against Sayuri. On the generation 14 training opponents, round 29p also lost two wins to patient Nagamori while gaining three against patient Mishio. The fitted takeoff model lost all three of its additional games to ordinary Nagamori, despite scoring well on short Nagamori branches. Use the native PPO file as an experimental training parent and retire the fitted selector. The benchmark completed 372 headless matches across calibration, the two target panels and transfer. [Per-opponent results and paired intervals](../tmp/round29/results.txt)

The Linux SDL client completed a match with the exported file. For the human comparison, install it alongside round 25 in `agents/`, choose **VS HUMAN**, and use **F5** to select the P1 build. Ask a different Mishio or Nagamori player to play one three-match set against each build, alternating build order across players. Save the fight records to compare match wins and the damage on Ayu's next exchange after an attempted jump-in. This build starts directly from round 25. Round 28 remains the separate Sayuri test. [Game controls](agents.md)

## Reproduction

The following commands use the training Python environment, installed game data, replay archive and round 25 native file. All paths below are relative to the repository unless supplied through an environment variable.

```bash
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
OUT=tmp/rebuild29
mkdir -p "$OUT/samples"
"$PY" runs/human-ayu/train_approach29.py manifest --archive "$ARCHIVE" --out "$OUT/manifest.json"
for id in $(jq -r '.[].id' "$OUT/manifest.json"); do
  "$PY" runs/human-ayu/train_approach29.py branch --data "$DATA" --agent "$BASE" \
    --manifest "$OUT/manifest.json" --id "$id" --out "$OUT/samples/$id.jsonl"
done
"$PY" runs/human-ayu/train_approach29.py fit --samples "$OUT/samples" --out "$OUT/model.json"
"$PY" runs/human-ayu/finetune_approach29.py --data "$DATA" --agent "$BASE" --out "$OUT/ppo"
"$PY" runs/human-ayu/approach29.py --data "$DATA" --agent "$OUT/ppo/ayu-round29p.efzagent" \
  --char mishio --generation exploiter18 --challenge 0.5 --seed 971 --sets 4
"$PY" runs/human-ayu/human_approach29.py --data "$DATA" --fight "$FIGHT" --recordings "$RECORDINGS" \
  --agents "$BASE" "$OUT/ppo/ayu-round29p.efzagent" --out "$OUT/human.jsonl"
```

Using the round 25 file with `--model "$OUT/model.json"` evaluates the fitted takeoff choices. Omitting both `--model` and `--challenge` plays the supplied native agent against an ordinary native opponent. The full-match runner keeps each player's memory between the three matches in a set.

Calibration used seeds 911–913, the plain and 50% target panel 971–974, transfer 981–984 and confirmation 1101–1104. For per-set reporting, save the JSON lines for one seed per file as `{stage}-{char}-{profile}-{seed}-{arm}.jsonl` beside the fitted model and samples. The stages are `cal`, `test` and `confirm`, profiles are `plain`, `patient` (15%), `mixed` (50%) or `active` (85%), and the arms are `base`, `fit` or `ppo`. Run `approach29_report.py "$OUT"` in the training environment to summarize. The human runner takes one fight JSONL and the directory of reconstructed recording arrays. The exported round 29p file has SHA-256 `a10ff788aa75b765186f4c5d06c27461bbcb4ce952dd5eadc0bd62705fbb7bce`.
