"""Local package of AC6VRMOD (nothing is published). Standard library only.

  py -I -B tools/package.py make <version>          build/package/AC6VRMOD-<version>/, the .zip next to it, and AC6VRMOD-<version>-exe/AC6VR.exe,
                                                    the one file that is given out: it carries the zip and lays it out (tools/Setup.cs, docs/setup.md)
  py -I -B tools/package.py exe <version> <zip>     that exe alone, from a zip that is there
  py -I -B tools/package.py audit <folder|zip|exe>  every file is on the list, no game data, no purchased asset, no private path
  py -I -B tools/package.py try <zip|exe>           lay it out in an empty folder and run the launcher's own checks there
  py -I -B tools/package.py tree <tree>             whether the source of this tree could go into source.zip: asked at every build, not only when a package is made

Only the files that are named here go in: an allow list, never "everything but". The cockpit, the gloves, the pilot and the
sticks are made from purchased models: these nine files (MODELS) go in, with a note that they are not under the GPL
(tools/MODELS.txt); the originals do not, and source.zip has neither. Pictures that belong to the game are made by
AC6VR.exe from the player's own installation (tools/GameData.cs) and are refused here.
"""
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile
import zlib
from pathlib import Path
MOD = next(p for p in Path(__file__).resolve().parents if (p/'AC6仕様.txt').exists())
REF = MOD/'参考'
OUT = MOD/'build/package'
ME3 = REF/'me3-windows-amd64.zip'
ME3_SHA = 'a8b693c574106f20532ab1e8b58b2452f37370679b938a884fe75f87f9b68c2b'       # as in tools/stage.ps1
RESHADE_SHA = '0cee63f9c9f13f3ac909c5b4903f4dbb4b719a7ab3b4f13b0deaf83c814b94f7'
# 0,0,0,0 is no key: Home opened the settings of ReShade over the game, PrintScreen wrote pictures into its folder.
INI = '[GENERAL]\r\nPerformanceMode=1\r\n[ADDON]\r\nAddonPath=.\\addons\r\n[INPUT]\r\nKeyOverlay=0,0,0,0\r\nKeyScreenshot=0,0,0,0\r\n[OVERLAY]\r\nTutorialProgress=4\r\n'
REPOSITORY = 'momotori01/ARMORED-CORE-VI-VR-MOD'
RELEASE = '0.9.04'     # tag AC6VR-<release>. Increment for each public build, independently of the internal version.
# This PC's user name is asked for, not written down: this file is part of source.zip itself.
PRIVATE = re.compile(re.escape(os.environ['USERNAME'].encode())+rb'|76561198\d{9}|[A-Za-z]:\\+Users\\+[A-Za-z0-9]|Steam[L]ibrary', re.I)
MADE_UP = re.compile(rb'C:\\{1,2}Users\\{1,2}Someone Else\\{1,2}x')     # the launcher's own test of its report cleaner (tools/Support.cs, \\ in C#, \ in the exe), nobody's folder
SOURCES = {'.cpp', '.hpp', '.h', '.hlsl', '.inc', '.inl', '.c', '.cc', '.cs', '.py', '.ps1', '.me3', '.txt', '.html', '.rc', '.json'}
# Own pictures of the cockpit for the guide to the controls (tools/guide). They show purchased models that must not be used for AI
# training, so they are part of the package but not of the GPL source; without them the guide is its text alone.
PICTURE = re.compile(r'GUIDE_(LEFT|RIGHT|STICKS|SEAT)\.jpg')
# The two programs that enlarge the pictures of the AC's parts on the player's PC, and their model: exactly the files that tools/HdTextures.cs runs
# (its table Known), as their makers give them out. They go in with all of these terms or not at all, and then AC6VR.exe has no row "AC textures".
ENLARGE, ENLARGE_IN = MOD/'offline/hdtex/bin', 'offline/hdtex/bin/'
# name in ENLARGE/Licenses and in licenses/, whose it is
TERMS = (('waifu2x-ncnn-vulkan-MIT.txt', b'nihui'), ('waifu2x-models-MIT.txt', b'nagadomi'), ('ncnn-BSD3.txt', b'Tencent'), ('glslang.txt', b'3Dlabs'), ('libwebp.txt', b'Google'),
         ('dirent-MIT.txt', b'Toni Ronkko'), ('DirectXTex-MIT.txt', b'Microsoft'))
# The cabin's own shaders (HLSL in src/), translated by tools/integrate.ps1: name, form and sums as in src/shader_cache.hpp.
SHADER = re.compile(r'offline/addons/ac6vr-shaders/([0-9a-f]{64})\.cso')

