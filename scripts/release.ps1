param(
    [ValidateSet("VC6", "MSVC2022")]
    [string]$Toolchain = "VC6",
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

# Only the package just verified by package.ps1 may be attached, even in a reused dist.
$name = "BallancePlayer-$version-virtools-windows-x86.zip"
$zipPath = Join-Path $OutputDir $name
$assets = @($zipPath, "$zipPath.sha256")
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

$notesPath = Join-Path $OutputDir "BallancePlayer-$version-release-notes.md"
$preparedNotesPath = Join-Path $root "docs\releases\v$releaseVersion.md"
$notesIntro = (Get-Content -LiteralPath $preparedNotesPath -Encoding UTF8 -Raw).TrimEnd()
@"
$notesIntro

## Download

- $name
- SHA-256: $digest
"@ | Set-Content -LiteralPath $notesPath -Encoding UTF8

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
            @("--title", "BallancePlayer $releaseVersion", "--notes-file", $notesPath)
        if ($Draft) { $command += "--draft" }
        if ($Prerelease) { $command += "--prerelease" }
        Invoke-Checked $command
    }
} finally {
    Pop-Location
}

Write-Host "Release ready: $Tag"
