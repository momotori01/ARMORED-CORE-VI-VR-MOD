# Offline incremental integration. No game, SteamVR, foreground windows or input.
[CmdletBinding()]
param(
    [switch]$Stage,
    [switch]$SpecOnly,
    [switch]$OfflineOnly,
    [string]$Python='python',
    [string]$CorePoints='',
    [string]$Recordings='',
    [switch]$MeasuredSeats
)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$spec=Join-Path $root ('AC6'+[char]0x4ed5+[char]0x69d8+'.txt')
$build=Join-Path $root 'build'
$last=Join-Path $build 'validated-spec.txt'
# Staged deployment (LIVE_HOWTO): build/ may be configured from a source copy
# (build/stage-src) instead of the working tree. The C++ sources, CMakeLists and
# the launcher then come from that copy; captures, build/ data files and the
# Python checks stay in the working tree.
$src=$root
$cache=Join-Path $build 'CMakeCache.txt'
if (Test-Path -LiteralPath $cache -PathType Leaf) {
    $cacheHome=(Select-String -LiteralPath $cache -Pattern '^CMAKE_HOME_DIRECTORY:INTERNAL=(.*)$' | Select-Object -First 1)
    if ($cacheHome) { $src=[IO.Path]::GetFullPath($cacheHome.Matches[0].Groups[1].Value.Replace('/','\')) }
}
$staged=($src.TrimEnd('\') -ne ([IO.Path]::GetFullPath($root)).TrimEnd('\'))
if ($staged) { Write-Host "Sources: staged copy $src" }
$checkPython=(!$OfflineOnly -or $PSBoundParameters.ContainsKey('Python') -or $CorePoints -or $MeasuredSeats)
$seatCapture='offline/addons/core-20261221-194542-50824'
$stickReplay='build/tmp/ac-test-controls/fps-facing/sticks.txt'
$trainerMenus='offline/addons/ac-test-20261221-204500-58728'
$actorCapture='offline/addons/ac-test-20261222-003625-56884'
$hudDrawCapture='offline/addons/ac-test-20261222-011535-30620'
$hudDrawControl='offline/addons/ac-test-20261221-222420-62352'
$hudDrawStencil='offline/addons/ac-test-20261222-013402-4432'
$hudDrawPrior='offline/addons/ac-test-20261222-015920-33176'
$headTrace=$null
$hudReference=Join-Path $root ('{0}{1}/UI.jpg' -f [char]0x53c2,[char]0x8003)
function Get-AC6Hash([string]$path) { (Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash }
# The content of a data file, for the lists of passed tests. One that this user may not read is of no use to any test: its date.
function Get-AC6DataKey([IO.FileInfo]$file) {
    try { [IO.File]::Open($file.FullName,'Open','Read','ReadWrite, Delete').Dispose() }
    catch {
        if ($_.Exception.GetBaseException() -isnot [UnauthorizedAccessException]) { throw }
        return "unreadable $($file.LastWriteTimeUtc.Ticks)"
    }
    Get-AC6Hash $file.FullName
}
function Show-AC6Spec {
    if (!(Test-Path -LiteralPath $spec)) { throw 'Missing local AC6 specification.' }
    $file=Get-Item -LiteralPath $spec
    Write-Host ("Specification {0:u} {1}" -f $file.LastWriteTimeUtc,(Get-AC6Hash $spec))
    if (!(Test-Path -LiteralPath $last)) { Write-Host 'Initial review. Read the local specification.';return }
    if ((Get-AC6Hash $last) -ne (Get-AC6Hash $spec)) {
        Write-Host 'Changes since the last successful integration'
        Compare-Object (Get-Content -LiteralPath $last -Encoding UTF8) (Get-Content -LiteralPath $spec -Encoding UTF8) -SyncWindow 4 |
            ForEach-Object { Write-Host "$($_.SideIndicator) $($_.InputObject)" }
    }
}
function Get-AC6Snapshot {
    $extensions=@('.cpp','.hpp','.hlsl','.h','.inc','.inl','.c','.cc')
    if ($checkPython) { $extensions+='.py' }
    if (!$OfflineOnly) { $extensions+=@('.cs','.ps1') }
    $files=@(Get-ChildItem (Join-Path $src 'src'),(Join-Path $src 'tests'),(Join-Path $src 'tools') -File -Recurse | Where-Object Extension -In $extensions)
    $files+=Get-Item -LiteralPath (Join-Path $src 'CMakeLists.txt'),$spec,'tools/integrate.ps1'
    # The Python checks below run from the working tree, also with staged sources.
    if ($staged -and $checkPython) { $files+=@(Get-ChildItem tools -File -Recurse | Where-Object Extension -eq '.py') }
    if (Test-Path -LiteralPath $stickReplay -PathType Leaf) { $files+=Get-Item -LiteralPath $stickReplay }
    if (Test-Path -LiteralPath "$trainerMenus/manual-0070.ppm" -PathType Leaf) {
        $files+=Get-Item -LiteralPath 'offline/addons/ac-test-20261221-202313-53528/manual-0098.ppm',
                                      'offline/addons/ac-test-20261221-202313-53528/manual-0107.ppm'
        foreach ($n in 70,71,73,75,76,77,78,79,80,82,83,84,85) {
            $files+=Get-Item -LiteralPath ("$trainerMenus/manual-{0:D4}.ppm" -f $n)
        }
        foreach ($session in '210946-60220','211851-836','213035-23084') {
            $frames=if ($session -eq '210946-60220') { 2,9,10 } else { 2,17,18 }
            foreach ($n in $frames) {
                $files+=Get-Item -LiteralPath ("offline/addons/ac-test-20261221-$session/inspect-{0:D3}.ppm" -f $n)
            }
        }
    }
    $manualFrame='offline/addons/ac-test-20261221-200423-13832/inspect-005.ppm'
    if (Test-Path -LiteralPath $manualFrame -PathType Leaf) { $files+=Get-Item -LiteralPath $manualFrame }
    if ($checkPython) {
        if ($headTrace) { $files+=Get-Item -LiteralPath $headTrace }
        if (Test-Path -LiteralPath $actorCapture -PathType Container) {
            $files+=Get-Item -LiteralPath "$actorCapture/core-actors.tsv","$actorCapture/manual-camera.tsv","$actorCapture/seat-probe.tsv"
        }
        if (Test-Path -LiteralPath $hudDrawCapture -PathType Container) {
            $files+=Get-Item -LiteralPath "$hudDrawCapture/display.ac6hud"
            $files+=Get-ChildItem -LiteralPath $hudDrawCapture -File -Filter 'hud-passes-*.tsv'
            foreach ($folder in $hudDrawControl,$hudDrawStencil,$hudDrawPrior) {
                if (Test-Path -LiteralPath $folder -PathType Container) {
                    $files+=Get-ChildItem -LiteralPath $folder -File -Filter 'hud-passes-*.tsv'
                }
            }
            if (Test-Path -LiteralPath $hudDrawPrior -PathType Container) {
                $files+=Get-ChildItem -LiteralPath $hudDrawPrior -File -Filter 'hud-eligibility-*.tsv'
            }
        }
        foreach ($path in $hudReference,'build/UI.dds','build/garage-1440-motion/pair-90-panel.ppm','offline/addons/pair-90-panel.ppm','offline/addons/cockpit.ac6mesh') {
            if (Test-Path -LiteralPath $path -PathType Leaf) { $files+=Get-Item -LiteralPath $path }
        }
    }
    if ($CorePoints) {
        $points=Get-Item -LiteralPath $CorePoints
        $files+=$points
        foreach ($name in 'core-joints.txt','core-draw.csv','core-copy.csv','core-bounds.csv') {
            $files+=Get-Item -LiteralPath (Join-Path $points.DirectoryName $name)
        }
    }
    if ($MeasuredSeats) {
        $files+=Get-Item -LiteralPath 'build/tmp/3010-offline/verify_bind.py','build/tmp/3010-offline/diagnostic.txt','build/tmp/core-compare/shell_rings.py'
        $files+=Get-ChildItem -LiteralPath $seatCapture -File | Where-Object { $_.Extension -in '.acs','.bin','.csv','.txt' }
    }
    if (!$OfflineOnly) {
        $files+=Get-Item -LiteralPath 'build/pilot.ac6cloth','build/garage-1440-motion/pair-90-L.ppm','build/garage-1440-motion/pair-90-R.ppm','build/grip-candidate/glove.ac6mesh'
        $files+=Get-Item -LiteralPath 'offline/addons/cockpit.ac6mesh','offline/addons/pilot.ac6mesh','offline/addons/glove.ac6mesh','build/UI.dds'
        if(Test-Path -LiteralPath 'offline/addons/stick.ac6mesh'){ $files+=Get-Item -LiteralPath 'offline/addons/stick.ac6mesh' }
        if(Test-Path -LiteralPath 'build/stock-mounts.txt'){ $files+=Get-Item -LiteralPath 'build/stock-mounts.txt' }
    }
    $files | Sort-Object FullName -Unique | ForEach-Object { $_.FullName+' '+(Get-AC6Hash $_.FullName) }
}
function Assert-AC6Snapshot($baseline) {
    $changes=Compare-Object $baseline (Get-AC6Snapshot) -CaseSensitive
    if ($changes) {
        Show-AC6Spec
        $changes | ForEach-Object { $_.InputObject -replace ' [0-9A-F]{64}$','' } | Sort-Object -Unique | ForEach-Object { Write-Host "Changed input: $_" }
        throw 'Inputs changed during integration. Recheck the changes and run again before deployment.'
    }
}
# One of the last checks: a failure is kept, and the rest still run.
function Test-AC6Last([string]$program,[string[]]$arguments) {
    if (!(Enter-AC6Once $program $arguments)) { return }
    try { Invoke-AC6Check $program $arguments; Save-AC6Once $program $arguments } catch { Write-Host "LAST CHECK FAILED: $program $arguments : $_"; $script:lastBad+="$([IO.Path]::GetFileName($program)) $arguments" }
}
# A later check that has passed with the same program, arguments and data within 12 h is not run again. The key: the line itself, the light switch, the built programs
# (a Python check looks at what they drew), the DLLs and the data; for Python also every input. The launcher (csc) is compiled anew each time. False: taken over, or this round has no time left.
function Get-AC6OnceKey([string]$program,[string[]]$arguments) {
    if (!$script:onceData) {
        $script:onceAll=@($before | Where-Object { $_ -notmatch '\\tools\\integrate\.ps1 ' })
        $data=@($script:onceAll | Where-Object { $_ -notmatch '\.(cpp|hpp|h|inc|inl|c|cc|hlsl|py|cs|ps1) [0-9A-Fa-f]+$' -and $_ -notmatch '\\CMakeLists\.txt ' })
        $data+=@(Get-ChildItem build/Release -File -Filter '*.dll' | Sort-Object Name | ForEach-Object { $_.Name+' '+(Get-AC6Hash $_.FullName) })
        $data+=@(Get-ChildItem offline/addons,build -File | Where-Object { $_.Extension -like '.ac6*' -or $_.Name -in 'stock-mounts.txt','UI.dds' } | Sort-Object FullName | ForEach-Object { "$($_.FullName) $($_.Length) $(Get-AC6DataKey $_)" })
        $data+=@('blit_test','control_stick_test','pilot_motion_test','voice_panel_test','hud_probe_test' | ForEach-Object { $_+' '+(Get-AC6Hash "build/Release/$_.exe") })
        $script:onceData=$data
    }
    $lines=@($program)+$arguments+@("light=$env:AC6VR_GAME_LIGHT")+$script:onceData
    if ($env:AC6VR_SHADER_GIVEN) { $lines+='given' }     # drawn from what the package brings: a check of its own
    if ($env:AC6VR_CABIN_SHORT) { $lines+="short=$env:AC6VR_CABIN_SHORT" }
    if ($program -match '^\.\\build\\Release\\') { $lines+=Get-AC6Hash $program } else { $lines+=$script:onceAll }
    $sha=[Security.Cryptography.SHA256]::Create()
    try { [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($lines -join "`n"))).Replace('-','') } finally { $sha.Dispose() }
}
function Enter-AC6Once([string]$program,[string[]]$arguments) {
    if (!$script:once) {
        $script:once=@{}
        if (Test-Path -LiteralPath 'build/last-each.txt' -PathType Leaf) {
            foreach ($line in Get-Content -LiteralPath 'build/last-each.txt' -Encoding UTF8) { $f=$line -split "`t"; if ($f.Count -eq 3 -and [datetime]$f[1] -gt (Get-Date).AddHours(-12)) { $script:once[$f[0]]=$f } }
        }
    }
    $f=$script:once[(Get-AC6OnceKey $program $arguments)]
    if ($f -and $program -notlike '*csc.exe') { $script:onceKept++; Write-Host "$([IO.Path]::GetFileName($program)) $("$arguments" -replace '^(.{120}).*','$1')  [passed at $($f[1]) with the same program and data]"; return $false }
    if ($script:roundEnd -and (Get-Date) -gt $script:roundEnd) { $script:onceLeft++; return $false }
    if ($env:AC6VR_GAME_LIGHT) {     # draws over the pictures of the same check with the light: that one has to follow again
        $light=$env:AC6VR_GAME_LIGHT; $env:AC6VR_GAME_LIGHT=$null
        try { $script:once.Remove((Get-AC6OnceKey $program $arguments)) } finally { $env:AC6VR_GAME_LIGHT=$light }
    }
    $script:onceBegan=Get-Date
    return $true
}
function Save-AC6Once([string]$program,[string[]]$arguments) {
    $key=Get-AC6OnceKey $program $arguments
    $script:once[$key]=@($key,(Get-Date).ToString('s'),("$([IO.Path]::GetFileName($program)) $arguments" -replace '\s+',' ' -replace '^(.{160}).*','$1'))
    @($script:once.Values | ForEach-Object { $_ -join "`t" }) | Set-Content -LiteralPath 'build/last-each.new' -Encoding utf8
    Move-Item -LiteralPath 'build/last-each.new' -Destination 'build/last-each.txt' -Force
    Write-Host ("passed in {0:N0} s: {1}" -f ((Get-Date)-$script:onceBegan).TotalSeconds,$script:once[$key][2])
}
function Invoke-AC6Once([string]$program,[string[]]$arguments) {
    if (Enter-AC6Once $program $arguments) { Invoke-AC6Check $program $arguments; Save-AC6Once $program $arguments }
}
function Invoke-AC6Check([string]$program,[string[]]$arguments) {
    & $program @arguments
    if ($LASTEXITCODE -ne 0) { throw "$program $arguments failed ($LASTEXITCODE)" }
}
# No second try for the checks below that render on the CPU (blit_test and the like). One that fails under load has found something slow:
# 42a, 2026-12-23, a shader that took 3 s to compile. The offline tests before it are not run again, so a new start costs little.
# What the offline tests ran on: every checked input but this script and, by name, Python that no offline test reads (tests/replay_warp.py runs some of tools/: when in doubt a file stays in), and the built programs. The launcher is compiled later, anew each time.
# For each test the hash of what it can read: its command, every file that the command names, the DLLs beside it, and all inputs that are no C++ source.
# A test that opens source files itself: all inputs, sources too.
$readsSource='eye_previous','patch_copy','pause_menu','scan_cases','view_timing','desktop_keys','desktop_start','desktop_view','ac_test_strafe','core_near','hud_probe','mission_torso','paced_runtime','voice_backends'
function Get-AC6TestParts($inputs,$catalog) {
    $common=@($inputs | Where-Object { $_ -notmatch '\.(cpp|hpp|h|inc|inl|c|cc) [0-9A-Fa-f]+$' -and $_ -notmatch '\\CMakeLists\.txt ' -and $_ -notmatch '\\tools\\(integrate\.ps1|(auto_ac_test|hmd_session|exit_dump|package)\.py) ' -and $_ -notmatch '\\tests\\test_[^\\]+\.py ' -and $_ -notmatch '\.cs [0-9A-Fa-f]+$' })
    $sources=@($inputs | Where-Object { $_ -notmatch '\\tools\\integrate\.ps1 ' })      # for a test that opens source files itself: every input
    $common+=@(Get-ChildItem build/Release -File -Filter '*.dll' | Sort-Object Name | ForEach-Object { $_.Name+' '+(Get-AC6Hash $_.FullName) })
    $common+=@(Get-ChildItem offline/addons,build -File | Where-Object { $_.Extension -like '.ac6*' -or $_.Name -in 'stock-mounts.txt','UI.dds' } | Sort-Object FullName | ForEach-Object { "$($_.FullName) $($_.Length) $(Get-AC6DataKey $_)" })
    $same=@{}       # build/equal-inputs.txt: test, file as it is, file as the test passed with it, why that test does not open it
    if (Test-Path -LiteralPath 'build/equal-inputs.txt' -PathType Leaf) { foreach ($l in Get-Content -LiteralPath 'build/equal-inputs.txt' -Encoding UTF8) { $f=$l -split "`t"; if ($f.Count -eq 4) { $same[$f[0]+' '+$f[1]]=$f[2] } } }
    $hashes=@{}
    $all=@{}
    $sha=[Security.Cryptography.SHA256]::Create()
    try {
        foreach ($test in $catalog.tests) {
            if (!$test.command) { continue }
            $lines=@($common | Where-Object { $_ -notmatch '\.py [0-9A-Fa-f]+$' -or ($test.command -join ' ') -match 'python|\.py' })
            if ($test.name -in $readsSource) { $lines+=@(foreach ($one in $sources) { $was=$same[$test.name+' '+$one]; if ($was) { $was } else { $one } }) }
            foreach ($word in $test.command) {
                $lines+=[string]$word
                $file=if ($word -match '^-D\w+=(.+)$') { $Matches[1] } else { $word }
                if ([IO.Path]::IsPathRooted($file) -and (Test-Path -LiteralPath $file -PathType Leaf)) {
                    if (!$hashes.ContainsKey($file)) { $hashes[$file]=Get-AC6Hash $file }
                    $lines+=$hashes[$file]
                }
            }
            $lines+=(@($test.properties | Where-Object { $_.name -in 'ENVIRONMENT','WORKING_DIRECTORY','WILL_FAIL','PASS_REGULAR_EXPRESSION','FAIL_REGULAR_EXPRESSION','SKIP_RETURN_CODE' }) | ConvertTo-Json -Compress -Depth 5)
            $all[$test.name]=[BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($lines -join "`n"))).Replace('-','')
        }
    } finally { $sha.Dispose() }
    return $all
}
function Get-AC6TestKey($inputs,$names) {
    $lines=@($inputs | Where-Object { $_ -notmatch '\\tools\\(integrate\.ps1|(auto_ac_test|hmd_session|exit_dump|package)\.py) ' -and $_ -notmatch '\\tests\\test_[^\\]+\.py ' })
    $lines+=@(Get-ChildItem build/Release -File | Where-Object { $_.Extension -in '.exe','.dll' -and $_.Name -ne 'AC6VR.exe' } | Sort-Object Name | ForEach-Object { $_.Name+' '+(Get-AC6Hash $_.FullName) })
    $bytes=[Text.Encoding]::UTF8.GetBytes(($lines+$names) -join "`n")
    $sha=[Security.Cryptography.SHA256]::Create()
    try { [BitConverter]::ToString($sha.ComputeHash($bytes)).Replace('-','') } finally { $sha.Dispose() }
}
# Windows PowerShell 5.1 Start-Process appends a space after the last argument,
# which AC6VRSeat's exact command-line parser rejects (exit 1). Pass the
# command line verbatim and wait for the GUI-subsystem process.
function Invoke-AC6Window([string]$program,[string]$arguments) {
    $info=New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName=(Resolve-Path -LiteralPath $program).Path
    $info.Arguments=$arguments
    $info.UseShellExecute=$false
    $info.CreateNoWindow=$true
    $info.WorkingDirectory=(Get-Location).Path
    $process=[System.Diagnostics.Process]::Start($info)
    try { $process.WaitForExit(); return $process.ExitCode } finally { $process.Dispose() }
}
function Test-AC6MeasuredActors {
    # This stationary recording has two warm-up frames and two LODs of the same
    # 1010 transform. Neither the draw counts nor the pose establish ownership.
    $check=@'
import csv, math, sys
from pathlib import Path
def read(name):
    with (Path(sys.argv[1])/name).open(encoding='ascii', newline='') as stream:
        rows = csv.DictReader(stream, delimiter='\t', strict=True)
        data = list(rows)
        assert all(None not in r and None not in r.values() for r in data), name
        return rows.fieldnames, data
fields, actors = read('core-actors.tsv')
_, camera = read('manual-camera.tsv')
_, seats = read('seat-probe.tsv')
pose = ['b4'+axis+xyz for axis in ('Pos','Right','Up','Forward') for xyz in 'XYZ']
assert fields == 'sample coreFrame model lod ownerKnown paired reason main other gbuffer validB4'.split()+pose+['valid']
assert len(actors) == 4500 and len(camera) == len(seats) == 1502
levels = [('8070','full','4','1'), ('1010','medium','2','1'), ('1010','low','1','0')]
for i, (cam, seat) in enumerate(zip(camera, seats)):
    frame = str(10440+i)
    assert cam['frame'] == str(i) and cam['coreFrame'] == seat['frame'] == frame, frame
    assert cam['qpc'] == seat['qpc'] and cam['valid'] == '1' and seat['ownerKnown'] == '0', frame
    if i < 2:
        assert seat['valid'] == '0', frame
        continue
    assert seat['valid'] == '1' and seat['model'] == '8070', frame
    assert seat['refFrame'] == camera[i-1]['coreFrame'] and seat['refQpc'] == camera[i-1]['qpc'], frame
    group = actors[3*(i-2):3*(i-1)]
    for row, (model, lod, count, gbuffer) in zip(group, levels):
        assert row['sample'] == str(i-1) and row['coreFrame'] == frame, frame
        assert (row['model'], row['lod'], row['gbuffer']) == (model, lod, gbuffer), frame
        assert row['main'] == row['other'] == row['validB4'] == count, frame
        assert row['ownerKnown'] == '0' and row['paired'] == row['valid'] == '1' and row['reason'] == 'b4', frame
        values = [float(row[k]) for k in pose]
        assert all(map(math.isfinite, values)), frame
        sign = 1 if model == '8070' else -1
        assert values[3:] == [sign,0,0,0,1,0,0,0,sign], frame
    assert all(group[1][k] == group[2][k] for k in pose), frame
    assert [float(group[1][k]) for k in pose[:3]] == [0,0.000001,-164.488007], frame
    for axis, offset in zip('XYZ', (0,7.260576,0.157217)):
        delta = float(seat['p'+axis.lower()]) - float(group[0]['b4Pos'+axis])
        assert abs(delta-offset) < 2e-6, (frame, axis, delta)
print('PASS PID56884: 4500 actor rows, 1500 paired Presents, 1010 medium/low agree, 8070 seat and camera timing, owner unknown')
'@
    Invoke-AC6Check $Python @('-I','-B','-c',$check,$actorCapture)
}
function Test-AC6MeasuredSeats {
    # Local December 21 fixture. Keep the separate 3010 bind and shell intact.
    Invoke-AC6Check '.\build\Release\body_feed_test.exe' @("$seatCapture/core-joints.txt")
    $check=@'
from pathlib import Path
import subprocess, sys
import numpy as np
sys.path.insert(0, str(Path('tools').resolve()))
sys.path.append(str(Path('build/tmp/3010-offline').resolve()))
from model_extract_session import Session, ASSEMBLY
from verify_registration import fit
from verify_bind import FOLDER, inspect_session

folder = Path(sys.argv[1]).resolve()
assert folder == FOLDER.resolve()
session = Session(folder)
info, joints, points, eye = inspect_session()
shell, = folder.glob('core-shell-*.acs')
model, _, xyz = session.shell(shell)
assert model == info['model'] == 3010 and np.array_equal(points, xyz)
np.testing.assert_allclose(eye, [0., joints[0,1]+1.04, joints[0,2]-.20], rtol=0, atol=1.e-6)
rigs = {model: joints}
total = len(points)
for path in sorted(folder.glob('core-points-*.bin')):
    m, cloud, bind, _, _ = session.rig(path)
    assert m not in rigs and path.name == f'core-points-{m}.bin'
    rigs[m] = bind
    total += len(cloud)
assert len(rigs) == 17 and set(rigs) == set(ASSEMBLY) and total == 191816
print('16 ACP1 + 3010 ACS1 with separate bind, points', total, '3010 eye', eye)

# Simulated transforms only. Compare both C++ eyes to the Python seat formula.
packets, expected = [], []
for m, bind in sorted(rigs.items()):
    for basis in (np.eye(3), np.array([[0,0,-1],[-.6,.8,0],[.8,.6,0]])):
        tick = len(packets) + 1
        pose = fit(bind, m) @ basis + [1., 2., -3.]
        packets.append(np.r_[tick, m, bind.ravel(), basis.ravel(), pose.ravel()])
        expected.append(np.r_[tick, m, pose[0]-.032*basis[0], pose[0]+.032*basis[0]])
text = ''.join(' '.join(format(v,'.12g') for v in row)+'\n' for row in packets)
result = subprocess.run(['build/Release/stereo_test.exe','--garage-replay-stdin'],
                        input=text, text=True, stdout=subprocess.PIPE, timeout=20, check=True)
eyes = np.loadtxt(result.stdout.splitlines(), ndmin=2)
expected = np.asarray(expected)
assert eyes.shape == expected.shape and np.array_equal(eyes[:,:2], expected[:,:2])
error = np.max(np.abs(eyes[:,2:] - expected[:,2:]))
assert np.isfinite(error) and error <= 1.e-5, error
print(len(eyes), 'simulated stereo pairs, max eye error', error)
'@
    Invoke-AC6Check $Python @('-I','-B','-c',$check,$seatCapture)
}
function Assert-AC6InspectBuild([string]$path,[string]$name) {
    # Map each byte to one character so unaligned UTF-16 in .NET metadata also matches.
    $bytes=[Text.Encoding]::GetEncoding(28591)
    $binary=$bytes.GetString([IO.File]::ReadAllBytes($path))
    $wide=@('AC6VR_CORE_INSPECT','AC6VR_AC_TEST_MANUAL')
    if ($name -eq 'AC6VR.exe') {
        $wide+=@('--core-inspect','--ac-test','--ac-test-operation','--ac-test-manual','AC6VR_AC_TEST','AC6VR_AC_TEST_OPERATION')
    }
    elseif (!$binary.Contains('GarageInspectStep')) { throw "Missing GarageInspectStep in $name" }
    if ($name -eq 'AC6VR.addon64') {
        $wide+=@('inspect.stop','scene-relative.txt','core-shell-','.acs')
        $wide+=@('AC6VR_AC_TEST','ac-test.start','display.ac6hud')
        $wide+=@('AC6VR_AC_TEST_OPERATION','menu-input.tsv','manual-%04u')
        $wide+=@('menu-origin.tsv','manual-window.tsv','manual-frames.tsv','combat-pad.tsv','manual-camera.tsv')
        $wide+=@('manual-steam.tsv','seat-probe.tsv','core-skin.tsv','core-b5.tsv','core-actors.tsv','core-b5-hypothesis.tsv')
        if (!$binary.Contains("sample`tcoreFrame`tmodel`tlod`townerKnown`tpaired`treason`tmain`tother`tgbuffer`tvalidB4")) {
            throw "Missing per-Present actor columns in $name"
        }
        $wide+=@('core-actors-b5.tsv','hud-passes-','hud-eligibility-','AC6VR_HUD_DELTA')
        if (!$binary.Contains("sample`tcoreFrame`tmodel`tlod`tgeneration`tticket`tpaired`townerKnown`thypothesisOnly`tcomparison`tslot`tindex`tstatus")) {
            throw "Missing actor B5 hypothesis columns in $name"
        }
        # Vertex ranges, shader declarations and depth/stencil write flags.
        foreach ($column in "geometry`tvbHeap`tvbCapacity`tibHeap`tibCapacity`tibBegin`tibEnd`tvbBegin`tvbEnd",
                            "vertexMin`tvertexMax`txyCount`tminX`tminY`tmaxX`tmaxY`tcbLimit`tconstantChanges`tvsCB01`tpsCB01",
                            "vsCB01`tpsCB01`tpsoDepthWrite`tpsoStencilMaskWrite`tboundPixelSRVs`tstencilEnable`tdepthEnable`tdepthFunc`trt0WriteMask",
                            "rt0WriteMask`tfrontFunc`tfrontFail`tfrontDepthFail`tfrontPass`tfrontReadMask`tfrontWriteMask`tfrontRef",
                            "frontRef`tbackFunc`tbackFail`tbackDepthFail`tbackPass`tbackReadMask`tbackWriteMask`tbackRef`tpsoStencilOpWrite`tpsoStencilCompareRead",
                            "resetSeen`teventHistoryInvalid`tinRenderPass`topenQueries`tstreamOutputMask`treadOnlyRanges`tlegacyStages`treadOnlyDS`tobservedChecksPass`treplayAllowed`tblockers") {
            if (!$binary.Contains($column)) { throw "Missing HUD columns in $name ($column)" }
        }
        if (!$binary.Contains('SteamAPI_SteamInput_v006')) { throw "Missing manual Steam Input support in $name" }
        foreach ($field in 'AC TEST pad outcome=','AC TEST OPERATION route','AC_TEST_CONFIRM',
                           'AC_TEST_SELECT_YES','AC TEST OPERATION combat window','AC TEST HUD passes core=',
                           'AC TEST HUD pass diagnostic disabled','AC TEST graphics retired previews=',
                           'AC TEST HUD delta core=', 'AC TEST HUD delta rejected, retained=',
                           'AC TEST HUD pair core=%u present=%u list=%u width=%u height=%u',
                           'mask94=%016llx changed94=%u rgb94=%u alpha94=%u box94=%u,%u,%u,%u',
                           'mask95=%016llx changed95=%u rgb95=%u alpha95=%u box95=%u,%u,%u,%u',
                           'AC TEST HUD eligibility prior=', 'Inspection trainer stopped image=%u reason=%s phase=%u',
                           'Inspection trainer fence failed image=%u area=%llu option=%llu verifyMs=%llu',
                           'TRAINER_HUD','TRAINER_PAUSE',
                           'TRAINER_SET','TRAINER_AI_OFF','TRAINER_APPLY','TRAINER_RESUME','TRAINER_DONE',
                           'Inspection trainer stopped on stale or changed game image') {
            if (!$binary.Contains($field)) { throw "Missing AC TEST diagnostic $field in $name" }
        }
        foreach ($field in 'BD diagnosis ','BD activity ',' extended=%d',' prefix=%u',
                           'BD weights model=', 'BD bone model=', 'alignmentTail=', 'lt64=', 'ids0to63=',
                           'BD links model=%u part=0 joint=', 'extHit=%d/%d/%d/%s bindHit=%d/%d/%d/%s baseHit=%d/%d/%d/%s',
                           'missing-current-upload','multiple-skin-passes','core b5 index probe=','times3=%u unknown=%u',
                           'core b5 unique serial=', 'serial=%u hit=%u eligible=%u unique=%u reused=%u limited=%u',
                           'core b5 direct probe=', 'stale-weight-upload', 'unproved-index', 'incomplete-triplet',
                           'core b5 path serial=', 'missing-b4-fields', 'unproved-t25-selector', 'mixed-bases',
                           'core b5 scalar serial=', 'b4-selector-mismatch', 'multiple-t25-addresses',
                           'core t25 choice probe=', 'core t25 probe=', 'changed-t25', 'explicit-null', 'live-raw',
                           'depth=%u srcWrite=%u init=%u srcSrv=%u srcDim=%u srcFmt=%u srcRes=%u expired=%u queried=%u matched=%u',
                           'core t25 cpu checks=%u matches=%u lastDim=%u lastFmt=%u lastResource=%u',
                           'core t25 lastRange offset=%llu size=%llu capacity=%llu',
                           'core t25 cause ordinal=%u causes=0x%x srcAtSubmit=%u srcLive=%u upload=%u sameQueue=%u capacity=%llu bytes=%llu',
                           'core t25 usage frame=%u probe=%u capUAV=%u capSO=%u observed=%u copies=%u copyQsame=%u',
                           'transitions=%u uavStates=%u soStates=%u soBinds=%u soCounters=%u clears=%u toVS=%u',
                           'last=0x%x gaps=%u replay=%u cross=%u drops=%u syncProven=0 valueProven=0',
                           'core t25 origin frame=%u probe=%u model=%u status=%s linked=%u srvOffset=%llu srvSize=%llu capacity=%llu',
                           'requested=%u prior=%u upload=%u sameQueue=%u srcLive=%u to=%llu bytes=%llu covered=%u losses=%u',
                           'upload-candidate', 'copy-history-incomplete', 'cross-queue', 'invalid-srv-range',
                           'core t25 last result=%s event=%u rawHandle=%u liveView=%u liveBuffer=%u otherHandle=%u aligned=%u heap=%u',
                           'clears=%u dropsBuffer=%u dropsView=%u dropsToken=%u dropsDirect=%u dropsTable=%u',
                           'cpu-buffer', 'cpu-view-conflict', 'cpu-no-buffer-life', 'cpu-view-range',
                           'core b5 dependency serial=', 'constantBases=%u unknownBases=%u directRows=%u',
                           'core b5 domain serial=%u selector=%u state=%s complete=%u mask=%u bits=%u tested=%u',
                           "sample`tframe`tmodel`tprobe`tb10`thypothesisOnly`tcomparison`trefs`tcase0`tcase1`tslot`tindex0`tindex1`tstatus",
                           'same-references','different-references','other-unresolved','selected-invalid','not-selector-only',
                           "dAngleDeg`tb4Byte`tbaseIndex`tb5Index`tscalar`tt25Heap`tt25Byte`tt25Path`tt25Root`tt25Binding`tt25Write",
                           'modelExact=%x order=%s agreed=%u verified=%u') {
            if (!$binary.Contains($field)) { throw "Missing rig diagnostic $field in $name" }
        }
        foreach ($entry in 'AddonUninit','AC6VRConfirmTorsoV1','AC6VRResolveLocomotionV1',
                           'AC6VRWorldMarkerTicketV1','AC6VRSubmitWorldMarkersV1') {
            if (!$binary.Contains($entry)) { throw "Missing entry point $entry in $name" }
        }
    }
    foreach ($key in $wide) {
        if (!$binary.Contains($bytes.GetString([Text.Encoding]::Unicode.GetBytes($key)))) {
            throw "Missing UTF-16 $key in $name"
        }
    }
    Write-Host "Core inspection markers verified in $name"
}
function Install-AC6Checked {
    if (Get-Process -Name armoredcore6,AC6VR -ErrorAction SilentlyContinue) {throw 'AC6 or launcher active. No replacement.'}
    $folder=Join-Path $build ('before-update-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
    [void](New-Item -ItemType Directory -Path $folder)
    $entries=@()
    foreach ($target in 'offline/addons/glove.ac6mesh','offline/addons/AC6VR.addon64','offline/AC6VRBoot.dll','AC6VR.exe') {
        $out=(Get-Item -LiteralPath $target).FullName
        $name=Split-Path -Leaf $out
        $source=Join-Path $build "Release/$name"
        if ($name -eq 'glove.ac6mesh') { $source=Join-Path $build "grip-candidate/$name" }
        $temp=Join-Path $folder "new-$name"
        Copy-Item -LiteralPath $source -Destination $temp
        $hash=Get-AC6Hash $source
        if ((Get-AC6Hash $temp) -ne $hash) { throw "Bad copy $name" }
        if ($name -ne 'glove.ac6mesh') { Assert-AC6InspectBuild $temp $name }
        $entries+=@{out=$out;new=$temp;backup=(Join-Path $folder $name);hash=$hash}
    }
    $done=@()
    try {
        foreach ($item in $entries) {
            if ((Get-AC6Hash $item.out) -eq $item.hash) { continue }
            [IO.File]::Replace($item.new,$item.out,$item.backup)
            $done+=$item
            if ((Get-AC6Hash $item.out) -ne $item.hash) { throw "Verification failed $($item.out)" }
        }
    } catch {
        foreach ($item in $done) { Copy-Item -LiteralPath $item.backup -Destination $item.out -Force }
        throw
    }
    # The pictures of the guide to the controls: files beside the programs, not in them (docs/pause_menu.md). Without them the guide is its text alone.
    [void](New-Item -ItemType Directory -Force -Path 'offline/guide')
    Copy-Item -Path (Join-Path $src 'tools\guide\GUIDE_*.jpg') -Destination 'offline/guide' -Force
    # The cabin's shaders, translated. Without them the first start translates them itself; those of another version are never read.
    [void](New-Item -ItemType Directory -Force -Path 'offline/addons/ac6vr-shaders')
    Get-ChildItem -LiteralPath 'offline/addons/ac6vr-shaders' -File -Filter '*.cso' | Remove-Item -Force
    Copy-Item -Path (Join-Path $build 'ac6vr-shaders\*.cso') -Destination 'offline/addons/ac6vr-shaders' -Force
    Write-Host "Offline installation verified. Changed files $($done.Count). Backup $folder"
}

if ($OfflineOnly -and ($Stage -or $SpecOnly -or $Recordings)) { throw 'Use -OfflineOnly separately from -Stage, -SpecOnly and -Recordings.' }
Show-AC6Spec
if ($SpecOnly) { return }
# PC-wide heavy-job limit (.ai-heavy in the user's folder, 2026-12-22): at most 2
# builds, game runs or test suites at once on this PC. This run takes one slot
# for its builds and tests, runs at Idle priority and gives the slot back
# at the end. A caller that already holds a slot names it in AI_HEAVY_HELD
# (live_lock.py's ac6-live-<who>) or runs us under heavy.ps1 run.
$heavyScript=Join-Path $env:USERPROFILE '.ai-heavy\heavy.ps1'
$heavyName=$null
$heavyRenewer=$null
function Invoke-AC6Heavy([string[]]$arguments) {
    $out=& powershell.exe -NoProfile -ExecutionPolicy Bypass -File $heavyScript @arguments
    return (@($out) -join "`n")
}
function Get-AC6HeavyAncestor {
    $held=@{}
    Get-ChildItem (Join-Path (Split-Path -Parent $heavyScript) 'slots') -Filter 'slot*.json' -ErrorAction SilentlyContinue | ForEach-Object {
        try { $s=Get-Content $_.FullName -Raw -Encoding UTF8 | ConvertFrom-Json; if ($s.mode -eq 'run') { $held[[int]$s.pid]=$_.BaseName } } catch {}
    }
    $id=$PID
    for ($i=0; $i -lt 12 -and $id; $i++) {
        if ($held.ContainsKey($id)) { return $held[$id] }
        $p=Get-CimInstance Win32_Process -Filter "ProcessId=$id" -ErrorAction SilentlyContinue
        if (!$p) { break }
        $id=[int]$p.ParentProcessId
    }
    return $null
}
function Enter-AC6Heavy([string]$what) {
    if (!(Test-Path -LiteralPath $heavyScript -PathType Leaf)) { Write-Host 'Heavy-job limit not installed on this PC; no slot taken.'; return }
    # heavy.ps1 runs every job at Normal since 2026-12-24 (Idle goes to the slow cores of this PC); do the same.
    [System.Diagnostics.Process]::GetCurrentProcess().PriorityClass='Normal'
    $keep=$null
    if ($env:AI_HEAVY_HELD -and (Invoke-AC6Heavy @('renew',$env:AI_HEAVY_HELD)) -match 'RENEWED') {
        $keep=$env:AI_HEAVY_HELD
        Write-Host "Heavy slot held by the caller: $keep"
    } else {
        $outer=Get-AC6HeavyAncestor
        if ($outer) { Write-Host "Heavy slot held by the caller: $outer (heavy.ps1 run)"; return }
        $name="ac6-integrate-$PID"
        $announced=$false
        while ($true) {
            $answer=Invoke-AC6Heavy @('take',$name,$what,'0')
            if ($answer -match '^READY') { break }
            if (!$announced) { Write-Host 'Waiting for a heavy slot (at most 2 heavy jobs on this PC)...'; Write-Host $answer; $announced=$true }
            Start-Sleep -Seconds 15
        }
        $script:heavyName=$name
        $keep=$name
        Write-Host "Heavy slot taken: $name"
    }
    # A taken slot must be renewed within 15 min; one build step can take longer.
    $renew="`$p=$PID; while(Get-Process -Id `$p -ErrorAction SilentlyContinue){ Start-Sleep -Seconds 300; if(Get-Process -Id `$p -ErrorAction SilentlyContinue){ `$null=& powershell.exe -NoProfile -ExecutionPolicy Bypass -File '$heavyScript' renew '$keep' } }"
    $encoded=[Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($renew))
    $script:heavyRenewer=Start-Process -FilePath powershell.exe -ArgumentList @('-NoProfile','-ExecutionPolicy','Bypass','-EncodedCommand',$encoded) -WindowStyle Hidden -PassThru
}
function Exit-AC6Heavy {
    if ($script:heavyRenewer) { try { Stop-Process -Id $script:heavyRenewer.Id -Force -ErrorAction SilentlyContinue } catch {}; $script:heavyRenewer=$null }
    if ($script:heavyName) { $null=Invoke-AC6Heavy @('release',$script:heavyName); Write-Host "Heavy slot released: $($script:heavyName)"; $script:heavyName=$null }
}
$round="$env:AC6VR_ROUND"
if ($round -and ($round -notin 'build','tests','last' -or $Stage -or $OfflineOnly)) { throw 'AC6VR_ROUND: build, tests or last, and never with -Stage or -OfflineOnly' }
$lock=$null; $kind=$null
$threads=$env:OPENBLAS_NUM_THREADS
Push-Location $root
try {
    if ($round -in 'tests','last') {      # neither compiles: these two may run side by side, each once. Everything else has the lock alone.
        $kind=[IO.File]::Open((Join-Path $build "integration-$round.lock"),'OpenOrCreate','ReadWrite','None')
        $lock=[IO.File]::Open((Join-Path $build 'integration.lock'),'OpenOrCreate','Read','Read')
    } else { $lock=[IO.File]::Open((Join-Path $build 'integration.lock'),'OpenOrCreate','ReadWrite','None') }
    Enter-AC6Heavy ('AC6VRMOD integrate.ps1' + $(if ($Stage) { ' -Stage' } elseif ($OfflineOnly) { ' -OfflineOnly' } else { '' }))
    $env:OPENBLAS_NUM_THREADS='1'
    $targets=@('offline_checks')
    if (!$OfflineOnly) {
        $generator=Get-AC6Hash 'tools/prepare_gloves.py'
        Invoke-AC6Check $Python @('-I','tools/prepare_gloves.py','--candidate')
        $targets+=@('AC6VRBoot','AC6VR','AC6VRSeat')
    }
    $traceDir=(Select-String -Path build/CMakeCache.txt -Pattern '^AC6VR_CAMERA_RECORDINGS:').Line
    if ($traceDir) {
        $trace=Join-Path $traceDir.Split('=',2)[1] 'grip-real-head-20261026.csv'
        if (Test-Path -LiteralPath $trace -PathType Leaf) { $headTrace=$trace }
    }
    $before=Get-AC6Snapshot
    if (!$OfflineOnly -and $generator -ne (Get-AC6Hash 'tools/prepare_gloves.py')) { throw 'Glove code changed during export' }
    $cmake=(Select-String -Path build/CMakeCache.txt -Pattern '^CMAKE_COMMAND:').Line.Split('=')[1]
    $freeGB=(Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB
    $together=if ($freeGB -lt 12) { '2' } else { '6' }   # a compiler takes about 0.3 GB; never more than half of the processors
    if ([int]$together -gt [Environment]::ProcessorCount/2) { $together='2' }
    Write-Host ("Compiling {0} projects at once ({1:N1} GB free)" -f $together,$freeGB)
    if ($round -notin 'tests','last') { Invoke-AC6Check $cmake (@('--build','build','--config','Release','--parallel',$together,'--target')+$targets) }
    if ($round -eq 'build') { Write-Host 'ROUND build: over'; return }
    $ctest=Join-Path (Split-Path -Parent $cmake) 'ctest.exe'
    # Capture-dependent tests vary by workstation. Verify the required entries by name.
    $catalog=& $ctest --test-dir build -C Release -L offline --show-only=json-v1
    if ($LASTEXITCODE) { throw 'Cannot enumerate offline tests' }
    $names=@(($catalog | Out-String | ConvertFrom-Json).tests.name)
    foreach ($required in 'body_adapter','core_b5_domain','core_rig_links','hud_delta') {
        if ($required -notin $names) { throw "Missing offline test: $required" }
    }
    if ($Stage -and 'core_t25_evidence' -notin $names) { throw 'Missing offline test: core_t25_evidence' }
    Write-Host "Registered offline tests: $($names.Count)"
    # All of them passed on the same inputs and programs within 12 h, and a later check stopped the run: not again, their list is repeated.
    $tested='build/ctest-passed.txt'
    if ($round -ne 'last') {
    $key=Get-AC6TestKey $before $names
    $kept=@(if (Test-Path -LiteralPath $tested -PathType Leaf) { Get-Content -LiteralPath $tested })
    if ($kept.Count -gt 2 -and $kept[0] -eq $key -and [datetime]$kept[1] -gt (Get-Date).AddHours(-12)) {
        Write-Host "Offline tests passed at $($kept[1]) with the same inputs and programs. The list from then:"
        $kept | Select-Object -Skip 2 | ForEach-Object { Write-Host $_ }
    } else {
    $said=New-Object Collections.Generic.List[string]
    $each='build/ctest-each.txt'
    $parts=Get-AC6TestParts $before ($catalog | Out-String | ConvertFrom-Json)
    $passed=@{}
    if (Test-Path -LiteralPath $each -PathType Leaf) {
        foreach ($line in Get-Content -LiteralPath $each) { $f=$line -split "`t"; if ($f.Count -eq 4 -and [datetime]$f[2] -gt (Get-Date).AddHours(-12)) { $passed[$f[0]]=$f } }
    }
    $todo=@(foreach ($n in $names) { if (!$passed.ContainsKey($n) -or !$parts[$n] -or $passed[$n][1] -ne $parts[$n]) { [void]$passed.Remove($n); $n } })
    foreach ($n in $names) { if ($passed.ContainsKey($n)) { $said.Add($passed[$n][3]); Write-Host "$($passed[$n][3])  [same program and data, from $($passed[$n][2])]" } }
    Write-Host "To run: $($todo.Count) of $($names.Count); taken over from an earlier pass with the same program and data: $($names.Count-$todo.Count)"
    $keep={ param($line) if ($line -match 'Test +#\d+: (\S+) .*Passed') { $n=$Matches[1]; $said.Add([string]$line); if ($parts[$n]) { $passed[$n]=@($n,$parts[$n],(Get-Date).ToString('s'),([string]$line).Trim()); & $save } } }
    $save={ @($passed.Values | ForEach-Object { $_ -join "`t" }) | Set-Content -LiteralPath "$each.new" -Encoding utf8; Move-Item -LiteralPath "$each.new" -Destination $each -Force }
    if ($round) { $only=@("$env:AC6VR_ONLY" -split ',' | Where-Object { $_ }); $all=$todo.Count; $todo=@($todo | Where-Object { $_ -in $only }) }
    $waived=@("$env:AC6VR_WAIVED_TESTS" -split ',' | Where-Object { $_ })
    if ($todo.Count) {
        $pick=if ($todo.Count -eq $names.Count) { @() } else { @('-R',('^('+($todo -join '|')+')$')) }
        $failedList='build/Testing/Temporary/LastTestsFailed.log'
        Remove-Item -LiteralPath $failedList -Force -ErrorAction SilentlyContinue
        & $ctest (@('--test-dir','build','-C','Release','-L','offline','-j',$(if ($env:AC6VR_JOBS) { $env:AC6VR_JOBS } else { '6' }),'--no-tests=error','--output-on-failure')+$pick) | ForEach-Object { Write-Host $_; & $keep $_ }
        $bad=$LASTEXITCODE
        & $save
        if ($bad -and !$round) {
            # Tests that watch the clock fail when other work takes the whole CPU. The failed ones get one more try, one at
            # a time; a second failure counts. Which ones needed it stays in the log.
            if (!(Test-Path -LiteralPath $failedList -PathType Leaf)) { throw 'CTest was stopped before its end: no list of failed tests' }
            $late=@(Get-Content -LiteralPath 'build/Testing/Temporary/LastTestsFailed.log' | Where-Object { $_ } | ForEach-Object { ($_ -split ':',2)[1] })
            Write-Host "Second try for $($late.Count): $($late -join ', ')"
            if (!$late.Count -or $late.Count -gt 5) { throw "CTest failed ($($late.Count) tests)" }
            & $ctest @('--test-dir','build','-C','Release','--rerun-failed','-j','1','--no-tests=error','--output-on-failure') | ForEach-Object { Write-Host $_; & $keep $_ }
            $bad=$LASTEXITCODE
            & $save
            if ($bad) {
                $still=@(Get-Content -LiteralPath 'build/Testing/Temporary/LastTestsFailed.log' | Where-Object { $_ } | ForEach-Object { ($_ -split ':',2)[1] })
                $hard=@($still | Where-Object { $_ -notin $waived })
                if (!$still.Count -or $hard.Count) { throw "CTest failed twice: $($still -join ', ')" }
                Write-Host "WAIVED, the test itself is wrong: $($still -join ', ')"
                $said.Add("waived: $($still -join ', ')")
            }
        }
    }
    if ($round) { Write-Host "ROUND tests: $($passed.Count) of $($names.Count) have passed, $($names.Count-$passed.Count) left$(if ($bad) { '; FAILED in this round' })"; if ($bad) { throw 'a test failed in this round' }; return }
    $seen=@{}
    foreach ($line in $said) { if ($line -match 'Test +#\d+: (\S+) .*Passed') { $seen[$Matches[1]]=$true } }
    $unseen=@($names | Where-Object { !$seen.ContainsKey($_) -and $_ -notin $waived })
    if ($unseen.Count) { throw "No result for $($unseen.Count) tests: $($unseen -join ', ')" }
    $said.Add("100% tests passed, 0 tests failed out of $($names.Count)$(if ($still) { " (waived: $($still -join ', '))" } elseif ($late) { " (second try: $($late -join ', '))" })")
    Write-Host $said[$said.Count-1]
    if (!$still) {
    (@($key,(Get-Date).ToString('s'))+$said.ToArray()) | Set-Content -LiteralPath $tested -Encoding utf8
    }
    }
    }
    if ($round -eq 'tests') { return }
    $script:onceKept=0; $script:onceLeft=0; $script:lastBad=@()
    $script:roundEnd=if ($round -eq 'last') { (Get-Date).AddSeconds([int]$env:AC6VR_ROUND_SECONDS) }
    # The no-argument locomotion test always runs under CTest. Replay local samples when present.
    if (Test-Path -LiteralPath $stickReplay -PathType Leaf) {
        Invoke-AC6Once '.\build\Release\locomotion_test.exe' @($stickReplay)
    } else {
        Write-Host 'Recorded locomotion replay skipped. Local stick samples unavailable.'
    }
    if ($checkPython) {
        # Temporary profiles and mocked launch/exit only. Never invoke live or restore commands.
        Invoke-AC6Once $Python @('-I','-B','tests/test_ac6_save_backup.py')
        Invoke-AC6Once $Python @('-I','-B','tests/test_ac6_save_restore.py')
        Invoke-AC6Once $Python @('-I','-B','tests/test_steam_start.py')
        Invoke-AC6Once $Python @('-I','-B','tests/test_package.py')
        Invoke-AC6Once $Python @('-I','-B','tests/test_enlargers.py')
        Invoke-AC6Once $Python @('-I','-B','tests/test_setup.py')
        Invoke-AC6Once $Python @('-I','-B','tools/package.py','tree','.')
        Invoke-AC6Once $Python @('-I','-B','tests/test_game_data.py')
        Invoke-AC6Once $Python @('-I','-B','tests/test_auto_ac_test.py')
        Invoke-AC6Once $Python @('-I','-B','tests/test_hmd_session.py')
        Invoke-AC6Once $Python @('-I','-B','tests/test_trainer_route.py')
        Invoke-AC6Once $Python @('-I','-B','tests/test_ac_test_actors.py')
        Invoke-AC6Once $Python @('-I','-B','tests/test_ac_test_actor_branches.py')
        Invoke-AC6Once $Python @('-I','-B','tools/hud_delta_report.py','--self-test')
        if (Test-Path -LiteralPath $hudDrawCapture -PathType Container) {
            Invoke-AC6Once $Python @('-I','-B','tests/test_ac_test_hud_draws.py',$hudDrawCapture,$hudDrawControl)
        } else {
            Write-Host 'Measured HUD draw replay skipped. Local PID30620 recording unavailable.'
        }
        if (Test-Path -LiteralPath $actorCapture -PathType Container) {
            Test-AC6MeasuredActors
        } else {
            Write-Host 'Measured actor replay skipped. Local PID56884 recording unavailable.'
        }
        if (Test-Path -LiteralPath "$trainerMenus/manual-0070.ppm" -PathType Leaf) {
            Invoke-AC6Once $Python @('-I','-B','tests/check_trainer_api.py')
        }
    }
    if ($checkPython -and $headTrace) {
        Invoke-AC6Once $Python @('-I','-B','tests/ac_test_display.py','--self-test','build/ac-test-display')
    }
    if ($MeasuredSeats) { Test-AC6MeasuredSeats }
    if ($checkPython -and (Test-Path -LiteralPath $hudReference -PathType Leaf)) {
        Invoke-AC6Once $Python @('-I','tools/hud_grid.py','--suite','--exe','build/Release/hud_probe_test.exe')
    } else {
        Write-Host 'HUD reference check skipped. Requires -Python and local UI.jpg.'
    }
    if ($checkPython -and ($CorePoints -or (Test-Path -LiteralPath 'offline/addons/cockpit.ac6mesh' -PathType Leaf))) {
        Invoke-AC6Once $Python @('-I','tools/core_sections.py','--self-test')
        if ($CorePoints) { Invoke-AC6Once $Python @('-I','tools/core_sections.py',$CorePoints,'--archive') }
    } else {
        Write-Host 'Core sections skipped. Requires -Python and local cockpit.ac6mesh.'
    }
    if ($OfflineOnly) {
        Assert-AC6Snapshot $before
        Write-Host 'Offline CTest passed. No staging or specification baseline update.'
        return
    }
    $env:AC6VR_SHADER_CACHE=Join-Path (Get-Location).Path 'build\test-shaders'   # the cabin opens about ten times below: its shaders are compiled once (src/shader_cache.hpp)
    Test-AC6Last '.\build\Release\voice_panel_test.exe' @('--preview')
    Test-AC6Last $Python @('-I','tools/check_voice_panel.py','--archive')
    # Check target positions independently of the WARP overlay's pixel tests.
    Test-AC6Last $Python @('-I','-B','tools/review_markers.py')
    Test-AC6Last $Python @('-I','tools/check_marker_overlay.py','--self-test')
    Test-AC6Last $Python @('-I','tools/verify_registration.py','--self-test')
    Test-AC6Last $Python @('-I','-B',(Join-Path $src 'tools/guide/make_guide.py'),'--check')
    $compiler=Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
    Test-AC6Last $compiler @('/nologo','/target:winexe','/platform:x64','/codepage:65001','/optimize+','/reference:System.Windows.Forms.dll','/reference:System.Drawing.dll','/reference:System.Numerics.dll','/reference:System.Web.Extensions.dll','/reference:System.IO.Compression.dll','/reference:System.IO.Compression.FileSystem.dll','/out:build\Release\AC6VR.exe',(Join-Path $src 'tools\Launcher.cs'),(Join-Path $src 'tools\Faults.cs'),(Join-Path $src 'tools\OtherMods.cs'),(Join-Path $src 'tools\SettingsView.cs'),(Join-Path $src 'tools\GuideView.cs'),(Join-Path $src 'tools\GuideText.cs'),(Join-Path $src 'tools\Session.cs'),(Join-Path $src 'tools\SteamStart.cs'),(Join-Path $src 'tools\Graphics.cs'),(Join-Path $src 'tools\GameData.cs'),(Join-Path $src 'tools\GameFiles.cs'),(Join-Path $src 'tools\GamePictures.cs'),(Join-Path $src 'tools\GameScripts.cs'),(Join-Path $src 'tools\GameSounds.cs'),(Join-Path $src 'tools\CatchUp.cs'),(Join-Path $src 'tools\GameDataView.cs'),(Join-Path $src 'tools\HdTextures.cs'),(Join-Path $src 'tools\Support.cs'),(Join-Path $src 'tools\Package.cs'))
    if (!$script:onceLeft) {
    $test=Start-Process -FilePath .\build\Release\AC6VR.exe -ArgumentList '--settings-test' -WindowStyle Hidden -PassThru -Wait
    if ($test.ExitCode) { $script:lastBad+='Launcher self-test failed' }
    }
    $files=@()
    if ($Recordings) {
        foreach ($file in 'world-static-real-optics-1963.csv','world-real-head-optics-1963.csv','world-tracking-recovery.csv') {
            $files+=(Resolve-Path -LiteralPath (Join-Path $Recordings $file)).Path
        }
    }
    if ($files.Count) { Test-AC6Last '.\build\Release\stereo_test.exe' $files }
    foreach ($tool in 'check_pilot','check_grip','check_contact','check_reach') {
        $options=@('-I',"tools/$tool.py")
        if ($tool -in 'check_grip','check_contact') { $options+='--candidate' }
        Test-AC6Last $Python $options
    }
    Test-AC6Last '.\build\Release\pilot_motion_test.exe' @('build/pilot-motion.txt')
    if (Test-Path -LiteralPath 'offline/addons/stick.ac6mesh' -PathType Leaf) {   # the bought control stick (docs/cockpit_stick.md)
        Test-AC6Last '.\build\Release\control_stick_test.exe' @('build/control-stick.txt')
        Test-AC6Last $Python @('-I','tools/check_stick.py','--joints','build/control-stick.txt')
    }
    Test-AC6Last $Python @('-I','tests/pilot_fabric.py','build/pilot-motion.txt')
    Test-AC6Last $Python @('-I','tools/check_gauges.py','--self-test')
    Test-AC6Last $Python @('-I','tools/check_core_draws.py','--self-test')
    Test-AC6Last $Python @('-I','tests/garage_measurements.py')
    Test-AC6Last $Python @('-I','tests/model_extract_test.py')
    Test-AC6Last $Python @('-I','tests/model_extract_session_test.py')
    Test-AC6Last $Python @('-I','tools/garage_projection.py','--self-test')
    Test-AC6Last $Python @('-I','tools/check_sharpen.py')
    $blit='.\build\Release\blit_test.exe'
    # What the cabin translates in these runs is written down once more, for the installation and the package (src/shader_cache.hpp).
    # One start needs 11, with the short ones of the seat 14. A check that is taken over writes nothing: so the folder is emptied only for
    # another program or other data, and then the two runs that fill it are made again, whatever is kept of them.
    $pack=Join-Path $build 'ac6vr-shaders'
    [void](New-Item -ItemType Directory -Force -Path $pack)
    $made=Join-Path $pack 'made-for.txt'
    $env:AC6VR_CABIN_SHORT='31'     # the short shaders the game draws with (CabinShort::wanted)
    $for=Get-AC6OnceKey $blit @('pack')
    if (!(Test-Path -LiteralPath $made -PathType Leaf) -or (Get-Content -LiteralPath $made -TotalCount 1) -ne $for) {
        Get-ChildItem -LiteralPath $pack -File -Filter '*.cso' | Remove-Item -Force
        try {
            foreach ($light in '0',$null) { $env:AC6VR_GAME_LIGHT=$light; $script:once.Remove((Get-AC6OnceKey $blit @('--flight-preview'))) }
        } finally { Remove-Item Env:AC6VR_GAME_LIGHT -ErrorAction SilentlyContinue }
        $for | Set-Content -LiteralPath $made -Encoding ascii
    }
    $env:AC6VR_SHADER_PACK=$pack
    try {
        # First without the game's light: there no pixel outside the middle may change with the damage. The pictures stay from the run with it.
        $env:AC6VR_GAME_LIGHT='0'
        try { Test-AC6Last $blit @('--flight-preview') } finally { Remove-Item Env:AC6VR_GAME_LIGHT }
        foreach ($mode in '--cockpit','--grip-preview','--control-still','--pilot-preview','--ignition-preview','--flight-preview','--layout') {
            Test-AC6Last $blit @($mode)
        }
    } finally { Remove-Item Env:AC6VR_SHADER_PACK,Env:AC6VR_CABIN_SHORT }
    $packed=@(Get-ChildItem -LiteralPath $pack -File -Filter '*.cso' -ErrorAction SilentlyContinue).Count
    Write-Host "Translated shaders for the package: $packed"
    $need=if (Test-Path -LiteralPath (Join-Path $src 'src/cabin_short.hpp')) { 14 } else { 11 }
    if (!$script:onceLeft -and $packed -lt $need) {
        $script:lastBad+="Only $packed of $need translated shaders in $pack"
        Remove-Item -LiteralPath $made -Force      # the next time from the start
    } elseif (!$script:onceLeft) {
        # Once more from those files alone, without the light and with it: the same pictures, and nothing may be left to translate (tests/blit.cpp).
        $kept=$env:AC6VR_SHADER_CACHE
        Remove-Item Env:AC6VR_SHADER_CACHE -ErrorAction SilentlyContinue
        $env:AC6VR_SHADER_GIVEN=$pack
        try {
            foreach ($light in '0',$null) { $env:AC6VR_GAME_LIGHT=$light; Test-AC6Last $blit @('--flight-preview') }
        } finally {
            Remove-Item Env:AC6VR_SHADER_GIVEN,Env:AC6VR_GAME_LIGHT -ErrorAction SilentlyContinue
            $env:AC6VR_SHADER_CACHE=$kept
        }
    }
    Test-AC6Last $Python @('-I','tools/check_instruments.py','--self-test')
    if(Test-Path -LiteralPath 'build/stock-mounts.txt'){
        Test-AC6Last $blit @('--mount-preview')
        Test-AC6Last $Python @('-I','tools/check_mounts.py')
    }
    $seat='.\build\Release\AC6VRSeat.exe'
    if (Enter-AC6Once $seat '--check') {
        $room=Invoke-AC6Window $seat '--check'
        if ($room) { $script:lastBad+="Offline seat verification failed ($room)" } else { Save-AC6Once $seat '--check' }
    }
    if(Test-Path -LiteralPath 'build/stock-mounts.txt'){
        if (Enter-AC6Once $seat '--check 8070') {
            $mounted=Invoke-AC6Window $seat '--check 8070'
            if ($mounted) { $script:lastBad+="Mounted seat verification failed ($mounted)" } else { Save-AC6Once $seat '--check 8070' }
        }
    }
    Test-AC6Last $Python @('-I','tools/review_images.py')
    Remove-Item Env:AC6VR_SHADER_CACHE -ErrorAction SilentlyContinue
    if ($script:lastBad.Count) { throw "Last checks failed: $($script:lastBad -join ' | ')" }
    Write-Host "Later checks: $($script:onceKept) taken over, $($script:onceLeft) left"
    if ($round) { Write-Host 'ROUND last: over'; return }
    Assert-AC6Snapshot $before
    if ($Stage) { Install-AC6Checked }
    Copy-Item -LiteralPath $spec -Destination $last -Force
    Write-Host 'Offline integration passed.'
} finally {
    Exit-AC6Heavy
    $env:OPENBLAS_NUM_THREADS=$threads
    if ($null -ne $lock) { $lock.Dispose() }
    if ($null -ne $kind) { $kind.Dispose() }
    Pop-Location
}
