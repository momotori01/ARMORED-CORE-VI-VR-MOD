"""py -I -B tests/test_setup.py: the AC6VR.exe that is given out (tools/Setup.cs, docs/setup.md), the real program in made-up folders.
Its own test (every single step cut off) first, then what needs programs of their own: files in use, a program that is ended from outside, one that is damaged.
Nothing outside a temporary folder is read or written, no window opens, and no game is started."""
import hashlib, io, json, os, pathlib, shutil, subprocess, sys, tempfile, time, zipfile
TOOLS = pathlib.Path(__file__).resolve().parents[1]/'tools'
CSC = pathlib.Path(os.environ['WINDIR'])/'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
STAY = 'static class Stay { static int Main(string[] a) { System.Console.Out.WriteLine("here");System.Console.Out.Flush();System.Threading.Thread.Sleep(60000);return 0; } }'
passed = 0


def need(ok, what):
    global passed
    if not ok:
        raise SystemExit('FAILED: '+what)
    passed += 1


def csc(out, *more):
    r = subprocess.run([str(CSC), '/nologo', '/target:winexe', '/platform:x64', '/codepage:65001', '/optimize+', f'/out:{out}', *map(str, more)], capture_output=True)
    if r.returncode:
        raise SystemExit(r.stdout.decode('mbcs', 'replace'))
    return out


def sha(data): return hashlib.sha256(data).hexdigest()


def program(work, name, version, files, **more):
    """AC6VR.exe with these files in it, as tools/package.py makes it."""
    listed = [dict(path=n, bytes=len(d), sha256=more.get('lie', {}).get(n, sha(d))) for n, d in files.items()]
    archive = work/f'{name}.zip'
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as z:
        for n, d in {**files, 'contents.json': json.dumps(dict(version=version, repository='', files=listed)).encode()}.items():
            z.writestr('AC6VRMOD/'+n, d)
    return csc(work/f'{name}.exe', '/main:Setup', *(f'/reference:{n}.dll' for n in ('System.Windows.Forms', 'System.Drawing', 'System.Web.Extensions', 'System.IO.Compression')),
               f'/resource:{archive},package.zip', *(TOOLS/n for n in ('Setup.cs', 'Package.cs', 'SettingsView.cs')))


def run(exe, *args):
    r = subprocess.run([str(exe), *(args or ('--unpack',))], cwd=exe.parent, capture_output=True, timeout=240)
    return r.returncode, r.stdout.decode('mbcs', 'replace').strip()


def tree(root): return {p.relative_to(root).as_posix(): sha(p.read_bytes()) for p in root.rglob('*') if p.is_file()}