# What tools/prepare_*.py made from the purchased models, by name and first bytes. Nothing else of the kind goes in.
MODELS = {'cockpit.ac6mesh': b'AC6CAB03', 'cockpit.ac6near': b'AC6NEAR1', 'cockpit.ac6surf': b'AC6SRF01', 'cockpit-fine.ac6surf': b'AC6SRF02', 'glove.ac6mesh': b'AC6GLV02', 'pilot.ac6mesh': b'AC6PLT02',
          'pilot.ac6cloth': b'AC6UV001', 'pilot-fine.ac6cloth': b'AC6UV002', 'stick.ac6mesh': b'AC6STK01'}
ADDONS = 'offline/addons/'


def shader(name, data):
    """Such a file and whole: its own name, the sum of the result, and the result is one container of the compiler."""
    m = SHADER.fullmatch(name)
    return bool(m) and data[:8] == b'AC6SHDR2' and data[8:40].hex() == m[1] and data[40:72] == hashlib.sha256(data[72:]).digest() \
        and data[72:76] == b'DXBC' and int.from_bytes(data[96:100], 'little') == len(data)-72


def private(data):
    # Only the exact public repository identifier is expected to contain the public account name.
    public = data
    repo = REPOSITORY.encode('ascii')
    if repo and repo in data:
        # The C# string table includes its byte count and terminal flag even after
        # the UTF-16 check drops NULs. Match that one full literal only.
        if data.startswith(b'MZ') and len(repo)*2+1 < 128:
            public = public.replace(bytes([2*len(repo)+1])+repo+b'\x01', b'<public-repo>')
        public = re.sub(rb'(?<![\w./\\-])'+re.escape(repo)+rb'(?![\w./\\-])', b'<repo>', public)
    return PRIVATE.search(MADE_UP.sub(b'', public))


# The list of missions as it was given out before contents.json had its sum (42g to 42i, 42k): an update may replace these. The zips that are
# still in build/package are asked too (missions_before).
MISSIONS_BEFORE = {'a3fe7f9dddb30839d9994e95d0506c7884d85efe8d5b09d2f5f7468f3f10c747', 'be94470d1cfcde1fa1f0a0b4d591d3e6edf9782ba1c61a0d72ec7283cadb202c'}


def mission_sum(data):
    """The list of missions without its notes, as Package.MissionSum in tools/Package.cs: the titles behind the numbers come on the player's PC."""
    lines = (' '.join(w for w in re.split('[ \\t\\r]+', l.split('#')[0]) if w) for l in data.decode('utf-8-sig').split('\n'))
    return sha('\n'.join(l for l in lines if l).encode('utf-8'))


def missions_before():
    sums = set(MISSIONS_BEFORE)
    for archive in OUT.glob('AC6VRMOD-*.zip'):
        with zipfile.ZipFile(archive) as z:
            sums |= {mission_sum(z.read(n)) for n in z.namelist() if n.endswith('/AC6VR.mission.txt')}
    return sorted(sums)


# Names of a user folder inside third-party binaries are theirs (CI machines), not ours.
FORBIDDEN = {'.ac6mesh', '.ac6cloth', '.ac6tex', '.ac6surf', '.ac6near', '.ac6pcm', '.dds', '.unitypackage', '.fbx', '.obj', '.blend', '.png', '.jpg', '.webp', '.clip', '.ppm', '.tsv', '.csv', '.bin',
             '.bdt', '.bhd', '.bnd', '.dcx', '.tpf', '.flver', '.sl2', '.ac6vr', '.acs', '.wav', '.log', '.pdb'}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def enlarging(source):
    """{file: SHA-256} of the programs, from the text of tools/HdTextures.cs."""
    return dict(re.findall(r'\{"([\w./-]+)","([0-9a-f]{64})"\}', source))


def enlargers(source):
    """([entries], what is missing). One thing missing or changed: none of it."""
    out, bad = [], []
    known = enlarging(source)
    for n, want in known.items():
        p = ENLARGE/n
        data = p.read_bytes() if p.exists() else b''
        if sha(data) != want:
            bad.append(n+(' is another file' if data else ''))
        out.append((ENLARGE_IN+n, data, 'DirectXTex texconv, MIT' if n == 'texconv.exe' else 'OpenMP runtime of Visual C++, as in the release of waifu2x-ncnn-vulkan' if n.endswith('.dll')
                    else 'waifu2x-ncnn-vulkan 20250915, MIT' if n.endswith('.exe') else 'model of waifu2x, MIT'))
    for name, whose in TERMS:
        p = ENLARGE/'Licenses'/name
        data = p.read_bytes() if p.exists() else b''
        if len(data) < 500 or whose not in data:
            bad.append('Licenses/'+name)
        out.append(('licenses/'+name, data, 'license text'))
    return ([], bad or ['no table in tools/HdTextures.cs']) if bad or not known else (out, [])


