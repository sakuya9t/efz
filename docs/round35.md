# Round 35 · Ayu’s second attack after a wake-up block

## What the tester and human replays show

In the November 29 staging session, round 32 forced eight ordinary blocks within four frames of wake-up. Ayu forced another block on **all eight**. Three of the eight led to a clean hit within the next 96 frames before Ayu took damage. Nineteen early contacts across the 66 knockdowns comprised seven hits, eight ordinary blocks and four recoil guards. Only eight opportunities could have benefited directly from changing Ayu’s decision after seeing an ordinary block.

| Recorded Ayu games | Opponent rises | Ayu within 100 px at rise | Contact within 4 frames when close | Contact within 4 frames when far | Second hit or block after an early ordinary block |
|---|---:|---:|---:|---:|---:|
| Round 32 vs tester, 16 games | 66 | 49/66 (74%) | 19/49 (39%) | 0/17 | 8/8 |
| Human Ayu, 64 games matched by opposing character | 528 | 497/528 (94%) | 207/497 (42%) | 1/31 | 45/49 |
| Human Ayu, 600 sampled replay sides | 4,648 | 4,426/4,648 (95%) | 1,711/4,426 (39%) | 6/222 | 374/406 |

The matched human sample uses the same opponent proportions as the tester. Opponent skill, defensive habits and the frequency of knockdowns still differ. In the larger human sample, the second attack hit 45 times and drew 329 ordinary blocks. In 216 of the 374 conversions, that attack had already started by the first decision at which an agent with 11-frame sight could see the opening block. All 374 second contacts occurred after that decision. An agent seeing the block still has time to influence what happens after startup.

The counter follows the first ordinary block on frames 0–4 after the defender leaves the rising state. It credits the first subsequent hit or ordinary block after Ayu changes attack animation or restarts one, within 64 frames and before she takes damage. A second hit from the same move, a trade and a recoil guard have separate outcomes. A guard-height change alone can happen between impacts. The detector checks guard entry, added guard gauge or hitstop, animation rewind and recoil-guard entry. The count uses the visible move and outcome. It cannot identify which hitbox touched when two coexist. The 96-frame clean-hit measure can include a later exchange.

## Changing the second attack against a responding defender

The branch drill reconstructs 56 training and 53 held-out positions. Eight in each split came from tester matches. The others came from 116 natural games played by round 32 or round 34, with separate seeds for training and testing. The branches use the round 34 sequence actor in every position. Both agents warm up on the prior 40 played frames, and both views must match the source recording at the opening block. Ayu plays her 11 already committed inputs in every arm. Starting at the actual block, the defender plays freely or attempts one prescribed response. The drill calibrates guard release on a game copy. A mash, jump or legal invincible reversal can fail to come out under pressure.

Ayu could continue her native play, try one fast normal, crouch-block briefly, or retrieve a human continuation that had hit or forced another block. Retrieval uses the delayed opening move, range, height, corner position, move timing and Ayu’s recent actual inputs. The 600 sampled replay sides supplied 32 usable later-starting hit continuations and 118 guard continuations. The maximum intervention is 24 frames. Both native agents then play out to 144 frames or round end.

Training weighted the four prescribed answers equally within each position and scored net HP with additional credit for a distinct hit or block and a penalty for Ayu getting hurt. The fitted choice used a human guard continuation on the ground and native play in the air. Fitting on freely playing defenders alone retained native play in both situations.

| Held-out defender | Positions | Native conversions | Fitted conversions | Native → fitted clean second hits | Net HP change / position (95% interval) |
|---|---:|---:|---:|---:|---:|
| Free native play | 53 | 49 | 49 | 2 → 4 | +35 (−11 to +94) |
| Hold guard | 53 | 52 | 52 | 10 → 12 | +31 (−27 to +93) |
| Mash crouching A | 53 | 46 | 49 | 27 → 24 | +145 (−37 to +361) |
| Jump back | 53 | 49 | 50 | 29 → 21 | −211 (−371 to −78) |
| Attempt an affordable reversal | 49 | 30 | 36 | 11 → 11 | +169 (−7 to +366) |

Against reversal attempts the fitted sequence reduced actual reversals from 20 to 13 and interruptions from 18 to 12. All six extra conversions were guarded. Against jump-back attempts the new choice gave up eight second hits. The HP intervals resample whole source fights, and the 53 positions come from 34 fights. A defender substituted on a tester position cannot reproduce how the person would react to a changed move.

