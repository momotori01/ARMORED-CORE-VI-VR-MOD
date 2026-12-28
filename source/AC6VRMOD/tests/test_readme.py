"""py -I -B tests/test_readme.py [tree]: tools/README.txt, the text in the package, against the programs it speaks of. Reads only.
Every name in quotes is one that AC6VR.exe or the pause menu shows; what it says of the co-op and of the game's version is so; both languages have the same parts."""
import pathlib, re, sys
T = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[1])
OTHERS = {'Windows protected your PC', 'More info', 'Run anyway', 'Windows によって PC が保護されました', '詳細情報', '実行', '管理 → ローカルファイルを閲覧'}      # Windows and Steam say these

def wide(s): return sum(2 if ord(c) > 0x2E7F else 1 for c in s)

def problems(readme, sources, version, coop):
    bad = []
    for more in (True, False):                     # with and without the lines about the programs that enlarge (tools/package.py)
        lines = [l.removeprefix('{hdtex}') for l in readme.replace('\r', '').split('\n') if more or not l.startswith('{hdtex}')]
        bad += [f'longer than the others: {l[:60]}' for l in lines if wide(l) > 122]
        parts = re.split(r'\n日本語\n=+\n', '\n'.join(lines))
        if len(parts) != 2: return bad+['two languages expected']
        shape = []
        for name, part, quoted, head in (('English', parts[0], r'"([^"\n]{2,70})"', r'(?m)^([A-Z][A-Z ]+)$'), ('Japanese', parts[1], r'「([^」\n]{2,70})」', r'\n\n([^\n。：]{2,14})\n(?=\S)')):
            heads = re.findall(head, part); flat = re.sub(r'\n[ ]+', ' ', part)
            if name == 'English' and (odd := [c for c in flat if ord(c) > 0x7E and c not in '日本語の説明は下にある。']): bad.append(f'English with {odd[:5]}')
            for q in dict.fromkeys(re.findall(quoted, flat)):
                if q not in OTHERS and q not in heads and q.replace(' ', '') not in sources: bad.append(f'{name}: nothing is called so: {q}')
            shape.append([len(re.findall(r'(?m)^(?:- |\d\. )', s)) for s in re.split(head, part)[2::2]])
        if shape[0] != shape[1]: bad.append(f'the parts of the two languages differ: {shape}')
        if version not in ''.join(parts): bad.append(f'the version of the game, {version}, is not there')
        for told, part in (('Co-op is still being tried out', parts[0]), ('協力プレイは試験中', parts[1])):
            if (told in part) == coop: bad.append('the co-op '+('is in the menus now: ' if coop else 'is not in the menus: ')+told)
    return list(dict.fromkeys(bad))

# Names that a setting had before. What a player reads has the new one everywhere: the text in quotes of the sources (not the log's, not the notes behind //), the guide, the README.
RETIRED = {'コクピット振動緩和 / Cockpit vibration damping': r'ヘッドボブ|[Hh][Ee][Aa][Dd][ -]?[Bb][Oo][Bb](?![A-Za-z_])'}      # HEAD_BOB, its name in the file, stays
def travel(seat, guide):
    """How far the seat goes: the guide has the numbers of SeatTravel in src/seat_home.hpp."""
    reach, rise = (round(float(re.search(rf'\b{w}\s*=\s*(\d*\.\d+)f', seat[seat.index('struct SeatTravel'):])[1])*100) for w in ('reach', 'rise'))
    return [] if f'前後に {reach} cm、上下に {rise} cm まで' in guide and f'Up to {reach} cm forward or back, {rise} cm up or down' in guide else ['tools/guide/guide.json: the seat goes otherwise in src/seat_home.hpp']

def retired(files):
    bad = []
    for name, s in files.items():
        for i, line in enumerate(s.split('\n'), 1):
            if name.endswith(('.cs', '.cpp', '.hpp')): line = '' if re.search(r'\bLOG[A-Z]?\(', line) else ' '.join(m[1] for m in re.finditer(r'("(?:[^"\\]|\\.)*")|//.*', line) if m[1])
            bad += [f'{name}:{i}: the old name of {new}: {line.strip()[:70]}' for new, old in RETIRED.items() if re.search(old, line)]
    for new in RETIRED:
        for name in ('src/pause_settings.hpp', 'tools/Launcher.cs', 'tools/guide/guide.json'):
            flat = re.sub(r'",\s*"', ' ', files[name])
            bad += [f'{name}: not there: {w}' for w in new.split(' / ') if w.lower() not in flat.lower()]
    return bad

def sizes(table, app):
    """The size of the body: AC6VR.exe has the steps of src/body_size.hpp, in their order, and the same first one."""
    cm = [int(x) for x in re.search(r'kCm\{([\d,\s]+)\}', table)[1].split(',')]; first = int(re.search(r'kFirst\s*=\s*(\d+)', table)[1])
    got = re.search(r'var tall=new Pick\(new\[\]\{([^}]*)\},new\[\]\{([\d,]*)\}', app); kind = re.search(r'Name=BodySize,First=(\d+),Most=(\d+)', app)
    ok = got and kind and got[1] == ','.join(f'"{x} cm"' for x in cm) and got[2] == ','.join(str(i) for i in range(len(cm))) and [int(kind[1]), int(kind[2])] == [first, len(cm)-1]
    return [] if ok else ['tools/Launcher.cs: the sizes of the body are not those of src/body_size.hpp']

