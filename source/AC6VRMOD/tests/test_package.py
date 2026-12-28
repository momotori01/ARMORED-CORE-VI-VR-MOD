"""tools/package.py: what it lets into the package. Everything is made up here; nothing is read from the game or the real models.
  py -X utf8 -I -B tests/test_package.py"""
import hashlib, importlib.util, io, json, pathlib, sys, tempfile, zipfile
TOOLS = pathlib.Path(__file__).resolve().parents[1]/'tools'
spec = importlib.util.spec_from_file_location('package', TOOLS/'package.py'); pk = importlib.util.module_from_spec(spec); spec.loader.exec_module(pk)
sha = lambda b: hashlib.sha256(b).hexdigest(); count = 0
import runpy; runpy.run_path(str(pathlib.Path(__file__).with_name('test_player_keys.py')))      # the keys of a new installation
A = 'offline/addons/'


def need(ok, what, more=''):
    global count
    if not ok: sys.exit(f'WRONG: {what} {more}')
    count += 1


def packed(files):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, 'w') as z:
        for n, b in files.items(): z.writestr(n, b)
    return buf.getvalue()


def cso(k):
    body = b'DXBC'+bytes(20)+(40).to_bytes(4, 'little')+bytes([k])*12; key = hashlib.sha256(bytes([k])).digest()
    return key.hex(), b'AC6SHDR2'+key+hashlib.sha256(body).digest()+body