## Training the timing in a portable actor

Two native actors learned from the same successfully converted sequences in 1,100 randomly sampled community replay sides. One learned the 11 inputs from the actual block until it becomes visible. The other learned the following 11 inputs, starting when it becomes visible. Both used 529 training sequences from 356 replay IDs and 107 validation sequences from 71 separate IDs. Each received 5,819 training frames and the same 160 updates, initial round 34 actor, 11-frame observation delay and penalty for drifting on ordinary live play and wake-ups without the early block.

On the held-out pre-visibility window, action negative log-likelihood fell from 0.814 to 0.679 for the first actor and 0.794 for the second. On the post-visibility window it fell from 0.577 to 0.566 and 0.534 respectively. Comparing the native exports against round 34 found changes only in the final action weights and bias. Both retained all native modules and the 7,700-unit route budget in matches.

## Replaying the round 34 anti-air result

The original string counter recorded 19 converted early blocks for round 32 and six for round 34. Replaying those exact 24 matches per actor reproduced every game’s win, net HP, frame count and attack presses. The revised counter counted **17 conversions from 20 eligible blocks** for round 32 and **five from seven** for round 34. It starts a separate measurement at each eligible wake-up block and checks for a new impact. The old counter required a 48-frame break from earlier guards to open a string, accepted guard-stance changes as contacts, and kept its window open after further blocks.

Both actors won 17/24. Round 34 saw 126 opposing rises to round 32’s 142. It hit within 16 frames of wake-up 57 times to round 32’s 52 on the prior counter. Round 34 had 13 fewer ordinary early blocks on which to attempt a second attack. The gap in raw continuation counts provides little evidence about the best button to press after the first block.

## Six ordinary opponents and two anti-air opponents

Each policy played the same 36 ordinary matches (Mishio, Nagamori, Kano, Sayuri, Ikumi and Mizuka B) and the same 24 anti-air matches. Each denominator below counts early ordinary blocks observed during the matches. Matches in a three-game set share opponent memory.

| Policy | Ordinary wins | Ordinary net HP / match | Ordinary second hit or block | Anti-air wins | Anti-air net HP / match | Anti-air second hit or block |
|---|---:|---:|---:|---:|---:|---:|
| Staged round 32 | 35/36 | +10,941 | 24/26 | 17/24 | +5,670 | 17/20 |
| Round 34 parent | 31/36 | +12,115 | 30/30 | 17/24 | +4,707 | 5/7 |
| Imitate before block visibility | 32/36 | +10,312 | 20/22 | 17/24 | +4,408 | 5/6 |
| Imitate after block visibility | 33/36 | +10,768 | 41/43 | 19/24 | +7,433 | 5/9 |
| Fitted ground follow-up | 33/36 | +11,442 | 36/41 | 18/24 | +6,457 | 8/12 |

On ordinary opponents, the actor trained after block visibility earned 43 eligible blocks and converted four to immediate hits. Staging earned 26 eligible blocks and converted two to immediate hits. On the anti-air opponents each had one immediate hit. The actor won two more anti-air matches and two fewer ordinary matches than staging. Its paired 95% interval for HP gain against staging was −2,095 to +5,706 on the anti-air opponents and −3,212 to +2,402 on ordinary opponents. The fitted ground follow-up changed 228 inputs across the 36 ordinary matches and 92 across the 24 anti-air matches. Aggregate attack rates stayed below 2.1/s overall and 2.2/s on defense for all five policies. Each exceeded the defensive target individually against Ikumi. [Ordinary results by character](../tmp/round35/final/match-vs-r32.json) · [Anti-air results by character](../tmp/round35/final/old-vs-r32.json)

Fresh six-character transfer panel, seeds 35931–35932. The anti-air opponents were Mishio and Nagamori. The four ordinary transfer opponents were Misuzu, Shiori, Mayu and Kaori. The post-visibility actor and the fitted ground follow-up were chosen after the earlier pilots.

| Policy | Anti-air wins | Ordinary transfer wins | Net HP / match | HP gain vs staging (95% interval) | Second hit or block |
|---|---:|---:|---:|---:|---:|
| Staged round 32 | 11/12 | 22/24 | +10,367 | reference | 16/25 |
| Round 34 parent | 7/12 | 22/24 | +6,210 | −6,276 to −2,030 | 28/32 |
| Imitate after block visibility | 9/12 | 22/24 | +7,308 | −5,474 to −778 | 29/33 |
| Fitted ground follow-up | 8/12 | 22/24 | +6,159 | −7,327 to −1,221 | 27/30 |

