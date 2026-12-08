#!/bin/bash
# The network test against EfzRevival 1.02h (tools/nettest.py revival) with EfzModManager
# and CpuCombo loaded in Revival's efz.exe: a netplay match has no CPU, so the mod must
# change nothing in it, and Revival's own sync check (logNet.txt) and the replays of both
# ends say whether it did. Then each run's CpuCombo.log (kept with --keep).
#   scripts/nettest.sh [tools/nettest.py revival's options]
# Environment: EFZ_DIR (required), AGENTS, EFZ_COMPAT as tools/nettest.py's.
set -euo pipefail

mod=$(cd "$(dirname "$0")/.." && pwd)
repo=$(cd "$mod/../.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
"$mod/scripts/stage.sh" "$stage" --set Check=1
status=0
python3 "$repo/tools/nettest.py" revival --mods "$stage" "$@" || status=$?
work=${EFZ_COMPAT:-$HOME/.local/share/efz-decomp/compat2}/net
for f in "$work"/revival-*-mods/game/mods/CpuCombo/CpuCombo.log; do
    [ -f "$f" ] || continue
    echo "--- $f"
    cat "$f"
done
exit $status
