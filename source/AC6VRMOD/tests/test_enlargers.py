"""tools/package.py: the programs that enlarge the pictures of the AC's parts go in whole, each the known file, with all of their terms, or not at all. Made-up files.
  py -X utf8 -I -B tests/test_enlargers.py"""
import hashlib, importlib.util, io, json, pathlib, sys, tempfile, zipfile
TOOLS = pathlib.Path(__file__).resolve().parents[1]/'tools'
spec = importlib.util.spec_from_file_location('package', TOOLS/'package.py'); pk = importlib.util.module_from_spec(spec); spec.loader.exec_module(pk)
sha = lambda b: hashlib.sha256(b).hexdigest(); count = 0; IN = pk.ENLARGE_IN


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
    real = pk.enlarging((TOOLS/'HdTextures.cs').read_text('utf-8'))
    need(len(real) == 5 and sum(n.endswith('.exe') for n in real) == 2, 'the table of tools/HdTextures.cs', real)
    files = {n: b'a program, '+n.encode()*9 for n in real}
    table = '\n'.join(f'{{"{n}","{sha(b)}"}},' for n, b in files.items())
    terms = {'Licenses/'+n: whose+b' and the rest of the terms '*30 for n, whose in pk.TERMS}
    pk.bought = dict
    with tempfile.TemporaryDirectory(prefix='ac6vr-enlargers-') as d:
        d = pathlib.Path(d); pk.ENLARGE = d/'bin'; archive = d/'AC6VRMOD-1a.zip'
        def stand(change=None):
            """What tools/package.py takes when these files are there: ([entries], what is missing)"""
            for n, b in {**files, **terms, **(change or {})}.items():
                p = pk.ENLARGE/n; p.parent.mkdir(parents=True, exist_ok=True); p.unlink(missing_ok=True)
                if b is not None: p.write_bytes(b)
            return pk.enlargers(table)
        more, without = stand(); need(not without and len(more) == 12 and {n for n, _, _ in more} == {IN+n for n in files} | {'licenses/'+n for n, _ in pk.TERMS}, 'all of them', without)
        for n in [*files, *terms]:
            out, bad = stand({n: None}); need(out == [] and len(bad) == 1 and pathlib.Path(n).name in bad[0], f'none without {n}', bad)
            out, bad = stand({n: b'something else'}); need(out == [] and bad, f'none with another {n}', bad)
        need(pk.enlargers('no table')[0] == [], 'no table, no programs')

        def audit(files, source=table):
            files = {**files, 'source.zip': packed({'AC6VRMOD/src/cabin_short.hpp': b'int a;', 'AC6VRMOD/tools/HdTextures.cs': source.encode()})}
            files['contents.json'] = json.dumps({'version': '1a', 'files': [{'path': n, 'sha256': sha(b)} for n, b in files.items()]}).encode()
            archive.write_bytes(packed({'AC6VRMOD/'+n: b for n, b in files.items()})); return pk.audit(archive)[0]
        archive.write_bytes(packed({'AC6VRMOD/x': b''}))
        whole = {b.removeprefix('missing: '): b'text' for b in pk.audit(archive)[0] if b.startswith('missing: ')}
        whole.update({pk.ADDONS+n: mark+n.encode() for n, mark in pk.MODELS.items()}); whole.update({f'offline/addons/ac6vr-shaders/{n}.cso': b for n, b in map(cso, range(14))})
        need(audit(whole) == [], 'a package without them', audit(whole))
        full = {**whole, **{n: b for n, b, _ in more}}; need(audit(full) == [], 'a package with them', audit(full))

        def refused(what, word, change):
            said = audit({n: b for n, b in {**full, **change}.items() if b is not None}); need(any(word in s for s in said), what, said)
        for n in files:
            refused('another program', 'not the file that tools/HdTextures.cs runs: '+IN+n, {IN+n: b'something else'}); refused('one is missing', 'missing: '+IN+n, {IN+n: None})
        for n, _ in pk.TERMS:
            refused('terms are missing', 'missing: licenses/'+n, {'licenses/'+n: None}); refused('other terms', 'these are not the terms: licenses/'+n, {'licenses/'+n: b'something else'})
        for n in ('waifu2x/models/other.bin', 'more.exe', 'Licenses/ncnn-BSD3.txt'): refused('something more beside them', 'not on the list: '+IN+n, {IN+n: b'x'})
        for n in ('offline/hdtex/mod/parts/hd_m_1080.partsbnd.dcx', 'offline/hdtex/sources.txt', 'offline/hdtex/on.txt'): refused('what was made with them', 'not on the list: '+n, {n: b'x'})
    text = (TOOLS/'README.txt').read_text('utf-8-sig').replace('\r\n', '\n'); told = [l for l in text.split('\n') if l.startswith('{hdtex}')]
    need(len(told) >= 8 and '{hdtex}' not in pk.readme(text, True)+pk.readme(text, False), 'the marks do not reach the player')
    need(all(l.removeprefix('{hdtex}') in pk.readme(text, True) for l in told) and 'AC textures' not in pk.readme(text, False) and 'AC のテクスチャ' not in pk.readme(text, False), 'the README speaks of them only with them')
    print(f'enlargers: {count} checks passed')


if __name__ == '__main__': main()
