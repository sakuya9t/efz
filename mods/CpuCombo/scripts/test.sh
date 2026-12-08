#!/bin/bash
# Plays efz.exe 4.02 with EfzModManager and CpuCombo under wine, in the efz-revival-test
# docker image (Xvfb, xdotool, ImageMagick; tools/revival-test.sh's), and prints
# CpuCombo.log.
#   scripts/test.sh [options]
#     --vscpu          (default) VS CPU from the title: P1 a person who presses nothing
#                      once the fight is on, P2 the CPU
#     --arcade         ARCADE the same way
#     --demo           the title left alone until its demo fight, the CPU against itself
#                      (CpuCombo.ini's [Debug] Demo)
#     --revival        under EfzRevival 1.02h's Local Play ($REVIVAL_DIR's originals)
#     --seconds N      how long to watch once the menus are through (default 120)
#     --watch          [Debug] Watch: the CPU keeps its side, its combos counted
#     --check          [Debug] Check: efz.exe's data checked after each plan's work
#     --level N        CpuCombo.ini's Level
#     --no-mod         CpuCombo=0 in EfzModManager.ini: the game with the loader only
#     --name NAME      the run's folder under $EFZ_PLAY/cpucombo (default run)
# Environment:
#   EFZ_DIR      the game (required; mounted read-only: nothing of it is written)
#   AGENTS       the agents\cpu files (default ~/dev/efz/tmp/cpu-combos)
#   EFZ_PLAY     where runs go (default ~/.local/share/efz-decomp)
#   REVIVAL_DIR  EfzRevival 1.02h's files (default ~/.local/share/efz-decomp/revival/1.02h)
# The install is scripts/stage.sh's (EfzModManager 1.1.0's release dinput.dll, the DLL
# of scripts/build.sh).
set -euo pipefail

mod=$(cd "$(dirname "$0")/.." && pwd)
repo=$(cd "$mod/../.." && pwd)
play=${EFZ_PLAY:-$HOME/.local/share/efz-decomp}
revivalDir=${REVIVAL_DIR:-$HOME/.local/share/efz-decomp/revival/1.02h}
mode=vscpu revival=0 seconds=120 watch=0 check=0 level=0 enabled=1 name=run
while [ $# -gt 0 ]; do
    case $1 in
        --vscpu) mode=vscpu; shift ;;
        --arcade) mode=arcade; shift ;;
        --demo) mode=demo; shift ;;
        --revival) revival=1; shift ;;
        --seconds) seconds=$2; shift 2 ;;
        --watch) watch=1; shift ;;
        --check) check=1; shift ;;
        --level) level=$2; shift 2 ;;
        --no-mod) enabled=0; shift ;;
        --name) name=$2; shift 2 ;;
        *) echo "scripts/test.sh: unknown option $1" >&2; exit 1 ;;
    esac
done
die() { echo "scripts/test.sh: $*" >&2; exit 1; }
[ -n "${EFZ_DIR:-}" ] && [ -f "$EFZ_DIR/efz.exe" ] || die 'set EFZ_DIR to the game folder'
EFZ_DIR=$(cd "$EFZ_DIR" && pwd)
[ "$(sha256sum < "$EFZ_DIR/efz.exe" | cut -c1-64)" = \
  3a1616d6c76d2eea08a95bb198d853e96cb6b9b3266e277ca1d167426dd66481 ] ||
    die "$EFZ_DIR/efz.exe is not efz.exe 4.02"