def readme(text, enlarge):
    """Lines that begin with {hdtex} are for a package with those programs."""
    return '\n'.join(l.removeprefix('{hdtex}') for l in text.split('\n') if enlarge or not l.startswith('{hdtex}'))


def entries(version):
    """(path in the package, bytes, where it comes from)"""
    stage = MOD/'build/stage'/f'v{version}-src'
    deploy = json.loads((stage/'PROVENANCE.json').read_text(encoding='utf-8'))['deploy']
    out = []
    for name, src, want in (('AC6VR.exe', 'AC6VR.exe', deploy['exe']), ('offline/AC6VRBoot.dll', 'offline/AC6VRBoot.dll', deploy['boot']),
                            ('offline/addons/AC6VR.addon64', 'offline/addons/AC6VR.addon64', deploy['addon'])):
        data = (MOD/src).read_bytes()
        if sha(data) != want:
            sys.exit(f'{src} is not version {version}')
        out.append((name, data, 'own'))
    out.append(('offline/addons/AC6VR.mission.txt', (MOD/'docs/AC6VR.mission.txt').read_bytes(), 'own, how each mission starts, for the player to edit'))
    out += [(ADDONS+n, (MOD/ADDONS/n).read_bytes(), 'made from a purchased model, NOT under the GPL: licenses/MODELS.txt') for n in MODELS]
    out.append(('licenses/MODELS.txt', ('\ufeff'+(stage/'tools/MODELS.txt').read_text(encoding='utf-8')).replace('\n', '\r\n').encode('utf-8'), 'own, whose the models are and what they are not for'))
    reshade = (REF/'EldenringVR/third_party/reshade/ReShade64.dll').read_bytes()
    if sha(reshade) != RESHADE_SHA or sha(ME3.read_bytes()) != ME3_SHA:
        sys.exit('unexpected ReShade or me3 file')
    out.append(('offline/ReShade64.dll', reshade, 'ReShade 6.8.0, BSD-3-Clause'))
    out.append(('offline/ReShade.ini', INI.encode('ascii'), 'own, written here'))
    out.append(('offline/offline.me3', (stage/'tools/offline.me3').read_bytes() if (stage/'tools/offline.me3').exists() else (MOD/'tools/offline.me3').read_bytes(), 'own'))
    with zipfile.ZipFile(ME3) as z:
        for n in ('bin/me3.exe', 'bin/me3-launcher.exe', 'bin/me3_mod_host.dll', 'LICENSE-MIT', 'LICENSE-APACHE'):
            out.append(('offline/me3/'+n, z.read(n), 'me3 0.13.0, MIT or Apache-2.0'))
    for name, path in (('EldenringVR-GPLv3.txt', 'EldenringVR/LICENSE'), ('EldenringVR-third-party.md', 'EldenringVR/THIRD_PARTY.md'),
                       ('ReShade-BSD3.md', 'reshade/LICENSE.md'), ('MinHook-BSD2.txt', 'minhook/LICENSE.txt')):
        out.append(('licenses/'+name, (REF/path).read_bytes(), 'license text'))
    xr = next(l.split('=', 1)[1] for l in (MOD/'build/CMakeCache.txt').read_text(encoding='utf-8', errors='replace').splitlines() if l.startswith('XR_SDK:'))
    out.append(('licenses/OpenXR-SDK-Apache2.txt', (Path(xr)/'LICENSE').read_bytes(), 'license text'))
    out.append(('licenses/JsonCpp.txt', (Path(xr)/'src/external/jsoncpp/LICENSE').read_bytes(), 'license text, inside the OpenXR loader'))
    out.append(('LICENSE', (REF/'EldenringVR/LICENSE').read_bytes(), 'GPL-3.0, the license of AC6VRMOD itself'))
    out.append(('THIRD_PARTY.md', THIRD_PARTY.read_bytes(), 'own, what is used and what was learned from'))
    more, without = enlargers((stage/'tools/HdTextures.cs').read_text(encoding='utf-8'))
    if without:
        print('*** The programs for "AC textures" stay out, so AC6VR.exe has no such row. Missing in', ENLARGE, 'or changed:', ', '.join(without))
    out += more
    guide = readme((stage/'tools/README.txt').read_bytes().decode('utf-8').replace('\r\n', '\n').replace('{version}', RELEASE), bool(more))
    out.append(('README.txt', ('\ufeff'+guide).replace('\n', '\r\n').encode('utf-8'), 'own, for the player: English, then Japanese'))
    for p in sorted((stage/'tools/guide').glob('GUIDE_*.jpg')):
        out.append(('offline/guide/'+p.name, p.read_bytes(), 'own picture of the cockpit, for the guide to the controls'))
    for p in sorted((MOD/'offline/addons/ac6vr-shaders').glob('*.cso')):
        out.append(('offline/addons/ac6vr-shaders/'+p.name, p.read_bytes(), 'own shader of the cockpit (HLSL in source.zip), translated'))
    out.append(('source.zip', source(stage, version), 'own source and the ERVR source it uses, GPL-3.0'))
    return out