def held(readme, textures):
    """While the finer AC parts are held back (the switch behind HdTextures.State.Held), the README says so in both languages, and not a day longer."""
    name = re.search(r'new State\{Held=(\w+),', textures)
    if not name: return []
    on = re.search(rf'static bool {name[1]}=(true|false);', textures)[1] == 'true'; offers = '"High detail"' in readme or '「高精細」' in readme
    says = ['"AC textures" in AC6VR.exe cannot be used in this version' in readme, '「AC のテクスチャ」は、この版では使えない' in readme]
    return [] if says == [on]*2 and offers != on else [f'tools/README.txt says something else than tools/HdTextures.cs, where {name[1]} is {str(on).lower()}']

def main():
    text = lambda p: p.read_text(encoding='utf-8-sig', errors='replace')
    sources = ''.join(text(p) for d in ('tools', 'src') for p in sorted((T/d).glob('*')) if p.suffix in ('.cs', '.cpp', '.hpp')).replace('\\"', '"').replace(' ', '')
    readme = text(T/'tools/README.txt'); n = re.search(r'GameVersion="(\d+)\.(\d+)', text(T/'tools/Faults.cs')); version = f'{n[1]}.{int(n[2]):02}'
    coop = 'kCoopRows=true' in text(T/'src/addon.cpp').replace(' ', '')
    bad = problems(readme, sources, version, coop)
    told = {p.relative_to(T).as_posix(): text(p).replace('\r', '') for d in ('tools', 'src', 'tools/guide') for p in sorted((T/d).glob('*')) if p.suffix in ('.cs', '.cpp', '.hpp', '.json', '.txt')}
    bad += retired(told)
    # AC6VR.exe has a row only when the add-on has these words in it: words that nobody writes there would take the row away for good.
    mod = ''.join(s for n, s in told.items() if n.startswith('src/')); rows = re.findall(r'\bKnows\("([^"]+)"\)', told['tools/Launcher.cs'])
    names = {'AC6VR_'+w for w in re.findall(r'"([A-Z_]{3,})"', told['src/view_choice.hpp']+told['src/pause_settings.hpp'])}
    bad += [f'tools/Launcher.cs: the add-on never says: {w}' for w in dict.fromkeys(rows) if w not in mod and w not in names]; assert len(rows) > 9
    table = told['src/body_size.hpp']; bad += sizes(table, told['tools/Launcher.cs'])
    for old in ('kCm{1', 'kFirst = '): assert old in table and sizes(table.replace(old, old+'1'), told['tools/Launcher.cs']), 'the test does not find another size of the body'
    seat = told['src/seat_home.hpp']; bad += travel(seat, told['tools/guide/guide.json'])
    for w in ('reach', 'rise'): assert travel(re.sub(rf'\b{w}(\s*=\s*)\d*\.\d+f', r'%s\g<1>.55f' % w, seat), told['tools/guide/guide.json']), 'the test does not find another way of the seat'
    for name, old in (('src/pause_settings.hpp', 'x(L"ヘッドボブ除去")'), ('tools/Launcher.cs', 'L("Head bob removal")'), ('tools/README.txt', 'head bob'), ('tools/guide/guide.json', 'DMP：ヘッドボブ除去。')):
        assert any(b.startswith(name) for b in retired({**told, name: told[name]+'\n'+old}) if b not in bad), f'the test does not find the old name in {name}'
    assert not retired({**told, 'src/x.hpp': 'LOGI("head bob %d")\nx("HEAD_BOB");  // see "Head bob"'}) or bad
    for new in ('コクピット振動緩和', 'ockpit vibration damping'): assert len(retired({**told, 'tools/Launcher.cs': told['tools/Launcher.cs'].replace(new, 'x')})) > len(bad)
    finer = told['tools/HdTextures.cs']; wrong = held(readme, finer); bad += wrong
    turned = re.sub(r'(static bool (\w+)=)(true|false);', lambda m: m[1]+('false' if m[3] == 'true' else 'true')+';' if f'new State{{Held={m[2]},' in finer else m[0], finer)
    assert turned == finer or wrong or held(readme, turned), 'the test does not find that the README and HdTextures.cs differ'
    # The test itself: each kind of mistake is found.
    for old, new, what in (('"MOD off"', '"Mod aus"', 'nothing is called so'), ('「MOD オフ」', '「停止する物」', 'nothing is called so'), (version, '9.99', 'version of the game'), ('\nPLAYING ONLINE\n', '\nPLAYING ONLINE\nCo-op is still being tried out\n', 'the co-op is in the menus now') if coop else ('Co-op is still being', 'Co-op is not any more', 'co-op'),
                           ('\n- ', '\n  ', 'parts of the two'), ('\nPLAY\n', '\nPLAY\n'+'x'*130+'\n', 'longer than')):
        assert old in readme and any(what in b for b in problems(readme.replace(old, new), sources, version, coop)), f'the test does not find: {what}'
    print('\n'.join(bad) or 'readme: as the programs are'); return 1 if bad else 0

if __name__ == '__main__': sys.exit(main())