def main():
    with tempfile.TemporaryDirectory(prefix='ac6vr-setup-py-') as d:
        work = pathlib.Path(d)
        (work/'stay.cs').write_text(STAY)
        stay = csc(work/'stay.exe', work/'stay.cs').read_bytes()
        big = {f'offline/part{i}.bin': os.urandom(3 << 20) for i in range(5)}
        many = [f'offline/addons/ac6vr-shaders/{i:03}.cso' for i in range(150)]          # so that a cut can come between two renames
        one = {'AC6VR.exe': stay, 'offline/me3/bin/me3.exe': stay, 'offline/a.dll': b'a1', 'offline/ReShade.ini': b'[GENERAL]', 'LICENSE': b'terms', 'offline/addons/AC6VR.mission.txt': b'2010 cold\r\n', **big, **{n: b'1'+n.encode() for n in many}}
        two = {**one, 'AC6VR.exe': stay+b'2', 'offline/a.dll': b'a2', **{n: os.urandom(3 << 20) for n in big}, **{n: b'2'+n.encode() for n in many}}
        given, newer = program(work, 'one', '42k', one), program(work, 'two', '42l', two)
        code, said = run(given, '--setup-test')
        note = pathlib.Path(tempfile.gettempdir())/'ac6vr-setup-test.txt'
        need(code == 0, 'the own test of the program: '+(note.read_text('utf-8', 'replace') if code and note.exists() else ''))

        top = work/'AC6 テスト'; mod = top/'AC6VRMOD'; exe = top/'AC6VR.exe'
        def fresh(which=given):
            shutil.rmtree(top, ignore_errors=True)
            (top/'Game').mkdir(parents=True)
            for n in ('armoredcore6.exe', 'start_protected_game.exe', 'Data0.bdt'): (top/'Game'/n).write_bytes(n.encode())
            shutil.copyfile(which, exe)
        def whole(files, what):
            now = tree(mod); now.pop('contents.json')
            need({n: now.get(n) for n in files} == {n: sha(b) for n, b in files.items()}, what)

        # ---- the first time, once more, the update, the older one again
        fresh(); game = tree(top/'Game')
        need(run(exe) == (0, 'ready: 42k'), 'unpacked'); whole(one, 'every file as in the package')
        need(sorted(p.name for p in top.iterdir()) == ['AC6VR.exe', 'AC6VRMOD', 'Game'], 'nothing else beside it')
        before = tree(top); need(run(exe) == (0, 'as it was: 42k') and tree(top) == before, 'the second time changes nothing')
        (mod/'AC6VR.cockpit.ini').write_text('mine'); shutil.copyfile(newer, exe)
        need(run(exe) == (0, 'ready: 42l') and (mod/'AC6VR.cockpit.ini').read_text() == 'mine', 'the update'); whole(two, 'every file of the new version')
        before = tree(mod); shutil.copyfile(given, exe)
        need(run(exe) == (0, 'as it was: 42l') and tree(mod) == before, 'an older program after a newer one')

        # ---- the program or the loader of the version before is still running
        for name, says in (('AC6VR.exe', 'busy: Work'), ('offline/me3/bin/me3.exe', 'busy: Game')):
            fresh(); run(exe); shutil.copyfile(newer, exe); before = tree(mod)
            p = subprocess.Popen([str(mod/name)], stdout=subprocess.PIPE)
            try:
                p.stdout.readline()
                need(run(exe) == (3, says) and tree(mod) == before, 'waits for '+name)
            finally:
                p.kill(); p.wait(); p.stdout.close()
            need(run(exe)[0] == 0, 'after '+name); whole(two, 'updated after '+name)

        # ---- ended from outside at any moment, the first time and at an update: what is there is one version, and the next start completes it
        for update in (False, True):
            cuts = set(); sign = mod/'update/ready.txt' if update else top/'AC6VRMOD.unpacking/offline'
            for part in range(12):
                fresh()
                if update: run(exe); shutil.copyfile(newer, exe)
                p = subprocess.Popen([str(exe), '--unpack'], stdout=subprocess.DEVNULL)
                # Half of them while files are written, half of them from the moment on that the renames begin (the first time: that the files do).
                if part < 6 and update:
                    while p.poll() is None and not (mod/'update/new/offline').exists(): time.sleep(.001)
                    time.sleep(.02*part)
                else:
                    while p.poll() is None and not sign.exists(): pass
                    time.sleep((.001*(part-6)**2 if update else .03*part))
                p.kill(); p.wait()
                if update:
                    ready = (mod/'update/ready.txt').exists(); version = json.loads((mod/'contents.json').read_bytes())['version'] if (mod/'contents.json').exists() else ''
                    moved = len([f for f in (mod/'backup').rglob('*') if f.is_file()]) if (mod/'backup').exists() else 0
                    cuts.add(('files are written' if not ready and version == '42k' else f'{moved:3} of 158 replaced' if ready else 'done'))
                    if not ready: whole(two if version == '42l' else one, f'one version after a cut at {part}')
                elif mod.exists(): whole(one, f'whole or not there at all, {part}'); cuts.add('there')
                else: cuts.add('not yet')
                need(run(exe)[0] == 0, f'goes on after a cut at {part}'); whole(two if update else one, f'complete after a cut at {part}')
                need(not (mod/'update').exists() and not (top/'AC6VRMOD.unpacking').exists() and tree(top/'Game') == game, 'nothing is left of the cut')
            print('  cut off:', 'update' if update else 'first time', sorted(cuts))
            need(any('replaced' in c for c in cuts) if update else 'not yet' in cuts, 'no cut came in the middle: the test has to be looked at')

        # ---- a download that is not whole, a wrong place, the folder in which the MOD is made
        fresh(); data = bytearray(given.read_bytes()); at = data.find(big['offline/part3.bin'][:64]); need(at > 0, 'the part to damage'); data[at+1000] ^= 1; exe.write_bytes(data)
        need(run(exe)[0] == 1 and not mod.exists() and tree(top/'Game') == game, 'a damaged program writes nothing')
        for place in ('Game', 'AC6VR (1)'):
            fresh(); away = top/place/'AC6VR.exe'; away.parent.mkdir(exist_ok=True); shutil.copyfile(given, away); code, said = run(away)
            need(code == 0 and said == 'ready: 42k', f'opened inside "{place}": {said}'); whole(one, f'opened inside "{place}"')
            need({f: h for f, h in tree(top/'Game').items() if f != 'AC6VR.exe'} == game and [f.name for f in away.parent.iterdir() if f.name.startswith('AC6VR')] == ['AC6VR.exe'], f'nothing more in "{place}"')
            need(run(away) == (0, 'as it was: 42k'), f'the second time from "{place}"'); away.unlink()
        away.parent.rmdir()
        fresh(); mod.mkdir(); shutil.copyfile(given, mod/'AC6VR.exe'); code, said = run(mod/'AC6VR.exe')
        need(code == 1 and 'one step up' in said and [f.name for f in mod.iterdir()] == ['AC6VR.exe'], 'inside AC6VRMOD it would have to replace itself')
        fresh(); mod.mkdir(); (mod/'CMakeLists.txt').write_text('x'); before = tree(top)
        need(run(exe)[0] == 1 and tree(top) == before, 'the development folder')
        fresh(); real = work/'real'; shutil.rmtree(real, ignore_errors=True); (real/'src').mkdir(parents=True); (real/'src/x.cpp').write_text('x')
        subprocess.run(['cmd', '/c', 'mklink', '/J', str(mod), str(real)], capture_output=True, check=True)
        try: need(run(exe)[0] == 1 and tree(real) == {'src/x.cpp': sha(b'x')}, 'a link to the development folder')
        finally: os.rmdir(mod)
        # A link where a folder of the MOD should be: nothing is written through it.
        fresh(); run(exe); shutil.copyfile(newer, exe); other = work/'other'; shutil.copytree(mod/'offline', other); shutil.rmtree(mod/'offline'); before = tree(other)
        subprocess.run(['cmd', '/c', 'mklink', '/J', str(mod/'offline'), str(other)], capture_output=True, check=True)
        try: need(run(exe)[0] == 1 and tree(other) == before and json.loads((mod/'contents.json').read_bytes())['version'] == '42k', 'a link inside')
        finally: os.rmdir(mod/'offline')
    print(f'setup: {passed} checks passed')


if __name__ == '__main__':
    main()
