"""Keys a player may press by mistake: none of them changes the cabin or opens ReShade. Read from the sources, nothing is started."""
import re
import sys
from pathlib import Path
root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root/'tools'))
import package


def need(ok, what):
    if not ok: sys.exit('FAIL '+what)


xr = (root/'src/xr.cpp').read_text(encoding='utf-8')
line = [l for l in xr.splitlines() if 'localInput(true,' in l]
need(len(line) == 1, 'one place reads the keys of the cabin')
need(re.findall(r'(\w+)\(VK_(F\d+)\)', line[0]) == [('down', 'F1'), ('checked', 'F10'), ('trial', 'F11'), ('down', 'F11'), ('checked', 'F7')], 'F7 and F10 are for checks: '+line[0].strip())
need('auto checked=[&](int key){return checking && down(key);};' in xr and 'checking=playerkeys::check();' in xr, 'what a check is')
need(not re.search(r'(?<!checked)\(VK_F(7|10)\)', xr), 'F7 or F10 is read somewhere else')
need('cockpit.showPilot=cockpit.hasPilot() && enabled(L"AC6VR_BODY");' in xr and 'cockpit.levers.toggle=enabled(L"AC6VR_TOGGLE");' in xr, 'what is chosen in the launcher counts from the start')
ini = package.INI.split('\r\n')
need(ini.index('[INPUT]')+1 == ini.index('KeyOverlay=0,0,0,0') and 'KeyScreenshot=0,0,0,0' in ini, 'a new ReShade.ini has no key for the overlay')
stage = (root/'tools/stage.ps1').read_text(encoding='utf-8-sig')
rows = re.search(r"@\(('\[GENERAL\]'.*?)\)", stage).group(1)
need(re.findall(r"'([^']*)'", rows) == [l for l in ini if l], 'stage.ps1 writes the same ReShade.ini as package.py')
need(re.search(r'if \(!\(Test-Path -LiteralPath \$ini\)\) \{\s*@\(', stage), 'a ReShade.ini that is there stays as it is')
built = set(re.findall(r'\$\{ER\}/([a-z0-9_]+)\.cpp', (root/'CMakeLists.txt').read_text(encoding='utf-8')))
has = {p.name: p for p in package.ervr()}
need(built and all(b+'.cpp' in has for b in built), 'every file of ERVR the build names is in source.zip')
need('game_archive.cpp' not in has, 'the key of another game stays out of source.zip')
need(not any('game_archive' in has[b+e].read_text(encoding='utf-8', errors='replace') for b in built for e in ('.cpp', '.h') if b+e in has), 'the build does not need the file left out')
print('PASS the keys a player may press by mistake')
