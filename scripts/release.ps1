param(
    [ValidateSet("All", "VC6", "MSVC2022")]
    [string]$Toolchain = "All",
    [string]$Vc6Root = $env:VC6_ROOT,
    [ValidateSet("Release")]
    [string]$Configuration = "Release",
    [string]$MsvcBuildDir = "build-msvc2022-x86",
    [string]$OutputDir = "dist",
    [Alias("Win32RuntimeDir")]
    [string]$RuntimeDir = "",
    [switch]$SkipBuild,
    [string]$Tag = "",
    [switch]$Draft,
    [switch]$Prerelease,
    [switch]$SkipPackage,
    [switch]$ReplaceAssets,
    [switch]$PrepareOnly
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0

. "$PSScriptRoot\ProjectVersion.ps1"

function Invoke-Checked {
    param([string[]]$CommandLine)

    Write-Host "> $($CommandLine -join ' ')"
    $arguments = $CommandLine[1..($CommandLine.Length - 1)]
    & $CommandLine[0] @arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Command failed with exit code $LASTEXITCODE"
    }
}

$root = Split-Path -Parent $PSScriptRoot
$version = Get-ProjectVersion -RootDir $root
$releaseVersion = $version -replace '\.0$', ''
if ([string]::IsNullOrWhiteSpace($Tag)) {
    $Tag = "v$releaseVersion"
}

if ($ReplaceAssets -and ($Draft -or $Prerelease)) {
    throw "-Draft and -Prerelease are only available when creating a release."
}

if ($RuntimeDir) { $RuntimeDir = (Resolve-Path -LiteralPath $RuntimeDir).Path }
if (-not [System.IO.Path]::IsPathRooted($OutputDir)) {
    $OutputDir = Join-Path $root $OutputDir
}
$packageOptions = @{
    Toolchain = $Toolchain
    Vc6Root = $Vc6Root
    Configuration = $Configuration
    MsvcBuildDir = $MsvcBuildDir
    OutputDir = $OutputDir
    RuntimeDir = $RuntimeDir
    SkipBuild = $SkipBuild
    VerifyOnly = $SkipPackage
}
& "$PSScriptRoot\package.ps1" @packageOptions

# Only attach the selected, verified builds, even when reusing an output directory.
$assets = @()
$packages = @()
$labels = [ordered]@{ vc6 = "Visual C++ 6.0"; msvc2022 = "MSVC 2022" }
foreach ($id in $labels.Keys) {
    if ($Toolchain -ne "All" -and $Toolchain -ne $id) { continue }
    $name = "BallancePlayer-$version-$id-x86.zip"
    $zipPath = Join-Path $OutputDir $name
    $sha = [System.Security.Cryptography.SHA256]::Create()
    $stream = [System.IO.File]::OpenRead($zipPath)
    try {
        $digest = [BitConverter]::ToString($sha.ComputeHash($stream)).Replace("-", "").ToLowerInvariant()
    } finally {
        $stream.Dispose()
        $sha.Dispose()
    }
    if ((Get-Content -LiteralPath "$zipPath.sha256" -Raw).TrimEnd() -cne "$digest  $name") {
        throw "Invalid SHA-256 file for $name"
    }
    $assets += @($zipPath, "$zipPath.sha256")
    $packages += "- $($name): $($labels[$id]) x86 build"
}

$assets += Join-Path $OutputDir "HostApi.h"

$notesPath = Join-Path $OutputDir "BallancePlayer-$version-release-notes.md"
$preparedNotesPath = Join-Path $root "docs\releases\v$releaseVersion.md"
$intro = (Get-Content -LiteralPath $preparedNotesPath -Encoding UTF8 -Raw).TrimEnd()
$lines = @($intro, "", "Attached packages:") + $packages + @(
    "", "Each package contains:",
    "- Player.exe", "- ConfigTool.exe",
    "- README.md / README_zh-CN.md", "- LICENSE",
    "", "SHA256 checksum files are attached next to the packages."
)
[System.IO.File]::WriteAllLines($notesPath, [string[]]$lines)

if ($PrepareOnly) {
    Write-Host "Release assets and notes prepared for $Tag"
    return
}

# Run from the project root so gh uses this repository even when invoked elsewhere.
Push-Location -LiteralPath $root
try {
    if ($ReplaceAssets) {
        Invoke-Checked (@("gh", "release", "upload", $Tag) + $assets + @("--clobber"))
    } else {
        $command = @("gh", "release", "create", $Tag) + $assets +
            @("--title", "v$releaseVersion", "--notes-file", $notesPath)
        if ($Draft) { $command += "--draft" }
        if ($Prerelease) { $command += "--prerelease" }
        Invoke-Checked $command
    }
} finally {
    Pop-Location
}

Write-Host "Release ready: $Tag"
