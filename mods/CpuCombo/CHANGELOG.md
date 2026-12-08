# Changelog

All notable changes to this mod are documented here. Format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), versioning follows
[Semantic Versioning](https://semver.org/).

## [1.0.0] - 2026-12-07

First release.

### Added
- The game's CPU plays combos in ARCADE (with score or without) and VS CPU: while its
  opponent is in a hit reaction and not down, `agents/cpu/<character>.efzagent` plays the
  CPU's side, its combo planned on copies of the fight between frames. This is the native
  game's CPU COMBO option for `efz.exe` 4.02.
- Its level is the CPU's own (OPTION's CPU LEVEL), or `Level` in `CpuCombo.ini`: level 4
  plays the most damaging combo found at each hit, 3 three quarters of it, 2 half, 1 a quarter.
- `CpuCombo.ini`: `Enabled`, `Level`, `MinPlanMs`, `MaxPlanMs`; `[Debug]` `Check` (any of
  `efz.exe`'s data the planning left changed), `Watch` (the game's own combos, counted),
  `Demo` (the title's demo fights).
- `CpuCombo.log`: the hooks, the files played, and each fight's take-overs, the HP lost in
  them and the planner's statistics.
- Checks `efz.exe` 4.02's bytes at every hook site before writing any, and stays out of
  the game if they differ.
- Works with EfzRevival 1.02h. Netplay matches have no CPU, so the mod does nothing in them.
- `VERSIONINFO` resource; CMake presets `vs2022-x86`, `vs2019-x86` and `mingw-x86`.