ERVR = 'AC6VRMOD/参考/EldenringVR/'
THIRD_PARTY = MOD/'docs/THIRD_PARTY.md'


def sources(stage):
    return [(p.relative_to(stage).as_posix(), p) for d in ('src', 'tests', 'tools') for p in sorted((stage/d).rglob('*'))
            if p.is_file() and '__pycache__' not in p.parts and not (p.parent == stage/'tools/guide' and PICTURE.fullmatch(p.name))]


def refused(files):
    return [f'{n}: '+('unknown kind of file' if p.suffix not in SOURCES | {'.md', ''} else repr(m[0][:40])) for n, p in files
            if p.suffix not in SOURCES | {'.md', ''} or (m := private(p.read_bytes()))]+[
            f'embedded data? {n}: {what}' for n, p in files if (what := embedded(n, p.read_bytes()))]      # as audit() asks of the finished zip


def ervr():
    """The files of ERVR for source.zip. Not game_archive.cpp: it holds the key to a data file of ELDEN RING, and nothing here is built from it."""
    return [p for p in sorted((REF/'EldenringVR/src').rglob('*'))       # where CMakeLists.txt looks for it (REF_DIR)
            if p.is_file() and p.suffix in ('.cpp', '.hpp', '.h', '.hlsl', '.inc', '.c') and p.name != 'game_archive.cpp']


def source(stage, version):
    """The source of exactly this version, for the GPL: the kept copy of the stage, build.ps1 and the ERVR files."""
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, 'w', zipfile.ZIP_DEFLATED) as z:
        def put(name, path):
            info = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, path.read_bytes())
        ours = sources(stage)
        ours += [('CMakeLists.txt', stage/'CMakeLists.txt'), ('build.ps1', MOD/'build.ps1'), ('README.md', MOD/'README.md'), ('LICENSE', REF/'EldenringVR/LICENSE'), ('THIRD_PARTY.md', THIRD_PARTY)]
        # Nothing is left out in silence: Support.cs was missing until 41z, and the launcher could not be built from this source (audit, 12-23).
        out = refused(ours)
        if out:
            sys.exit('these files cannot go into source.zip:\n'+'\n'.join(out))
        for n, p in ours:
            put('AC6VRMOD/'+n, p)
        for p in ervr():
            put(f'{ERVR}{p.relative_to(REF/"EldenringVR").as_posix()}', p)
        put(ERVR+'LICENSE', REF/'EldenringVR/LICENSE')
    return buf.getvalue()


def bought():
    """SHA-256 of every purchased file, of what the tools made from them, and of the files inside the archives."""
    known = {}
    for p in list((MOD/'offline/addons').glob('*.ac6*'))+[p for p in REF.iterdir() if p.is_file()]:
        if p.suffix == '.addon64' or p == ME3:
            continue
        known[sha(p.read_bytes())] = p.name
        if p.suffix in ('.zip', '.unitypackage'):
            try:
                with zipfile.ZipFile(p) as z:
                    known.update({sha(z.read(i)): f'{p.name}:{i.filename}' for i in z.infolist() if i.file_size > 64})
            except zipfile.BadZipFile:
                pass
    return known


TOKEN = re.compile(rb'([A-Za-z_]\w*)|\d[\w.]*')
CODED = re.compile(rb'[A-Za-z0-9+/]{40,}|[0-9A-Fa-f]{32,}|(?:\\x[0-9A-Fa-f]{2}|\\[0-7]{3}){8,}')
# Our own long tables: what is in them was looked at (docs/release_licenses.md). More numbers than this: look again.
TABLES = {'tests/ac6_arms_bones.hpp': 700, 'src/coop_catch_up_table.hpp': 600, 'src/head_room.hpp': 640, 'tests/hud_sight_hide.cpp': 320, 'src/coop_foes_places.hpp': 420, 'src/stock_core_streams.inc': 450, 'tests/core_seat_cases.inc': 400, 'tests/xr_pace_game.inc': 6300, 'tests/steam_wait_game.inc': 11100, 'src/voice_static.hpp': 64100}


