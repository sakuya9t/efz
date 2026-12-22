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
`--fast` mode. This costs more simulation time. To enable it for one CPU only,
use a suffix such as `--versions rules+combo:4 stock:4` and omit `--combos`.

```sh
python3 tools/cpu_matrix.py --chars all --mirrors --rounds 1 --seeds 3 -j 6 \
    --combos --combo-dir agents/cpu --out tmp/cpu-matrix/mirrors
```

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
that also submit direct special commands. Incompatible changes to `Exchange` require a new entry point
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
| `win_rates.csv` | CPU vs CPU percentages, or the agent's win percentage by opposing character and CPU version |
| `versions.csv` | Total counts and win percentage for each CPU pairing, P1 perspective in self-play |
| `matrix.csv` | Same statistics per row character and opposing character in both directions |
| `report.md`, `report.html` | Static win tables and interactive matrices |

Win percentages exclude frame caps. Combat totals include capped matches.
HTML differences show row minus column **per match**. Damage counts decreases in
the opponent's HP across rounds. Openings count transitions into the combo
handoff window, including when the original CPU handles the combo. RG counts
entries into recoil guard animations. Routes count planner routes, which can
include multiple routes in one combo. Final HP is in the raw match log.