The actor trained after block visibility gained two anti-air wins over its round 34 parent on these fresh seeds, but staging won two more and earned 3,059 more net HP per match overall. The ground follow-up also lost to staging. Both increased the share of early blocks converted to a second hit or block. [Fresh transfer results](../tmp/round35/final/transfer-vs-r32.json)

## Moving into range earlier

The 17 tester wake-ups that ended outside 100 pixels produced zero contacts even at 16 frames. Their median separation when the defender first lay down was 228 pixels, compared with 50 for the 49 close wake-ups. Ayu was also down herself at that first lying frame in six of the 17 distant cases and one of the 49 close ones. Looking back to the first visible knockdown avoids selecting a move using the future distance. In the November 29 replay branches, 34 of the 66 knockdowns started beyond 100 pixels on that observation. Applying round 33’s walking standing B only in those 34 increased four-frame contacts from seven to 13 and 16-frame contacts from ten to 16. Across all 66, four-frame contact rose from 19 to 25 and mean net HP over 96 frames from +112 to +141 (paired fight-bootstrap change +29, interval −16 to +69). In the older November 28 tapes it raised four-frame contact from 18 to 29 across 94 opportunities. The November 29 breakdown informed the distance rule, so these replay numbers are exploratory.

The new match comparison used round 32 and fresh seeds 35821–35822, with anti-air Mishio and Nagamori and ordinary Kano and Sayuri. The three arms used native play, the timed standing B only beyond 100 pixels on seeing the opponent first lying down, and the same move at every eligible distance. All arms kept the native agents, observation delay and route budget.

| First fresh panel | Wins | Anti-air wins | Ordinary wins | Net HP / match | Contact within 4 frames | Contact within 16 frames | Second hit or block after an early ordinary block |
|---|---:|---:|---:|---:|---:|---:|---:|
| Staged round 32 | 20/24 | 8/12 | 12/12 | +9,200 | 48/141 (34%) | 99/141 | 13/14 |
| Timed standing B beyond 100 px | 24/24 | 12/12 | 12/12 | +13,118 | 60/131 (46%) | 97/131 | 21/26 |
| Timed standing B at every eligible distance | 22/24 | 11/12 | 11/12 | +11,348 | 96/129 (74%) | 104/129 | 46/56 |

The distance rule gained 3,918 net HP per match on this panel (paired 95% interval +231 to +7,884 across eight three-game sets). All four additional wins came against the anti-air opponents. Four-frame contact rose 12 percentage points (+4 to +18). The unconditional move produced the most early contacts and the most ordinary blocks. The distance rule earned more wins despite forcing fewer blocks. [First spacing comparison](../tmp/round35/final/space-vs-base.json)

The independent repeat used three new seeds, a different requested generation, the same two anti-air characters and four ordinary transfer characters. The challenger and staging both played 18 complete three-game sets.

| Spacing repeat, seeds 36041–36043 | Wins | Anti-air wins | Ordinary transfer wins | Net HP / match | Early contact | Clean hits within 4 frames | Ordinary blocks within 4 frames | Recoil guards within 4 frames |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Staged round 32 | 43/54 | 13/18 | 30/36 | +7,532 | 117/279 | 49 | 45 | 23 |
| Timed standing B beyond 100 px | 45/54 | 12/18 | 33/36 | +8,454 | 150/297 | 50 | 73 | 27 |

The candidate gained two wins and 922 net HP per match overall (95% interval −1,595 to +3,781). Ordinary transfer wins rose from 30 to 33. Anti-air wins fell from 13 to 12, with both policies reaching early contact on exactly 44/86 anti-air wake-ups. Across all six characters the early-contact rate rose from 42% to 51% (change +8.6 percentage points, interval −1.3 to +18.5). The ordinary transfer subset gained 12.4 points (+2.6 to +23.5).

Of the 33 additional early contacts, 28 were ordinary blocks, four were recoil guards and one was a clean hit. Widening the window to 16 frames gave **76 clean first hits for each arm**. The increased pressure sometimes paid off later. After an early ordinary block, a distinct second attack hit in eight of the candidate’s 73 opportunities and one of staging’s 45. Aggregate button rates were 1.90/s overall and 1.59/s defending for the candidate. [Independent repeat and matchup intervals](../tmp/round35/final/verify-vs-base.json)

## Staging decision

