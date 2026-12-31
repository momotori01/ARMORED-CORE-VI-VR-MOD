param([Parameter(Mandatory)][string]$ReferenceDir)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$run = Join-Path $root 'offline'
$zip = Join-Path $ReferenceDir 'me3-windows-amd64.zip'
$hostDll = Join-Path $ReferenceDir 'EldenringVR/third_party/reshade/ReShade64.dll'
$addon = Join-Path $root 'build/Release/AC6VR.addon64'
# Whoever builds from source.zip has neither: the ones of the package (its offline folder, copied beside this source) are the same files.
$packed = @{ 'bin/me3.exe' = '203A726AB40ECAC6EE9DEABA1AA96F741D87E12DEF549CDEB48F99E5FE16D52D'
    'bin/me3-launcher.exe' = '4195535AC8448D20E620BC911772A18FC75462E4C36668968164842D787D0011'
    'bin/me3_mod_host.dll' = 'E08AF3DD9D7BE2655E2F245FA2BFC316AA8C6AF74A3F2DC7CB0598F96C769317' }
$unpack = Test-Path -LiteralPath $zip
if ($unpack) {
    if ((Get-FileHash -LiteralPath $zip).Hash -ne 'A8B693C574106F20532AB1E8B58B2452F37370679B938A884FE75F87F9B68C2B') { throw 'Unexpected me3 archive' }
} else {
    foreach ($name in $packed.Keys) {
        $file = Join-Path (Join-Path $run 'me3') $name
        if (!(Test-Path -LiteralPath $file)) { throw "Copy the offline folder of the AC6VRMOD package to $run first (missing: me3/$name)" }
        if ((Get-FileHash -LiteralPath $file).Hash -ne $packed[$name]) { throw "Unexpected me3 file: $name" }
    }
}
$copyHost = Test-Path -LiteralPath $hostDll
if (!$copyHost) { $hostDll = Join-Path $run 'ReShade64.dll' }
if (!(Test-Path -LiteralPath $hostDll)) { throw "Copy the offline folder of the AC6VRMOD package to $run first (missing: ReShade64.dll)" }
if ((Get-FileHash -LiteralPath $hostDll).Hash -ne '0CEE63F9C9F13F3AC909C5B4903F4DBB4B719A7AB3B4F13B0DEAF83C814B94F7') { throw 'Unexpected ReShade host' }
if (Get-Process -Name armoredcore6 -ErrorAction SilentlyContinue) { throw 'Close AC6 before updating' }
if (!(Test-Path -LiteralPath $addon)) { throw 'Build the add-on first' }
[void][IO.Directory]::CreateDirectory($run)
[void][IO.Directory]::CreateDirectory((Join-Path $run 'addons'))
if ($unpack) { Expand-Archive -LiteralPath $zip -DestinationPath (Join-Path $run 'me3') -Force }
Copy-Item -LiteralPath (Join-Path $root 'build/Release/AC6VRBoot.dll') -Destination $run -Force
if ($copyHost) { Copy-Item -LiteralPath $hostDll -Destination $run -Force }
Copy-Item -LiteralPath $addon -Destination (Join-Path $run 'addons') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'offline.me3') -Destination $run -Force
$ini = Join-Path $run 'ReShade.ini'
if (!(Test-Path -LiteralPath $ini)) {
    @('[GENERAL]','PerformanceMode=1','[ADDON]','AddonPath=.\addons','[INPUT]','KeyOverlay=0,0,0,0','KeyScreenshot=0,0,0,0','[OVERLAY]','TutorialProgress=4') |
        Set-Content -LiteralPath $ini -Encoding Ascii
}
$compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
# The pictures of the guide to the controls: files beside the programs, not in them (docs/pause_menu.md).
[void][IO.Directory]::CreateDirectory((Join-Path $run 'guide'))
Copy-Item -Path (Join-Path $PSScriptRoot 'guide\GUIDE_*.jpg') -Destination (Join-Path $run 'guide') -Force
& $compiler /nologo /target:winexe /platform:x64 /codepage:65001 /optimize+ /reference:System.Windows.Forms.dll /reference:System.Drawing.dll /reference:System.Numerics.dll /reference:System.Web.Extensions.dll /reference:System.IO.Compression.dll /reference:System.IO.Compression.FileSystem.dll "/out:$root\AC6VR.exe" (Join-Path $PSScriptRoot 'Launcher.cs') (Join-Path $PSScriptRoot 'Faults.cs') (Join-Path $PSScriptRoot 'OtherMods.cs') (Join-Path $PSScriptRoot 'SettingsView.cs') (Join-Path $PSScriptRoot 'GuideView.cs') (Join-Path $PSScriptRoot 'GuideText.cs') (Join-Path $PSScriptRoot 'Session.cs') (Join-Path $PSScriptRoot 'SteamStart.cs') (Join-Path $PSScriptRoot 'Graphics.cs') (Join-Path $PSScriptRoot 'GameData.cs') (Join-Path $PSScriptRoot 'GameFiles.cs') (Join-Path $PSScriptRoot 'GamePictures.cs') (Join-Path $PSScriptRoot 'GameScripts.cs') (Join-Path $PSScriptRoot 'GameSounds.cs') (Join-Path $PSScriptRoot 'CatchUp.cs') (Join-Path $PSScriptRoot 'GameDataView.cs') (Join-Path $PSScriptRoot 'HdTextures.cs') (Join-Path $PSScriptRoot 'Support.cs') (Join-Path $PSScriptRoot 'Package.cs')
if ($LASTEXITCODE) { throw 'Launcher build failed' }
$test = Start-Process -FilePath (Join-Path $root 'AC6VR.exe') -ArgumentList '--settings-test' -WindowStyle Hidden -PassThru -Wait
if ($test.ExitCode) { throw 'Settings test failed' }
Write-Output 'Offline profile staged. The Game directory was not modified.'