def main():
    model = {n: mark+n.encode()*9 for n, mark in pk.MODELS.items()}
    original, made = b'Kaydara FBX Binary  \0'+b'original'*20, b'AC6TEX01'+b'a picture of the game'
    pk.bought = lambda: {**{sha(b): n for n, b in model.items()}, sha(original): 'aircraft-control-joystick.zip:joystikS.fbx', sha(made): 'sparks-metal.ac6tex'}
    with tempfile.TemporaryDirectory(prefix='ac6vr-package-') as d:
        archive = pathlib.Path(d)/'AC6VRMOD-1a.zip'

        def audit(files, inner=(), list_as=None):
            files = dict(files); files['source.zip'] = packed({'AC6VRMOD/src/cabin_short.hpp': b'int a;', **dict(inner)})
            files['contents.json'] = json.dumps({'version': '1a', 'files': [{'path': n, 'sha256': sha((list_as or files).get(n, b))} for n, b in files.items()]}).encode()
            archive.write_bytes(packed({'AC6VRMOD/'+n: b for n, b in files.items()}))
            return pk.audit(archive)[0]
        archive.write_bytes(packed({'AC6VRMOD/x': b''}))
        whole = {b.removeprefix('missing: '): b'text' for b in pk.audit(archive)[0] if b.startswith('missing: ')}
        need(set(pk.MODELS) == {n.removeprefix(A) for n in whole if '.ac6' in n} and len(pk.MODELS) == 9 and 'licenses/MODELS.txt' in whole, 'the nine models and their note belong to the package')
        whole.update({A+n: b for n, b in model.items()}); whole.update({f'offline/addons/ac6vr-shaders/{n}.cso': b for n, b in map(cso, range(14))})
        need(audit(whole) == [], 'the package as it is meant', audit(whole))

        def refused(what, word, more=None, inner=(), less=()):
            said = audit({n: b for n, b in {**whole, **(more or {})}.items() if n not in less}, inner)
            need(any(word in s for s in said), what, said)
        # A tree is refused for what its zip would be refused for: a new long table is told before anything is built.
        tree = pathlib.Path(d)/'tree'
        for part in ('src', 'tests', 'tools'): (tree/part).mkdir(parents=True)
        table = lambda k: ('int a[]{'+','.join(str(i*7 % 1000) for i in range(k))+'};\n').encode()
        (tree/'src/short.hpp').write_bytes(table(200)); need(pk.refused(pk.sources(tree)) == [], 'a short table is let through')
        (tree/'src/long.hpp').write_bytes(table(400)); told = pk.refused(pk.sources(tree))
        need(told == ['embedded data? src/long.hpp: 400 numbers in a row'], 'a long table in a tree', told)
        (tree/'src/long.hpp').unlink(); (tree/'src/voice_static.hpp').write_bytes(table(64001)); need(pk.refused(pk.sources(tree)) == [], 'our own static of the radio', pk.refused(pk.sources(tree)))
        (tree/'src/voice_static.hpp').write_bytes(table(64200)); need(pk.refused(pk.sources(tree)) == ['embedded data? src/voice_static.hpp: 64200 numbers in a row'], 'more than was looked at')
        for n in model: refused('a model is missing', 'missing: '+A+n, less=[A+n])
        refused('the note is missing', 'missing: licenses/MODELS.txt', less=['licenses/MODELS.txt'])
        # Another name, another place, another kind.
        for n in ('seat.ac6mesh', 'pilot-old.ac6cloth', 'Cockpit.ac6mesh', 'cockpit.ac6mesh.bak'): refused('a model nobody has named', 'not on the list: '+A+n, {A+n: b'AC6CAB03 and so on'})
        refused('a named model in another folder', 'not on the list: offline/cockpit.ac6mesh', {'offline/cockpit.ac6mesh': model['cockpit.ac6mesh']})
        for n in ('joystikS.fbx', 'Gloves_Qa.obj', 'pilot.blend', 'Body_Albedo.png', 'cockpit.unitypackage', 'stick.dds'): refused('an original', 'forbidden kind of file: '+A+n, {A+n: b'original'})
        refused('an original under the name of a model', 'not the model that its name says: '+A+'stick.ac6mesh', {A+'stick.ac6mesh': original})
        refused('an original under the name of a model, by its sum', 'purchased or reference file: '+A+'stick.ac6mesh', {A+'stick.ac6mesh': original})
        refused('one model under the name of another', 'purchased or reference file: '+A+'pilot.ac6cloth', {A+'pilot.ac6cloth': model['cockpit.ac6mesh']})
        refused('an original under any name', 'purchased or reference file: README.txt', {'README.txt': original})
        # The source has neither.
        for n, b in model.items():
            refused('a model in the source', 'forbidden kind of file: source.zip:AC6VRMOD/tools/'+n, inner={'AC6VRMOD/tools/'+n: b})
            refused('a model in the source under another name', 'purchased or reference file: source.zip:AC6VRMOD/tools/a.txt', inner={'AC6VRMOD/tools/a.txt': b})
        refused('an original in the source', 'purchased or reference file: source.zip:AC6VRMOD/tools/a.txt', inner={'AC6VRMOD/tools/a.txt': original})
        # What is made from the game stays out as before.
        for n in ('sparks-metal.ac6tex', 'sparks.ac6tex', 'boot.wav', 'x.dcx', 'x.tpf', 'catch-up.txt'): refused('data of the game', 'not on the list: '+A+n, {A+n: made})
        # What is in the zip is what its own list says.
        torn = {**whole, A+'pilot-fine.ac6cloth': model['pilot-fine.ac6cloth'][:-1]}
        need(any('not as contents.json says: '+A+'pilot-fine.ac6cloth' in s for s in audit(torn, list_as=whole)), 'a model that is cut short')
    note = (TOOLS/'MODELS.txt').read_text('utf-8'); english, japanese = note.split('この配布物に入っているモデル')
    for part in (english, japanese): need(all(part.count(n) == 1 for n in pk.MODELS) and 'GPL-3.0' in part and 'AI' in part, 'MODELS.txt names every file, the GPL and AI in both languages')
    need('NOT under the GPL' in english and 'GPL-3.0 ではない' in japanese, 'MODELS.txt says that they are not under the GPL')
    print(f'package: {count} checks passed')


if __name__ == '__main__': main()
