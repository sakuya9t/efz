#!/bin/bash
# Builds CpuCombo.dll with MinGW-w64 i686 in the efz-native docker image (the native
# game's: tools/native.sh builds it from toolchain/native.Dockerfile on first use), into
# build/mingw-x86/CpuCombo.dll. DOCKER is the docker command (default docker).
set -euo pipefail

mod=$(cd "$(dirname "$0")/.." && pwd)
repo=$(cd "$mod/../.." && pwd)
docker=${DOCKER:-docker}
$docker image inspect efz-native >/dev/null 2>&1 ||
    $docker build -q -t efz-native --build-arg UID="$(id -u)" --build-arg GID="$(id -g)" \
        -f "$repo/toolchain/native.Dockerfile" "$repo/toolchain" >/dev/null
$docker run --rm -u "$(id -u):$(id -g)" -v "$repo:/work" -w /work/mods/CpuCombo efz-native \
    bash -c 'cmake --preset mingw-x86 >/dev/null && cmake --build --preset mingw-x86'
echo "built $mod/build/mingw-x86/CpuCombo.dll"
