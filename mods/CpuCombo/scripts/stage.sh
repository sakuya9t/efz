#!/bin/bash
# Lays out an EfzModManager install with CpuCombo in it, for the tests (scripts/test.sh,
# scripts/nettest.sh): DEST/dinput.dll (EfzModManager 1.1.0's release), DEST/
# EfzModManager.ini enabling the mod, DEST/mods/CpuCombo/ (CpuCombo.dll, CpuCombo.ini,
# agents/cpu/*.efzagent).
#   scripts/stage.sh DEST [--set Key=Value]... [--off]
#     --set Key=Value  a line of CpuCombo.ini changed (Level=2, Check=1, ...)
#     --off            CpuCombo=0 in EfzModManager.ini: the loader without the mod
# Environment: AGENTS, the agents/cpu files (default ~/dev/efz/tmp/cpu-combos). The DLL
# is build/mingw-x86/CpuCombo.dll (scripts/build.sh), built first if missing; the
# loader's zip is downloaded once into ~/.cache/efz-native and checked by its SHA-256.
set -euo pipefail

mod=$(cd "$(dirname "$0")/.." && pwd)
die() { echo "scripts/stage.sh: $*" >&2; exit 1; }
[ $# -ge 1 ] || die "usage: scripts/stage.sh DEST [--set Key=Value]... [--off]"
dest=$1
shift
sets=() enabled=1
while [ $# -gt 0 ]; do
    case $1 in
        --set) sets+=("$2"); shift 2 ;;
        --off) enabled=0; shift ;;
        *) die "unknown option $1" ;;
    esac
done
agents=${AGENTS:-$HOME/dev/efz/tmp/cpu-combos}
ls "$agents"/*.efzagent >/dev/null 2>&1 || die "no .efzagent files in $agents (AGENTS)"
[ -f "$mod/build/mingw-x86/CpuCombo.dll" ] || "$mod/scripts/build.sh" >/dev/null

cache=$HOME/.cache/efz-native
loader=$cache/EfzModManager-1.1.0.zip
mkdir -p "$cache"
[ -f "$loader" ] ||
    curl -sSL -o "$loader" \
        https://github.com/fishshapedfish/EfzModManager/releases/download/v1.1.0/EfzModManager-1.1.0.zip
[ "$(sha256sum < "$loader" | cut -c1-64)" = "$(cat "$mod/scripts/EfzModManager-1.1.0.sha256")" ] ||
    die "$loader: not the release's zip"

mkdir -p "$dest"
# The zip's names have Windows' separators (EfzModManager-1.1.0\dinput.dll).
python3 -I - "$loader" "$dest" <<'EOF'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    for info in z.infolist():
        if info.filename.replace('\\', '/').endswith('/dinput.dll'):
            open(sys.argv[2] + '/dinput.dll', 'wb').write(z.read(info))
EOF
printf '[Mods]\r\nCpuCombo=%d\r\n' "$enabled" > "$dest/EfzModManager.ini"
target=$dest/mods/CpuCombo
rm -rf "$target"
mkdir -p "$target/agents/cpu"
cp "$mod/build/mingw-x86/CpuCombo.dll" "$target/"
cp "$agents"/*.efzagent "$target/agents/cpu/"
cp "$mod/CpuCombo.ini" "$target/CpuCombo.ini"
for kv in "${sets[@]+"${sets[@]}"}"; do
    key=${kv%%=*}
    grep -q "^$key=" "$target/CpuCombo.ini" || die "no $key in CpuCombo.ini"
    sed -i "s/^$key=.*/$kv/" "$target/CpuCombo.ini"
done
