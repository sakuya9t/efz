# A rules opponent for the EFZ training league

`runs/human-ayu/rule_cpu.py` adapts the decision loop from AI Girls Battle
(`crates/sim/src/cpu.rs`, `script.rs`, `spacing.rs` and `defence.rs`). It runs in
the Python training and evaluation tools. The game's CPU levels 1–4 remain
available for comparison.

## Play and train

Use the [headless build](headless.md) and set `EFZ_DIR` to an EFZ installation.
From the repository root, with the training Python environment active, try

```sh
python runs/human-ayu/evaluate.py --p1 rules --p2 cpu --level 4 \
    --chars ikumi kano --matches 16 --seed 37
python runs/human-ayu/evaluate.py --p1 "$MODEL" --p2 rules-guard --p2-delay 4 \
    --chars ikumi random --matches 24 --minutes 6 --seed 37
```

Either side can be `rules` (random aggression per match), `rules-rush` (more
dashes, throws and pressure on block) or `rules-guard` (more pauses and
shorter strings on block). The evaluator defaults to 11 frames of observation
delay for rules, adjustable with `--p1-delay` and `--p2-delay`. A fixed seed
repeats the decisions for each slot and match.

For character-specific play, reuse the local `framedata.json` and `motions.json`
from the league. To generate them on a fresh checkout run

```sh
python runs/human-ayu/framedata.py
python runs/human-ayu/motions.py
python runs/human-ayu/motions.py --add wake meaty pokes objects antiair
```

The first two commands replace the corresponding local tables. With an existing
motions table use just the last command to add missing probes. Without the tables
the opponent uses estimates for common normals and chains. The frame table adds
threat height, reach and recovery timing. A character with probed pokes uses
measured ranges and cancels, plus any available wake-up, recoil guard, object
and anti-air probes. The anti-air table was measured against Ayu's jump arcs.
It is an approximation for other jumpers.

For a short training run set `CLONE` to the Ikumi imitation checkpoint
`ikumi/agent/bc-d11.zip` and use a fresh output directory.

```sh
python runs/human-ayu/finetune.py --char ikumi --start "$CLONE" --prior "$CLONE" \
    --delay 11 --rules-delay 4 --level 4 --cpu-share 0 --vs-share .5 \
    --vs rules:kano rules-rush:ayu rules-guard:sayuri rules:ikumi \
    --envs 16 --n-steps 512 --chunk 262144 --budget 262144 --minutes 2 \
    --eval 1 --eval-workers 2 --torch-threads 3 --seed 19 --out tmp/trial-rules
```

Eight slots use the rules opponents and eight play the learner's mirror
opponents. Model paths and rules can share the same `--vs` list and PFSP.
`--vs-share` is a fraction of the slots left after `--cpu-share`. A separate
`--rules-delay` is optional and uses the trainer's existing observation buffer
(0 through `--delay`, default `--delay`). The same delay applies in the
trainer's evaluations. Zero lets a training opponent respond to the current
frame. The learner retains its own delay.

## What the opponent does

The rules read one player's normal observation and issue one of EFZ's 45
relative actions per frame. They have no access to the opponent's inputs,
game snapshots or future frames. Explicit league advantages such as
`--vs-rg` or `--vs-extra` still apply separately if requested.

- A hit interrupts a plan. During stun the player can attempt an air recovery,
  guard on wake-up or buffer a reversal at the measured time. Specials take
  their directional inputs one frame at a time.
- A normal advances its chain on observed contact. The player checks reach
  after pushback, can stop on block, and breaks off against a recoil guard.
  Repeated blocks make it more likely to walk in for a throw.
- Free decisions consider jumps, projectiles, attack range, the estimated
  recovery window and knockdowns before returning to movement and pokes.
  Each round clears queued inputs. Each match starts with fresh reads.
