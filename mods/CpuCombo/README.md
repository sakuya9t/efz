# CpuCombo

An [EfzModManager](https://github.com/fishshapedfish/EfzModManager) mod for the original
*Eternal Fighter Zero* (`efz.exe` 4.02, with or without EfzRevival 1.02h): the game's CPU
plays real combos.

It is the native game's **CPU COMBO** option (OPTIONS, page 4; [docs/agents.md](../../docs/agents.md),
"The CPU's combos") for the original game. In ARCADE (with score or without) and VS CPU, the CPU
plays as it always does, with its own neutral, guard, recoil guards and wake-ups. While its
opponent is in a hit reaction and not knocked down, the agent file of its character takes over
the CPU's side. That file has watched the whole fight. It plays the combo, planned from its route
library on copies of the fight in the time between frames. When the opponent recovers or the
round ends, the CPU gets its side back.

The CPU's level sets how hard the combos hit. Level 4 plays the most damaging combo the planner
finds at each hit, level 3 the one nearest three quarters of that, level 2 half and level 1 a quarter.

Windows only (and wine): it is a 32-bit DLL loaded into `efz.exe`.

## Install

1. Install EfzModManager next to `efz.exe` (its `dinput.dll`, `EfzModManager.ini` and `mods/`).
2. Extract the CpuCombo zip next to `efz.exe`. You should end up with:
   - `mods/CpuCombo/CpuCombo.dll`
   - `mods/CpuCombo/CpuCombo.ini`
   - `mods/CpuCombo/agents/cpu/` with one `<character>.efzagent` per character. The release
     zip without the files leaves this folder empty: get them from the Hub with
     `hf download sakuya9t/efz --include "cpu/*" --local-dir mods/CpuCombo/agents`.
3. Enable it in `EfzModManager.ini`:

```ini
[Mods]
CpuCombo=1
```

The mod also reads `agents/cpu/` in the game's folder, which is where the native game keeps
them. For each character it uses the first file by name, looking in the mod's folder first. A
character without a file keeps the game's own combos. The Hub has files for 22 of the 25
characters.

`mods/CpuCombo/CpuCombo.log` says what the mod did: its hooks, each file it played, and at the end
of each fight how many combos it took over and the HP they cost.

## Settings

`mods/CpuCombo/CpuCombo.ini`:

| Key | Default | |
|---|---|---|
| `[CpuCombo] Enabled` | `1` | `0`: the mod does nothing, as if it weren't loaded |
| `[CpuCombo] Level` | `0` | `0`: the CPU's own level (OPTION's CPU LEVEL; in ARCADE with score, the stage's). `1`–`4`: always that one |
| `[CpuCombo] MinPlanMs` | `2` | Minimum planning time in ms per frame at levels 1–3. Level 4 uses spare time only and takes the best completed continuation when due |
| `[CpuCombo] MaxPlanMs` | `14` | At most this much each frame. More time gives more routes, but costs frame rate on a slow computer |
| `[Debug] Check` | `0` | `1`: counts, in the log, any of `efz.exe`'s own data that the planning left changed (there should be none) |
| `[Debug] Watch` | `0` | `1`: the CPU keeps its side, and the log still counts its combos, to compare the game's own combos with the files' |
| `[Debug] Demo` | `0` | `1`: the title screen's demo fights (the CPU against itself) play combos too |

## Compatibility

- **`efz.exe` 4.02 only.** Before it changes anything, the mod checks the code and tables it hooks
  against 4.02's bytes. If any of them differ (another version, or another mod in the same place),
  it logs which and stays out of the game.
- **EfzRevival 1.02h.** The mod's hooks are not at any of Revival's patch sites, and its
  temporary patches put back whatever bytes they found. It works in Revival's Local Play.
- **Netplay.** A network match has no CPU, so the mod does nothing in one: its hooks pass
  straight through to the game. Revival's own sync check (`logNet.txt`) and both ends' replays
  agree with the mod loaded on one end (`scripts/nettest.sh`). The mod is a local option: the
  other end does not need it.
- **The game's random numbers.** The copies of the fight it plans on use their own random
  numbers, seeded from the game's, so the real fight's are never consumed.
- **The x87 control word.** The game's floating point mode (single precision under Revival's
  Direct3D 9) is kept around everything the mod does.

## How it works

Three lasting hooks, written once the DLL is loaded:

| Where | What |
|---|---|
| `CScene3`'s vtable, its `Update` (`0x7895e0`) | Before each frame of the fight: which side the file plays, and the file's input for it |
| `CPlayer::ReadInput`'s call of `CInput::GetInput` (`0x411cff`) | A side the file has reads the file's input; the planner's copies read the plan's |
| `WinMain`'s wait for the next frame (`0x401652`) | Planning, in the time left before the frame |