def embedded(name, data):
    """What looks like data written as source, or ''. `name` as in the tree: src/..."""
    longest = numbers = words = 0                              # numbers until two words follow each other: X(1) X(2) goes on, code does not
    for m in TOKEN.finditer(data):
        words = words+1 if m[1] else 0
        numbers = 0 if words > 1 else numbers+(not m[1])
        longest = max(longest, numbers)
    if longest > TABLES.get(name, 300):
        return f'{longest} numbers in a row'
    lines = sum(bool(CODED.search(l)) for l in data.split(b'\n'))
    if lines >= 20:
        return f'{lines} lines of coded text'
    flat = re.sub(rb'[ \t\r]+', b' ', data)
    if any(len(zlib.compress(flat[i:i+4096], 9)) > 2660 for i in range(0, len(flat)-4095, 2048)):   # own text: 2380 at most, base64: 3070
        return 'text that is no language'
    return ''


def inside(program):
    """(the zip in the AC6VR.exe that is given out, the program around it)"""
    at = -1
    while (at := program.find(b'PK\x03\x04', at+1)) >= 0:          # a resource: its length, then the zip as it is
        n = int.from_bytes(program[at-4:at], 'little')
        if program[at+n-22:at+n-18] == b'PK\x05\x06':
            return program[at:at+n], program[:at]+program[at+n:]
    raise SystemExit('no package in this program')


def files_of(target):
    if target.suffix == '.exe':
        with zipfile.ZipFile(io.BytesIO(inside(target.read_bytes())[0])) as z:
            return {n.removeprefix('AC6VRMOD/'): z.read(n) for n in z.namelist()}
    if target.is_dir():
        return {p.relative_to(target).as_posix(): p.read_bytes() for p in target.rglob('*') if p.is_file()}
    with zipfile.ZipFile(target) as z:
        top = target.stem+'/' if any(n.startswith('AC6VRMOD/') for n in z.namelist()) is False else 'AC6VRMOD/'
        return {n.removeprefix(top): z.read(n) for n in z.namelist() if not n.endswith('/')}


THIRD = ('offline/me3/', 'offline/ReShade64.dll', 'licenses/', ENLARGE_IN)


def audit(target):
    bad, known, seen = [], bought(), files_of(target)
    if target.suffix == '.exe':
        around = inside(target.read_bytes())[1]
        bad += [f'private path or id in the program itself: {m[0][:40]!r}' for text in (around, around.replace(b'\0', b'')) if (m := private(text))]
        if len(around) > 400_000:
            bad.append(f'{len(around)} bytes around the package')
    allowed = {'AC6VR.exe', 'offline/AC6VRBoot.dll', 'offline/addons/AC6VR.addon64', 'offline/addons/AC6VR.mission.txt', 'offline/ReShade64.dll', 'offline/ReShade.ini', 'offline/offline.me3',
               'offline/me3/bin/me3.exe', 'offline/me3/bin/me3-launcher.exe', 'offline/me3/bin/me3_mod_host.dll', 'offline/me3/LICENSE-MIT', 'offline/me3/LICENSE-APACHE',
               'licenses/EldenringVR-GPLv3.txt', 'licenses/EldenringVR-third-party.md', 'licenses/ReShade-BSD3.md', 'licenses/MinHook-BSD2.txt', 'licenses/OpenXR-SDK-Apache2.txt',
               'licenses/JsonCpp.txt', 'licenses/MODELS.txt', 'LICENSE', 'THIRD_PARTY.md', 'README.txt', 'source.zip', 'contents.json'}
    models = {ADDONS+n for n in MODELS}
    allowed |= models
    bad += [f'not the model that its name says: {ADDONS+n}' for n, mark in MODELS.items() if not seen.get(ADDONS+n, mark).startswith(mark)]
    programs = {n for n in seen if n.startswith(ENLARGE_IN)}                # all of them, each the known file, with their terms, or none
    if 'source.zip' in seen and (programs or any('licenses/'+t[0] in seen for t in TERMS)):
        with zipfile.ZipFile(io.BytesIO(seen['source.zip'])) as z:
            known_ones = {ENLARGE_IN+n: h for n, h in enlarging(z.read('AC6VRMOD/tools/HdTextures.cs').decode('utf-8')).items()}
        allowed |= set(known_ones) | {'licenses/'+t[0] for t in TERMS}
        bad += [f'not the file that tools/HdTextures.cs runs: {n}' for n in sorted(programs & set(known_ones)) if sha(seen[n]) != known_ones[n]]
        bad += [f'these are not the terms: licenses/{n}' for n, whose in TERMS if whose not in seen.get('licenses/'+n, whose)]
        programs &= {n for n, h in known_ones.items() if sha(seen.get(n, b'')) == h}
    said = {f['path']: f['sha256'] for f in json.loads(seen.get('contents.json', b'{}')).get('files', [])}
    bad += [f'not as contents.json says: {n}' for n in sorted(set(seen)-{'contents.json'}) if n in allowed and said.get(n) != sha(seen[n])]
    pictures = {n for n in seen if n.startswith('offline/guide/') and PICTURE.fullmatch(n.removeprefix('offline/guide/'))}
    ready = {n for n in seen if SHADER.fullmatch(n)}
    bad += [f'a shader that is torn or renamed: {n}' for n in sorted(ready) if not shader(n, seen[n])]
    need = 14 if b'AC6VRMOD/src/cabin_short.hpp' in seen.get('source.zip', b'') else 11         # what one start of the cabin needs
    if not need <= len(ready) <= 40:
        bad.append(f'{len(ready)} translated shaders in the package, one start needs {need}')
    bad += [f'not on the list: {n}' for n in sorted(set(seen)-allowed-pictures-ready)]+[f'missing: {n}' for n in sorted(allowed-set(seen))]
    # The titles of the game's missions are put behind the numbers on the player's PC (GameData.Titles), never here.
    noted = re.findall(rb'(?m)^[ \t]*(?!9100\b)\d+[ \t]+\w+[ \t]*#', seen.get('offline/addons/AC6VR.mission.txt', b''))
    if noted:
        bad.append(f'{len(noted)} titles of missions in AC6VR.mission.txt')
    inner = dict(seen)
    if 'source.zip' in seen:
        with zipfile.ZipFile(io.BytesIO(seen['source.zip'])) as z:
            inner.update({'source.zip:'+n: z.read(n) for n in z.namelist()})
    for name, data in inner.items():
        if Path(name).suffix.lower() in FORBIDDEN and name not in pictures | models | programs:
            bad.append(f'forbidden kind of file: {name}')
        mine = name in models and known.get(sha(data)) == Path(name).name                 # the installed one, in its own place
        if sha(data) in known and not mine and not name.startswith(THIRD):      # ReShade and the licenses also come with other mods
            bad.append(f'purchased or reference file: {name} = {known[sha(data)]}')
        if not name.startswith(THIRD) and not name.startswith('source.zip:'+ERVR):
            for text in (data, data.replace(b'\0', b'')):          # UTF-16 strings as well
                if m := private(text):
                    bad.append(f'private path or id in {name}: {m[0][:40]!r}')
                    break
        if name.startswith('source.zip:AC6VRMOD/') and (what := embedded(name.removeprefix('source.zip:AC6VRMOD/'), data)):
            bad.append(f'embedded data? {name}: {what}')
    return bad, seen


