[CmdletBinding()]
param(
    [switch]$GeometryOnly,
    [string]$OpenXR,
    [string]$Recordings
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Install Visual Studio with MSVC x64 tools.' }
$cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
if (!(Test-Path -LiteralPath $cmake)) { $cmake = (Get-Command cmake.exe).Source }
if (!$OpenXR) {
    $OpenXR = Join-Path $root '../../EARTH DEFENSE FORCE 6/_VRDEV/EDF6VR/third_party/OpenXR-SDK'
    if (!(Test-Path -LiteralPath $OpenXR)) {
        $OpenXR = Join-Path $root ('{0}{1}/OpenXR-SDK' -f [char]0x53c2,[char]0x8003)
    }
}
$OpenXR = (Resolve-Path -LiteralPath $OpenXR).Path
$build = Join-Path $root 'build'
$plugin = 'ON'
if ($GeometryOnly) { $plugin = 'OFF'; $build = Join-Path $root 'build-geometry' }
& $cmake -S $root -B $build -A x64 "-DXR_SDK=$OpenXR" "-DAC6VR_PLUGIN=$plugin"
if ($LASTEXITCODE) { throw 'Configure failed' }
& $cmake --build $build --config Release --parallel 1
if ($LASTEXITCODE) { throw 'Build failed' }
$files = @()
if ($Recordings) {
    $files = @('world-static-real-optics-1963.csv','world-real-head-optics-1963.csv','world-tracking-recovery.csv') |
        ForEach-Object { (Resolve-Path -LiteralPath (Join-Path $Recordings $_)).Path }
}
& (Join-Path $build 'Release/stereo_test.exe') @files
if ($LASTEXITCODE) { throw 'Stereo tests failed' }
if (!$GeometryOnly) {
    & (Join-Path $build 'Release/blit_test.exe')
    if ($LASTEXITCODE) { throw 'Blit tests failed' }
    $refs = Join-Path $root ('{0}{1}' -f [char]0x53c2,[char]0x8003)
    & (Join-Path $root 'tools/stage.ps1') -ReferenceDir $refs
}
