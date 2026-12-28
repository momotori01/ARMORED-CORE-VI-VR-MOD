[CmdletBinding()]
param([string]$Python='python',[switch]$Preview)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$path=Join-Path $root 'build/menu-check'
New-Item -ItemType Directory -Path $path -Force | Out-Null
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$vs){throw 'MSVC x64 required.'}
Push-Location $path
try {
    $dev=Join-Path $vs 'Common7/Tools/VsDevCmd.bat'
    & cmd.exe /d /c "call `"$dev`" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /std:c++20 /utf-8 /W4 /WX /EHsc /O2 /I../../src ../../tests/coop_menu.cpp /Fe:coop_menu_test.exe"
    if($LASTEXITCODE){throw 'Menu compile failed.'}
    & .\coop_menu_test.exe frames.tsv
    if($LASTEXITCODE){throw 'Menu checks failed.'}
    if($Preview){
        & $Python -I (Join-Path $root 'tools/coop_menu_preview.py')
        if($LASTEXITCODE){throw 'Menu preview failed.'}
    }
} finally {Pop-Location}