A plan saves the fight (both players, their objects, the scene and `CGame`), steps copies of it with
the game's own `CScene3::Update`, and loads the fight back. While it runs, temporary patches mute
the copies' sounds and music and turn off their drawing and keys. They are taken out again before
the real frame. Addresses and layouts are those of `efz.exe` 4.02 as this repository's
byte-identical decompilation has them (tag `v1.0.0`; `src/efz.h` in a 32-bit build). The agent
code is the native game's own (`port/agent`), compiled into the DLL.

## Build from source

The DLL builds from inside this repository, not from the `mods/CpuCombo` folder alone: it
compiles the native game's agent code (`port/agent/`) and the game's declarations
(`src/efz.h`) from the repository's root. The build is x86 (32-bit) only, as `efz.exe` is:
CMake stops at configure time on anything else. The DLL links its C++ runtime statically and
needs only Windows' own DLLs, so there is nothing to install with it.

### Windows: Visual Studio

Requirements: Visual Studio 2022 or 2019 with the **Desktop development with C++** workload,
including the x86 build tools, and CMake 3.24+ (the one bundled with Visual Studio works). From
any shell (no Developer Command Prompt needed):

```
cd mods\CpuCombo
cmake --preset vs2022-x86
cmake --build --preset vs2022-x86 --config Release
```

With Visual Studio 2019:

```
cd mods\CpuCombo
cmake --preset vs2019-x86
cmake --build --preset vs2019-x86 --config Release
```

The DLL lands at `mods\CpuCombo\build\<preset>\Release\CpuCombo.dll`.

### Linux: MinGW-w64 (cross-compiling)

With docker, in the repository's `efz-native` image (built from `toolchain/native.Dockerfile` the
first time):

```sh
cd mods/CpuCombo
scripts/build.sh
```

Without docker, with the MinGW-w64 i686 toolchain installed (Debian and Ubuntu package names):

```sh
sudo apt install cmake ninja-build g++-mingw-w64-i686-win32 binutils-mingw-w64-i686
cd mods/CpuCombo
cmake --preset mingw-x86
cmake --build --preset mingw-x86
```

Either way the DLL lands at `mods/CpuCombo/build/mingw-x86/CpuCombo.dll`.

### The release zip

The zip extracts next to `efz.exe` (`mods/CpuCombo/...`) and lands at
`mods/CpuCombo/dist/CpuCombo-<version>.zip`:

```sh
scripts/package.sh                          # Linux, from the MinGW build
scripts/package.sh --agents DIR             # with DIR's *.efzagent files in agents/cpu/
```

```
pwsh scripts/package.ps1                    # Windows, from the vs2022-x86 build
pwsh scripts/package.ps1 -Preset vs2019-x86 -Agents DIR
```

Without an agents folder, the zip's `agents/cpu/` holds only a note on where to get the files.

### Installing a build

Next to `efz.exe`, with EfzModManager installed (its `dinput.dll` and `EfzModManager.ini`):

1. Copy `CpuCombo.dll` and `mods/CpuCombo/CpuCombo.ini` into the game's `mods/CpuCombo/`.
2. Put the character files in `mods/CpuCombo/agents/cpu/`. To download them, run this in the
   game's folder:
   `hf download sakuya9t/efz --include "cpu/*" --local-dir mods/CpuCombo/agents`.
3. Add `CpuCombo=1` under `[Mods]` in `EfzModManager.ini`.

When the game starts, `mods/CpuCombo/CpuCombo.log` should have a `hooks in:` line. If it doesn't,
the log says why.

## Tests

On Linux, with the game in `EFZ_DIR` and the files in `AGENTS` (default
`~/dev/efz/tmp/cpu-combos`). The game runs under wine in the repository's `efz-revival-test`
docker image, with EfzModManager 1.1.0's released `dinput.dll`, checked by its SHA-256:

```sh
scripts/test.sh --demo --check          # the title's demo, CPU against CPU, data checked
scripts/test.sh --vscpu --check         # VS CPU against an idle P1
scripts/test.sh --vscpu --watch         # the same with the game's own combos, counted
scripts/test.sh --vscpu --revival       # under EfzRevival 1.02h's Local Play
scripts/nettest.sh                      # netplay vs the native game, Revival's end with the mod
```

Each prints `CpuCombo.log`. Screenshots go to `~/.local/share/efz-decomp/cpucombo/<name>`.
`scripts/nettest.sh` is `tools/nettest.py revival --mods` (it needs `build/native/efz`).
