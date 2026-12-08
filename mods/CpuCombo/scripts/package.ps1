#requires -Version 5.1

<#
.SYNOPSIS
    Package a release zip from an existing build.
.DESCRIPTION
    Reads the version from CMakeLists.txt's project() call, takes the CpuCombo.dll
    produced by `cmake --build --preset <preset> --config Release`, and zips it with the
    sample CpuCombo.ini, README.md and CHANGELOG.md into dist/CpuCombo-<version>.zip,
    laid out to extract next to efz.exe:

        mods/CpuCombo/CpuCombo.dll
        mods/CpuCombo/CpuCombo.ini
        mods/CpuCombo/README.md
        mods/CpuCombo/CHANGELOG.md
        mods/CpuCombo/agents/cpu/   (the -Agents folder's *.efzagent, or empty)

    Run from any directory; paths are resolved relative to this script.
.PARAMETER Preset
    Which CMake preset's build output to package. Defaults to vs2022-x86.
.PARAMETER Agents
    A folder of <character>.efzagent files to include (the Hub's cpu folder:
    hf download sakuya9t/efz --include "cpu/*"). Without it the zip has none.
.EXAMPLE
    pwsh ./scripts/package.ps1
.EXAMPLE
    pwsh ./scripts/package.ps1 -Preset vs2019-x86 -Agents C:\efz\agents\cpu
#>

param(
    [string]$Preset = "vs2022-x86",
    [string]$Agents = ""
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

$modRoot = Split-Path -Parent $PSScriptRoot

$cmakeListsPath = Join-Path $modRoot "CMakeLists.txt"
$cmakeContents = Get-Content -Raw -LiteralPath $cmakeListsPath
if ($cmakeContents -notmatch 'project\(\s*CpuCombo\s+VERSION\s+(\d+\.\d+\.\d+)') {
    throw "Could not read VERSION from $cmakeListsPath"
}
$version = $matches[1]

$dllPath = Join-Path $modRoot "build\$Preset\Release\CpuCombo.dll"
if (-not (Test-Path -LiteralPath $dllPath)) {
    # Single-configuration generators (the mingw-x86 preset) put it in the build folder.
    $dllPath = Join-Path $modRoot "build\$Preset\CpuCombo.dll"
}
if (-not (Test-Path -LiteralPath $dllPath)) {
    throw "DLL not found under build\$Preset. Build first: cmake --build --preset $Preset --config Release"
}

$distDir = Join-Path $modRoot "dist"
$stagingDir = Join-Path $distDir "CpuCombo-$version"
$zipPath = Join-Path $distDir "CpuCombo-$version.zip"

if (Test-Path -LiteralPath $stagingDir) { Remove-Item -Recurse -Force -LiteralPath $stagingDir }
if (Test-Path -LiteralPath $zipPath) { Remove-Item -Force -LiteralPath $zipPath }
$modDir = Join-Path $stagingDir "mods\CpuCombo"
$cpuDir = Join-Path $modDir "agents\cpu"
New-Item -ItemType Directory -Force -Path $cpuDir | Out-Null

Copy-Item -LiteralPath $dllPath -Destination $modDir
foreach ($f in "CpuCombo.ini", "README.md", "CHANGELOG.md") {
    Copy-Item -LiteralPath (Join-Path $modRoot $f) -Destination $modDir
}

if ($Agents -ne "") {
    $files = @(Get-ChildItem -LiteralPath $Agents -Filter *.efzagent -File)
    if ($files.Count -eq 0) { throw "No .efzagent files in $Agents" }
    $files | ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $cpuDir }
    Write-Host "With $($files.Count) agent file(s) from $Agents"
} else {
    Set-Content -LiteralPath (Join-Path $cpuDir "README.txt") -Value @"
Put one <character>.efzagent per character here, e.g. from the Hub:

    hf download sakuya9t/efz --include "cpu/*" --local-dir mods/CpuCombo/agents

(run next to efz.exe). See mods/CpuCombo/README.md.
"@
}

# The zip's entries are the staging folder's contents, so it extracts as mods\CpuCombo\...
Compress-Archive -Path (Join-Path $stagingDir "*") -DestinationPath $zipPath
Remove-Item -Recurse -Force -LiteralPath $stagingDir

Write-Host "Packaged $zipPath"