**Keep `round32-recovery-context` in staging.** The distance rule is the most promising of these experiments. It raised timely contact on both full-match panels and earned extra clean second hits on the independent repeat. Its anti-air win gain disappeared, its net HP interval on the repeat crosses zero, and its additional wake-up touches were mostly blocked. The portable post-block actors and the fitted follow-up also fell short of staging on broad play. These comparisons used simulated opponents. The tester figures refer to the existing round 32 records.

The next training target is the decision **after Ayu walks into range and before she commits to standing B**. Keep the successful approach available, then compare low, delayed attack and reversal bait from that same position. Give the guard sequence credit for the first clean hit and the HP through the defender’s answer. Count additional blocks separately. That directly tests whether Ayu can turn the extra pressure opportunities into openings against defenders who have seen the setup.

## Reproducing the comparisons

Run inside the training Python environment with the headless library built. Set `DATA` to the EFZ install, `ARCHIVE` to the community Ayu dataset, `BASE` to the staged round 32 file, `PARENT` to the round 34 sequence actor, `MODEL` to its training directory, and `OUT` to a new directory. The round 33 clock contains the per-character wake durations and the matched community replay IDs.

```sh
export PYTHONPATH=python:runs/human-ayu OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
R=runs/human-ayu
mkdir -p "$OUT"
python "$R/wake_follow35.py" --archive "$ARCHIVE" --out "$OUT/library.json"
python "$R/wake_openings35.py" --archive "$ARCHIVE" --manifest "$CLOCK"
python "$R/wake_demos35.py" --archive "$ARCHIVE" --start "$MODEL" --agent "$PARENT" --out "$OUT/demos"
```

Generate the four natural datasets with `wake_block35.py --data "$DATA" --agent FILE --out DIR --seed FIRST --seeds COUNT --generation NAME --chars ...`.

| Directory | Actor | First seed | Count per character | Requested generation | Characters |
|---|---|---:|---:|---|---|
| train-records | Round 34 | 35301 | 6 | exploiter | Mishio, Nagamori, Kano, Sayuri |
| test-records | Round 34 | 35401 | 6 | exploiter17 | Mishio, Nagamori, Ikumi, Mizuka B |
| train-r32 | Round 32 | 35501 | 10 | exploiter | Mishio, Nagamori, Kano, Sayuri |
| test-r32 | Round 32 | 35601 | 7 | exploiter17 | Mishio, Nagamori, Ikumi, Mizuka B |

Character arguments use lowercase names including `mizukab`. For each dataset run `wake_trials35.py --records DIR --out RESULT --agent "$PARENT" --data "$DATA" --library "$OUT/library.json" --generation NAME`. Use the same generation for branches as for collection. Also run it with the verified November 28 and 29 recording directories and the corresponding extracted fight directory passed to `--session`. Use `exploiter` for November 28 and `exploiter17` for November 29. A character missing the requested generation uses its native `exploiter` build.

```sh
python "$R/wake_fit35.py" --train "$OUT/fit-live" "$OUT/fit-sim" "$OUT/fit-r32" \
    --test "$OUT/test-live" "$OUT/test-sim" "$OUT/test-r32" --out "$OUT/fit.json"
python "$R/wake_matches35.py" --agent "$PARENT" --library "$OUT/library.json" \
    --data "$DATA" --fit "$OUT/fit.json" --out "$OUT/match-mixed"
python "$R/wake_space35.py" --agent "$BASE" --data "$DATA" --clock "$CLOCK" \
    --library "$OUT/library.json" --approach --out "$OUT/space-approach"
```

For the two native parents and two trained actors use the same match command with their respective files and omit `--fit`. For the anti-air repeat add `--chars mishio nagamori --generation exploiter19 --anti-air --seed 35041 --sets 4`. For the post-block transfer panel use `--chars mishio nagamori misuzu shiori mayu kaori --generation exploiter18 --anti-air --seed 35931 --sets 2`. For the distance controls omit `--approach` for native play, or replace it with `--all-distances` for the unconditional move. On the independent distance repeat use `--chars mishio nagamori misuzu shiori mayu kaori --generation exploiter19 --seed 36041 --sets 3` on the frozen and distance-gated arms. Run `wake_report35.py REFERENCE OTHERS...` on each set of result directories. It checks that all three legs, characters and seeds match. The [branch results](../tmp/round35/final/fit.json) and [training metrics](../tmp/round35/final/demos/metrics.json) retain the counts for each arm.
