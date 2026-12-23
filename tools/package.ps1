<#
.SYNOPSIS
    Packs the built plugin into the archive that is uploaded and installed.

.DESCRIPTION
    Makes dist\FollowerHelpUp-<version>.zip, laid out the way a mod manager
    installs it:

        SKSE\Plugins\FollowerHelpUp.dll
        SKSE\Plugins\FollowerHelpUp.ini
        SKSE\Plugins\FollowerHelpUp.LICENSE.txt
        SKSE\Plugins\FollowerHelpUp.THIRD-PARTY.txt
        SKSE\Plugins\AnimationInjector\FollowerHelpUp\FollowerHelpUp.xml
        meshes\actors\character\animations\FollowerHelpUp\*.hkx
        Textures\FollowerHelpUp\*.dds   (when assets\Textures holds any)

    The version is the one in CMakeLists.txt. The licence goes along with
    the DLL, as the GPL asks, and so do the notices of the libraries
    compiled into it, as their licences ask.

    Build first: tools\build.ps1 -Preset plugin -Test

.PARAMETER Name
    A name for a test build: dist\FollowerHelpUp-<Name>.zip, so that it never
    takes the place of a release's archive.

.EXAMPLE
    .\tools\package.ps1
.EXAMPLE
    .\tools\package.ps1 -Name glow-test
#>
param(
    [string] $Name = ''
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$built = Join-Path $root 'build\plugin\FollowerHelpUp.dll'
if (-not (Test-Path $built)) {
    throw "There is no $built yet. Build first: tools\build.ps1 -Preset plugin -Test"
}

$project = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw
if ($project -notmatch '(?s)project\(\s*FollowerHelpUp\s+VERSION\s+(\d+\.\d+\.\d+)') {
    throw 'CMakeLists.txt does not say which version this is.'
}
$version = $Matches[1]

# A DLL older than a file of the code was not built from it.
$code = @(Get-ChildItem -Recurse -File (Join-Path $root 'src')) +
    @(Get-Item (Join-Path $root 'CMakeLists.txt'), (Join-Path $root 'vcpkg.json'))
$newest = $code | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
if ((Get-Item $built).LastWriteTimeUtc -lt $newest.LastWriteTimeUtc) {
    throw "$built is older than $($newest.FullName). Build first: tools\build.ps1 -Preset plugin -Test"
}

# Laid out in a scratch folder under build\ (never committed), then zipped.
$scratch = Join-Path $root 'build\package'
if (Test-Path $scratch) {
    Remove-Item -Recurse -Force $scratch
}
$inside = Join-Path $scratch 'SKSE\Plugins'
$null = New-Item -ItemType Directory -Force $inside
$contents = [ordered]@{
    $built                                         = 'FollowerHelpUp.dll'
    (Join-Path $root 'assets\FollowerHelpUp.ini')  = 'FollowerHelpUp.ini'
    (Join-Path $root 'LICENSE')                    = 'FollowerHelpUp.LICENSE.txt'
    (Join-Path $root 'THIRD-PARTY-NOTICES.txt')    = 'FollowerHelpUp.THIRD-PARTY.txt'
}
foreach ($from in $contents.Keys) {
    Copy-Item $from (Join-Path $inside $contents[$from])
}
$textures = Join-Path $root 'assets\Textures'
if (Test-Path $textures) {
    Copy-Item -Recurse $textures (Join-Path $scratch 'Textures')
}

# The help-up animation: what Animation Injector reads, and the clips.
$injector = New-Item -ItemType Directory -Force (Join-Path $inside 'AnimationInjector\FollowerHelpUp')
Copy-Item (Join-Path $root 'assets\AnimationInjector\FollowerHelpUp.xml') $injector
Copy-Item -Recurse (Join-Path $root 'assets\meshes') (Join-Path $scratch 'meshes')

$null = New-Item -ItemType Directory -Force (Join-Path $root 'dist')
$label = if ($Name) { $Name } else { $version }
$archive = Join-Path $root "dist\FollowerHelpUp-$label.zip"
# A release's archive never changes once made: it may be uploaded already.
if (-not $Name -and (Test-Path $archive)) {
    throw "$archive is there already. A release's archive is never made again; move the version on, or give -Name."
}
if (Test-Path $archive) {
    Remove-Item -Force $archive
}
Compress-Archive -Path (Get-ChildItem $scratch).FullName -DestinationPath $archive

# The symbols beside it, to read a player's crash log with.
$symbols = New-Item -ItemType Directory -Force (Join-Path $root "dist\symbols-$label")
Copy-Item $built $symbols
Copy-Item ([IO.Path]::ChangeExtension($built, 'pdb')) $symbols

Write-Host "Packed $archive (symbols in $symbols)"
foreach ($file in Get-ChildItem -Recurse -File $scratch) {
    Write-Host ('  {0,10}  {1}' -f $file.Length, $file.FullName.Substring($scratch.Length + 1))
}