def exe(version, archive, tools):
    """The one file that is given out: tools/Setup.cs with the zip in it as it is, compiled by Windows' own compiler. No packer, no script, no signature."""
    folder = OUT/f'AC6VRMOD-{version}-exe'
    if folder.exists():
        sys.exit(f'{folder} exists')
    m = re.fullmatch(r'(\d{1,4})([a-z]?)(\d{0,3})', version)
    if not m:
        sys.exit(f'{version} is not the name of a version')
    number = f"{int(m[1])}.{ord(m[2])-96 if m[2] else 0}.{int(m[3] or 0)}.0"
    # What the properties of the file say.
    about = {'AssemblyTitle': 'AC6VR', 'AssemblyProduct': 'AC6VRMOD', 'AssemblyDescription': 'VR mod for ARMORED CORE VI, made by a fan. Not an official product.',
             'AssemblyCopyright': 'GPL-3.0, without any warranty. Source code: source.zip in the folder AC6VRMOD', 'AssemblyVersion': number, 'AssemblyInformationalVersion': version}
    folder.mkdir(parents=True)
    out = folder/'AC6VR.exe'
    csc = Path(os.environ['WINDIR'])/'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
    with tempfile.TemporaryDirectory() as d:
        note = Path(d)/'about.cs'
        note.write_text('using System.Reflection;\n'+''.join(f'[assembly: {k}("{v}")]\n' for k, v in about.items()), encoding='utf-8')
        r = subprocess.run([str(csc), '/nologo', '/target:winexe', '/platform:x64', '/codepage:65001', '/optimize+', '/main:Setup',
                            *(f'/reference:{n}.dll' for n in ('System.Windows.Forms', 'System.Drawing', 'System.Web.Extensions', 'System.IO.Compression')),
                            f'/resource:{archive},package.zip', f'/out:{out}', str(note), *(str(tools/n) for n in ('Setup.cs', 'Package.cs', 'SettingsView.cs'))], capture_output=True)
        if r.returncode:
            sys.exit(r.stdout.decode('mbcs', 'replace'))
    if inside(out.read_bytes())[0] != archive.read_bytes():
        sys.exit('the zip in the program is not the one that was made')
    if subprocess.run([str(out), '--setup-test'], cwd=folder, timeout=300).returncode:
        sys.exit('AC6VR.exe --setup-test failed: %TEMP%\\ac6vr-setup-test.txt says where')
    (folder/'SHA256.txt').write_text(f'{sha(out.read_bytes())}  AC6VR.exe  (AC6VRMOD {version})\n', encoding='ascii')
    print(f'{out}  {out.stat().st_size} bytes\n{sha(out.read_bytes())}')
    return out