run=$play/cpucombo/$name
rm -rf "$run"
mkdir -p "$run/game"
# The game folder: links to the game's files, but real copies of what the run writes.
for entry in "$EFZ_DIR"/*; do
    ln -s "$entry" "$run/game/$(basename "$entry")"
done
rm -f "$run/game/efz.exe" "$run/game/key.ini" "$run/game/EfzRevival.exe" \
    "$run/game/EfzRevival.dll" "$run/game/DDRAW.dll" "$run/game/EfzRevival.ini" \
    "$run/game/dinput.dll" "$run/game/EfzModManager.ini" "$run/game/mods" "$run/game/agents"
cp "$EFZ_DIR/efz.exe" "$run/game/efz.exe"
[ ! -e "$EFZ_DIR/key.ini" ] || cp "$EFZ_DIR/key.ini" "$run/game/key.ini"
stage=(--set Level=$level --set Check=$check --set Watch=$watch
       --set Demo=$([ $mode = demo ] && echo 1 || echo 0))
[ $enabled = 1 ] || stage+=(--off)
"$mod/scripts/stage.sh" "$run/game" "${stage[@]}"
if [ $revival = 1 ]; then
    for f in EfzRevival.exe EfzRevival.dll DDRAW.dll EfzRevival.ini; do
        [ -f "$revivalDir/$f" ] || die "no $f in $revivalDir"
        cp "$revivalDir/$f" "$run/game/"
    done
fi
mkdir -p "$play/cpucombo/wine"

docker image inspect efz-revival-test >/dev/null 2>&1 ||
    docker build -q -t efz-revival-test -f "$repo/toolchain/revival-test.Dockerfile" \
        "$repo/toolchain" >/dev/null

docker run --rm --init --network none --ipc host \
    -v "$EFZ_DIR:$EFZ_DIR:ro" -v "$run:/run" -v "$play/cpucombo/wine:/wine" \
    -e WINEPREFIX=/wine -e WINEDEBUG=-all -e DISPLAY=:99 \
    -e WINEDLLOVERRIDES="ddraw=n,b;dinput=n,b" \
    -e MODE=$mode -e REVIVAL=$revival -e SECONDS_=$seconds \
    -w /run/game efz-revival-test bash -c '
set -u
log() { echo "$(date +%T) $*" | tee -a /run/driver.log; }
shot() { import -window root "$1" 2>/dev/null; }
key() { xdotool keydown "$1"; sleep 0.08; xdotool keyup "$1"; sleep "${2:-0.4}"; }
findgame() {
    for p in /proc/[0-9]*; do
        c=$(tr "\0" " " < $p/cmdline 2>/dev/null) || continue
        case ${c%% *} in *efz.exe|*EFZ.EXE) echo ${p#/proc/}; return ;; esac
    done
}
Xvfb :99 -screen 0 1024x768x24 >/dev/null 2>&1 &
sleep 2
[ -e /wine/.setup ] || { wineboot -i >/dev/null 2>&1; wineserver -w; touch /wine/.setup; }
if [ "$REVIVAL" = 1 ]; then
    wine explorer /desktop=EFZ,800x600 wineconsole EfzRevival.exe > /run/wine.log 2>&1 &
    for i in $(seq 60); do
        w=$(xdotool search --name "EfzRevival" 2>/dev/null | head -1)
        [ -n "$w" ] && break; sleep 1
    done
    [ -n "${w:-}" ] || { log "no launcher console"; exit 1; }
    sleep 3
    xdotool windowactivate --sync "$w" 2>/dev/null || xdotool windowfocus "$w"
    xdotool type --delay 100 5; xdotool key Return   # Local Play
else
    wine explorer /desktop=EFZ,640x480 efz.exe > /run/wine.log 2>&1 &
fi
for i in $(seq 60); do
    pid=$(findgame); [ -n "$pid" ] && break; sleep 1
done
[ -n "${pid:-}" ] || { log "efz.exe did not start"; exit 1; }
for i in $(seq 60); do
    g=$(xdotool search --name "ETENAL FIGHTER ZERO|Eternal Fighter" 2>/dev/null | head -1)
    [ -n "$g" ] && break; sleep 1
done
log "efz.exe runs (pid $pid), window \"$(xdotool getwindowname "$g" 2>/dev/null)\""
for dll in dinput.dll CpuCombo.dll EfzRevival.dll DDRAW.dll; do
    grep -qi "/$dll\$" /proc/$pid/maps && log "$dll mapped"
done
sleep 6
xdotool windowactivate --sync "$g" 2>/dev/null || xdotool windowfocus "$g" 2>/dev/null
shot /run/title.png
case $MODE in
    demo) log "the title left alone for its demo" ;;
    vscpu|arcade)
        [ $MODE = vscpu ] && key Down 0.6
        # Through the title, character select (P1 its character, its colour, the CPU
        # its own) and the versus screen with A (x) and nothing after.
        for i in $(seq 14); do key x 0.7; done
        log "menus pressed through ($MODE)" ;;
esac
shot /run/start.png
for t in $(seq "$SECONDS_"); do
    sleep 1
    [ $((t % 30)) = 0 ] && shot /run/t$t.png
    kill -0 $pid 2>/dev/null || { log "efz.exe exited"; break; }
done
log "the window at the end: \"$(xdotool getwindowname "$g" 2>/dev/null)\""
shot /run/end.png
wineserver -k
' || true
echo "--- $run/game/mods/CpuCombo/CpuCombo.log"
cat "$run/game/mods/CpuCombo/CpuCombo.log" 2>/dev/null || echo "(no log)"
echo "--- screenshots, driver.log, wine.log in $run"