- Character-specific tactics come from EFZ's probes. The Rust character
  packages, partner actions, economy and game-specific combo routes stay in
  AI Girls Battle. The short EFZ chains do not need a trained policy or a
  planner. `--vs-assist` applies to model opponents only.

## Initial measurements

Against [Ikumi](ikumi.md)'s `league3-s1/best.zip` policy with no planners,
each opponent played the same 24 randomly drawn characters (seed 37,
six-minute limit, normal damage, no advantages). Results are from **Ikumi's**
side. HP is the fraction of a bar lost per round.

| Opponent | Ikumi wins | Losses | Timeouts | Ikumi HP lost | Opponent HP lost |
|---|---:|---:|---:|---:|---:|
| Game CPU 4 | 14 | 8 | 2 | 80.5% | 82.7% |
| rules, 11 frames | 23 | 1 | 0 | 64.1% | 98.6% |
| rules, 4 frames | 17 | 6 | 1 | 72.7% | 90.2% |
| rules, 0 frames | 8 | 15 | 1 | 89.9% | 72.7% |

The fast setting makes a demanding drill. At equal 11-frame delay this
checkpoint usually wins. Keep the CPU and frozen agents in the evaluation
panel to track whether training transfers.

### Transfer after short training

Both arms started from the same 11-frame Ikumi clone, used the probes above
and kept half the slots for the same mirror pool. The other half played Kano,
Ayu, Sayuri and Ikumi equally often. The rules arm used the command above.
The control used `--cpu-share .5 --cpu-focus kano:.25 ayu:.25 sayuri:.25 ikumi:.25`
in place of the rules and `--vs` options. Each arm used seed 19. Both trained
on the dense HP reward. The two-minute training limit truncated 31 of 32
completed episodes in the control and all 32 in the rules arm.

I evaluated each final `model.zip` against two frozen model opponents outside
the training pool, Mishio and Mayu's `exploiter18/model.zip`, each for 16
matches (seed 53, five minutes). I used the final model because the one-match
in-training evaluations are too small to select a checkpoint. The earlier
131,072-step pilot used 32 environments and 256-step rollouts. Its chunk ended
before any match finished, so the policy learned from partial fights. The
262,144-step runs started afresh with the settings above.

| Training steps | Training opponent | Wins | Losses | Timeouts | Opponent HP lost | Ikumi HP lost |
|---:|---|---:|---:|---:|---:|---:|
| 131,072 | CPU 4 | 5 | 25 | 2 | 65.8% | 91.3% |
| 131,072 | Rules | 11 | 15 | 6 | 77.6% | 86.3% |
| 262,144 | CPU 4 | 10 | 19 | 3 | 77.6% | 90.4% |
| 262,144 | Rules | 8 | 15 | 9 | 79.0% | 85.5% |

Because the timeout counts differed, I replayed the **262,144-step**
checkpoints against the same two models at seed 71 with 32 matches each and
an eight-minute limit. No matches timed out.

| Training opponent | Wins vs Mishio | Wins vs Mayu | Total wins | Opponent HP lost | Ikumi HP lost |
|---|---:|---:|---:|---:|---:|
| CPU 4 | 14/32 | 6/32 | 20/64 | 79.6% | 88.8% |
| Rules | 14/32 | 8/32 | 22/64 | 81.8% | 86.5% |

To reproduce the longer evaluation set `MODEL` to either run's `model.zip`
and `LEAGUE` to the directory holding the two characters' training runs.

```sh
for c in mishio mayu; do
    python runs/human-ayu/evaluate.py --chars ikumi "$c" --p1 "$MODEL" \
        --p2 "$LEAGUE/$c/exploiter18/model.zip" --seed 71 --matches 32 --minutes 8
done
```

This is one training seed and two test opponents. The HP results favour the
rules mix, but two wins in 64 are too small a difference to establish a
general improvement. The longer test also changed the seed and batch size,
so it cannot isolate the effect of the time limit. Use rules for variety and
keep comparing on opponents outside the training pool.