def make(version):
    top = OUT/f'AC6VRMOD-{version}'
    if top.exists():
        sys.exit(f'{top} exists')
    items = entries(version)
    listing = [dict(path=n, bytes=len(d), sha256=sha(d), origin=o) for n, d, o in items]
    items.append(('contents.json', json.dumps(dict(version=version, release=RELEASE, repository=REPOSITORY, missions=next(mission_sum(d) for n, d, _ in items if n.endswith('AC6VR.mission.txt')),
                                                        missions_before=' '.join(missions_before()), files=listing), ensure_ascii=False, indent=1).encode('utf-8'), 'own'))
    for name, data, _ in items:
        p = top/'AC6VRMOD'/name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
    archive = OUT/f'AC6VRMOD-{version}.zip'
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as z:
        for name, data, _ in items:
            info = zipfile.ZipInfo('AC6VRMOD/'+name, (2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, data)
    bad, seen = audit(archive)
    for i in listing:
        print(f"{i['bytes']:>10}  {i['path']}  ({i['origin']})")
    print(f'{archive}  {archive.stat().st_size} bytes')
    print('\n'.join(bad) or f'audit ok: {len(seen)} files')
    if bad:
        return 1
    bad, seen = audit(exe(version, archive, MOD/'build/stage'/f'v{version}-src/tools'))
    print('\n'.join(bad) or f'audit of the exe ok: {len(seen)} files')
    return 1 if bad else 0


def running():
    return b'armoredcore6.exe' in subprocess.run(['tasklist', '/fi', 'imagename eq armoredcore6.exe', '/nh'], capture_output=True).stdout.lower()


def remove(root):
    """The links first and by name; the game's files keep their own names. Nothing is followed or written."""
    for g in [p for p in (root/'Game').rglob('*') if p.is_file()]:
        for _ in range(120):
            try:
                g.unlink()
                break
            except PermissionError:                  # somebody started the game meanwhile
                time.sleep(5)
        else:
            sys.exit(f'left behind, remove it when AC6 has ended: {root}')
    shutil.rmtree(root)


# Asks the settings program itself, in its folder, whether the rows of the cockpit can be chosen. No option of it that starts the game: with the
# models in the package it would.
CABIN = r'''using System; using System.Collections; using System.Reflection; using System.Windows.Forms;
static class Cabin { [STAThread] static int Main() {
    const BindingFlags any=BindingFlags.Public|BindingFlags.NonPublic|BindingFlags.Instance|BindingFlags.Static;
    var program=Assembly.LoadFrom("AC6VR.exe"); var type=program.GetType("Launcher"); var names=program.GetType("PlayerSettings");
    using(var w=(Form)Activator.CreateInstance(type,any,null,new object[]{true},null)) {
        type.GetField("locked",any).SetValue(w,false); object on=type.GetField("mode",any).GetValue(w); on.GetType().GetProperty("Checked").SetValue(on,true,null);
        type.GetMethod("RefreshOptions",any).Invoke(w,null);
        int open=0, all=0; var rows=(IDictionary)type.GetField("options",any).GetValue(w);
        foreach(string field in new[]{"View","Body","Startup","Toggle","StickPitch","HideHead"}) {
            ++all; if(((Control)rows[names.GetField(field,any).GetRawConstantValue()]).Enabled) ++open;
        }
        return open==all?0:open==0?4:5; } } }'''


def cabin(folder):
    """0: every row of the cockpit can be chosen, 4: none, 5: some."""
    csc = Path(os.environ['WINDIR'])/'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
    code, probe = folder/'cabin-probe.cs', folder/'cabin-probe.exe'
    code.write_text(CABIN, encoding='utf-8')
    try:
        subprocess.run([str(csc), '/nologo', '/platform:x64', '/reference:System.Windows.Forms.dll', f'/out:{probe}', str(code)], check=True, capture_output=True)
        return subprocess.run([str(probe)], cwd=folder, timeout=120).returncode
    finally:
        for f in (code, probe):
            f.unlink(missing_ok=True)


def attempt(archive):
    """Empty folder on the game's drive: a stand-in Game folder with a hard link to the real exe (only read)."""
    game = [MOD.parent/'Game'/n for n in ('armoredcore6.exe', 'oo2core_8_win64.dll', *(f'Data{k}.{e}' for k in range(4) for e in ('bhd', 'bdt')), 'sd/sd.bhd', 'sd/sd.bdt')]
    if running():                                    # a link to a running program cannot be taken away again
        print('AC6 is running: try again when it has ended')
        return 3
    stamp = lambda: [(g.stat().st_size, g.stat().st_mtime_ns) for g in game]
    before = stamp()
    root = Path(tempfile.mkdtemp(prefix='package-try-', dir=OUT))
    try:
        (root/'Game').mkdir()
        for g in game:
            to = root/'Game'/g.relative_to(MOD.parent/'Game')
            to.parent.mkdir(exist_ok=True)
            os.link(g, to)
        whole = archive
        if archive.suffix == '.exe':
            given = root/'AC6VR.exe'
            shutil.copyfile(archive, given)
            for _ in range(2):                       # the second time there is nothing to do
                r = subprocess.run([str(given), '--unpack'], cwd=root, capture_output=True, timeout=300)
                print(r.stdout.decode('mbcs', 'replace').strip())
                if r.returncode:
                    return 1
            whole = io.BytesIO(inside(archive.read_bytes())[0])
        else:
            with zipfile.ZipFile(archive) as z:
                z.extractall(root)
        exe = root/'AC6VRMOD/AC6VR.exe'
        env = {k: v for k, v in os.environ.items() if not k.startswith('AC6VR_')}
        result = {}
        for arg in ('--settings-test', '--check'):               # never one that starts the game
            result[arg] = subprocess.run([str(exe), arg], cwd=root/'AC6VRMOD', env=env, timeout=120).returncode
        made = [root/'AC6VRMOD/offline/addons'/n for n in ('sparks-metal.ac6tex', 'catch-up.txt')]          # tools/GameData.cs
        want = {'--settings-test': 0, '--check': 0, 'cockpit': 0, 'cockpit without its model': 4}
        mesh = root/'AC6VRMOD'/ADDONS/'cockpit.ac6mesh'
        result['cockpit'] = cabin(root/'AC6VRMOD')
        mesh.rename(mesh.with_suffix('.away'))
        result['cockpit without its model'] = cabin(root/'AC6VRMOD')
        mesh.with_suffix('.away').rename(mesh)
        with zipfile.ZipFile(whole) as z:
            source_names = zipfile.ZipFile(io.BytesIO(z.read('AC6VRMOD/source.zip'))).namelist()
        if 'AC6VRMOD/tools/GameData.cs' in source_names:            # from 41o: the game's pictures are made on the player's PC
            result['--game-data'] = subprocess.run([str(exe), '--game-data'], cwd=root/'AC6VRMOD', env=env, timeout=120).returncode
            want['--game-data'] = 0
            if 'AC6VRMOD/tools/GameSounds.cs' in source_names:
                made.append(made[0].with_name('switch-clicks.ac6pcm'))
            print('made from the game files:', *(f'{m.name} {m.stat().st_size if m.exists() else "missing"}' for m in made))
        note = root/'AC6VRMOD/preflight.log'
        print(result, note.read_text(encoding='utf-8-sig') if note.exists() else '')
        extra = {p.relative_to(root/'AC6VRMOD').as_posix() for p in (root/'AC6VRMOD').rglob('*') if p.is_file()}
        with zipfile.ZipFile(whole) as z:
            extra -= {n.removeprefix('AC6VRMOD/') for n in z.namelist()}
        print('files the launcher left:', sorted(extra) or 'none')
        busy = result['--check'] == 1 and note.exists()
        return 0 if result == want and ('--game-data' not in want or all(m.exists() for m in made)) else 3 if busy else 1
    finally:
        remove(root)
        assert stamp() == before


if __name__ == '__main__':
    a = sys.argv[1:]
    if len(a) == 2 and a[0] == 'make':
        sys.exit(make(a[1]))
    if len(a) == 2 and a[0] == 'tree':
        problems = refused(sources(Path(a[1]).resolve()))
        print('\n'.join(problems) or 'the source can go into the package')
        sys.exit(1 if problems else 0)
    if len(a) == 3 and a[0] == 'exe':
        made = exe(a[1], Path(a[2]).resolve(), Path(__file__).resolve().parent)
        problems, listed = audit(made)
        print('\n'.join(problems) or f'audit ok: {len(listed)} files')
        sys.exit(1 if problems else 0)
    if len(a) == 2 and a[0] == 'audit':
        problems, listed = audit(Path(a[1]))
        print('\n'.join(problems) or f'audit ok: {len(listed)} files')
        sys.exit(1 if problems else 0)
    if len(a) == 2 and a[0] == 'try':
        sys.exit(attempt(Path(a[1])))
    print(__doc__)
    sys.exit(2)
