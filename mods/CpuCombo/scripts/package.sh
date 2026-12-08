#!/bin/bash
# scripts/package.ps1 for Linux: dist/CpuCombo-<version>.zip from the MinGW build
# (build/mingw-x86/CpuCombo.dll, scripts/build.sh), laid out to extract next to efz.exe
# (mods/CpuCombo/...), with forward slashes in its names.
#   scripts/package.sh [--agents DIR]
#     --agents DIR   the *.efzagent files to include in mods/CpuCombo/agents/cpu/
set -euo pipefail

mod=$(cd "$(dirname "$0")/.." && pwd)
agents=
while [ $# -gt 0 ]; do
    case $1 in
        --agents) agents=$2; shift 2 ;;
        *) echo "scripts/package.sh: unknown option $1" >&2; exit 1 ;;
    esac
done
die() { echo "scripts/package.sh: $*" >&2; exit 1; }
version=$(sed -n 's/^project(CpuCombo VERSION \([0-9.]*\).*/\1/p' "$mod/CMakeLists.txt")
[ -n "$version" ] || die "no VERSION in CMakeLists.txt"
dll=$mod/build/mingw-x86/CpuCombo.dll
[ -f "$dll" ] || die "no $dll: build it first (scripts/build.sh)"
if [ -n "$agents" ]; then
    ls "$agents"/*.efzagent >/dev/null 2>&1 || die "no .efzagent files in $agents"
fi

mkdir -p "$mod/dist"
zip=$mod/dist/CpuCombo-$version.zip
rm -f "$zip"
python3 -I - "$zip" "$mod" "$dll" "$agents" <<'EOF'
import glob, os, sys, zipfile
out, mod, dll, agents = sys.argv[1:]
base = 'mods/CpuCombo/'
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
    z.write(dll, base + 'CpuCombo.dll')
    for f in ('CpuCombo.ini', 'README.md', 'CHANGELOG.md'):
        z.write(os.path.join(mod, f), base + f)
    if agents:
        for f in sorted(glob.glob(os.path.join(agents, '*.efzagent'))):
            z.write(f, base + 'agents/cpu/' + os.path.basename(f))
    else:
        z.writestr(base + 'agents/cpu/README.txt',
                   'Put one <character>.efzagent per character here, e.g. from the Hub:\r\n\r\n'
                   '    hf download sakuya9t/efz --include "cpu/*" --local-dir mods/CpuCombo/agents\r\n\r\n'
                   '(run next to efz.exe). See mods/CpuCombo/README.md.\r\n')
EOF
echo "packaged $zip"
