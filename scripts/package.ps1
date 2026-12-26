param(
    [ValidateSet("All", "VC6", "MSVC2022")]
    [string]$Toolchain = "All",
    [string]$Vc6Root = $env:VC6_ROOT,
    [ValidateSet("Release")]
    [string]$Configuration = "Release",
    [string]$MsvcBuildDir = "build-msvc2022-x86",
    [string]$OutputDir = "dist",
    [string]$RuntimeDir = "",
    [switch]$SkipBuild,
    [switch]$VerifyOnly
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot

function New-PlayerPackage([string]$Toolchain) {
    if ($Toolchain -eq "VC6" -and -not ($SkipBuild -or $VerifyOnly)) {
        $nmake = "nmake.exe"
        $flags = @("/nologo", "CFG=Release")
        if ($Vc6Root) {
            $nmake = Join-Path $Vc6Root "Bin\nmake.exe"
            $flags += "VC6_ROOT=$Vc6Root"
        }
        & $nmake /f Makefile @flags clean
        if ($LASTEXITCODE) { throw "VC6 clean failed" }
        & $nmake /f Makefile @flags
        if ($LASTEXITCODE) { throw "VC6 build failed" }
        & $nmake /f Player.mak /nologo "CFG=Player - Win32 Release" "VC6_ROOT=$Vc6Root" tests
        if ($LASTEXITCODE) { throw "VC6 tests failed" }
    } elseif (-not ($SkipBuild -or $VerifyOnly)) {
        cmake -S . -B $MsvcBuildDir -G "Visual Studio 17 2022" -A Win32
        if ($LASTEXITCODE) { throw "Player configuration failed" }
        cmake --build $MsvcBuildDir --config Release --target Player ConfigTool HostApiTest HostApiCAbiCompile
        if ($LASTEXITCODE) { throw "Player build failed" }
    }
    $options = @("tools/player_package.py", "--out", $OutputDir)
    if ($Toolchain -eq "VC6") { $options += "--vc6" }
    else { $options += @("--build", $MsvcBuildDir) }
    if ($RuntimeDir) { $options += @("--runtime-dir", $RuntimeDir) }
    if ($VerifyOnly) { $options += "--verify-only" }
    python @options
    if ($LASTEXITCODE) { throw "Player package validation failed" }
}

Push-Location -LiteralPath $root
try {
    if ($Toolchain -eq "All") {
        New-PlayerPackage "VC6"
        New-PlayerPackage "MSVC2022"
    } else {
        New-PlayerPackage $Toolchain
    }
} finally {
    Pop-Location
}
