<#
.SYNOPSIS
    Builds Follower Help Up from an ordinary PowerShell window.

.DESCRIPTION
    Sets up the Visual Studio C++ compiler for this one run, then lets CMake
    configure and build what -Preset names, into build\<preset>.

    Needs Visual Studio 2022 with "Desktop development with C++" (its CMake
    and Ninja are used) and a vcpkg of your own, with VCPKG_ROOT pointing at
    it.

.PARAMETER Preset
    plugin  FollowerHelpUp.dll and the unit tests. The first build also
            compiles the game library and takes a while.
    tests   only the logic in src\core and its unit tests. Quick; nothing of
            the game's is compiled.

.PARAMETER Test
    Run the unit tests once everything is built.

.PARAMETER Clean
    Throw build\<preset> away first and build from nothing.

.PARAMETER TestDefeat
    Build the test mod of the API too (testmod\, FHUTestDefeat.dll); with
    -Preset plugin. Without the switch it is left out.

.EXAMPLE
    .\tools\build.ps1 -Preset plugin -Test
#>
param(
    [ValidateSet('plugin', 'tests')]
    [string] $Preset = 'plugin',
    [switch] $Test,
    [switch] $TestDefeat,
    [switch] $Clean
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$buildFolder = Join-Path $root "build\$Preset"

# Where Visual Studio keeps the batch file that sets up its 64-bit compiler.
# Asked of every install, finished or not: the file being there is what counts.
function Find-CompilerSetup {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) {
        throw 'Visual Studio is not installed (its vswhere.exe is missing).'
    }
    $batch = & $vswhere -all -prerelease -products * -find 'VC\Auxiliary\Build\vcvars64.bat' |
        Select-Object -First 1
    if (-not $batch) {
        throw 'No C++ compiler in Visual Studio. Add the "Desktop development with C++" workload.'
    }
    return $batch
}

# Runs that batch file in a cmd of its own and takes over the environment it
# ends with. One variable is put back: the batch file points VCPKG_ROOT at
# the vcpkg that comes with Visual Studio, and this project is built with
# yours.
function Enter-CompilerEnvironment([string] $batch) {
    $vcpkg = $env:VCPKG_ROOT
    foreach ($entry in (& $env:ComSpec /d /c "call `"$batch`" >nul && set")) {
        $name, $value = $entry -split '=', 2
        if ($name -and $null -ne $value) {
            [Environment]::SetEnvironmentVariable($name, $value, 'Process')
        }
    }
    $env:VCPKG_ROOT = $vcpkg
}

# One named step of the build; a step that fails ends the script.
function Invoke-Step([string] $name, [scriptblock] $step) {
    Write-Host ''
    Write-Host "--- $name ($Preset)" -ForegroundColor Cyan
    & $step
    if ($LASTEXITCODE -ne 0) {
        throw "$name failed (exit code $LASTEXITCODE)."
    }
}

Enter-CompilerEnvironment (Find-CompilerSetup)

foreach ($program in 'cl', 'cmake', 'ninja') {
    if (-not (Get-Command $program -ErrorAction SilentlyContinue)) {
        throw "'$program' was not found even with the compiler set up."
    }
}
if (-not $env:VCPKG_ROOT -or -not (Test-Path (Join-Path $env:VCPKG_ROOT 'vcpkg.exe'))) {
    throw 'VCPKG_ROOT must point at a vcpkg folder with vcpkg.exe in it (run its bootstrap-vcpkg.bat once).'
}

if ($Clean -and (Test-Path $buildFolder)) {
    Write-Host "Removing $buildFolder"
    Remove-Item -Recurse -Force $buildFolder
}

Push-Location $root
try {
    Invoke-Step 'configure' { cmake --preset $Preset "-DFHU_TEST_DEFEAT=$($TestDefeat.IsPresent)" }
    Invoke-Step 'build' { cmake --build $buildFolder }
    if ($Test) {
        Invoke-Step 'tests' { ctest --test-dir $buildFolder --output-on-failure }
    }
}
finally {
    Pop-Location
}

Write-Host ''
Write-Host "Built: $buildFolder" -ForegroundColor Green
