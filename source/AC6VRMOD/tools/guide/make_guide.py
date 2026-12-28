"""make_guide.py [--check] [--src DIR ...]: src/pause_guide.hpp (the pause menu) and tools/GuideText.cs (AC6VR.exe) from guide.json and boxes.json.
--check changes nothing and ends with 1 when one of them is not what the json files say.
An entry that needs something ("needs": a word of the add-on) is told by AC6VR.exe as the add-on beside it is. In the pause menu, which is part of
the add-on, it is told as the sources are: ../../src, or the folders after --src. So the header is made again when such a feature comes in."""
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
LINES, WIDE, MOST = 6, 1000, 7


def load():
    pages = json.loads((HERE / "guide.json").read_text(encoding="utf-8"))["pages"]
    at = HERE / "boxes.json"
    boxes = json.loads(at.read_text(encoding="utf-8")) if at.exists() else {}
    for p in pages:
        assert len(p["entries"]) <= MOST, p["key"]
        of = p.get("picture", p["key"])                    # a page can have the picture of another one
        p["picture"] = of if of in boxes else ""
        p["whole"] = [p["name"][k] if p["group"][k] == p["name"][k] else p["group"][k] + ("：", ": ")[k] + p["name"][k] for k in (0, 1)]
        for e in p["entries"]:
            assert all(len(h) <= LINES for h in e["help"] + e.get("without", [])), e["name"]
            assert "needs" in e or "without" not in e, e["name"]
            parts = [e["part"]] if isinstance(e["part"], str) else e["part"]
            assert len(parts) <= 2, e["part"]
            e["box"] = []
            for part, corner in zip(parts, e.get("corner", ["tl"] * len(parts)), strict=True):
                box = boxes.get(of, {}).get(part) if part else None
                assert box or not part or not p["picture"], part
                if box:
                    wide, high = boxes[of]["size"]
                    box = [round(box[0] * WIDE / wide), round(box[1] * WIDE / high), round(box[2] * WIDE / wide), round(box[3] * WIDE / high)]
                    assert all(0 <= v <= WIDE for v in box) and box[2] and box[3], part
                    e["box"].append([*box, ["tl", "tr", "bl", "br"].index(corner)])
            e["box"] += [[0] * 5] * (2 - len(e["box"]))
    assert pages[-1]["key"] == "normal"
    return pages


def sources():
    a = sys.argv[1:]
    folders = [Path(p) for p in a[a.index("--src") + 1:]] if "--src" in a else [ROOT / "src"]
    files = [p for d in folders for p in sorted(d.glob("*.[ch]pp")) if p.name != "pause_guide.hpp"]
    return "\n".join(p.read_text(encoding="utf-8", errors="replace") for p in files) if any(p.name == "addon.cpp" for p in files) else None


def told(pages):
    """The pages as this version of the add-on is. Without its sources: everything is there."""
    text = sources()
    out = []
    for p in pages:
        entries = []
        for e in p["entries"]:
            if text is None or "needs" not in e or e["needs"] in text:
                entries.append(e)
            elif "without" in e:
                entries.append({**e, "help": e["without"]})
        if entries:                                        # a page of what is not made is not there
            out.append({**p, "entries": entries})
    return out


def quote(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def hpp(pages):
    out = ["#pragma once",
           "// The guide to the controls in the pause menu (docs/pause_menu.md). Made by tools/guide/make_guide.py from guide.json: change that one.",
           "#include <array>", "#include <string_view>", "", "namespace ac6::guide {",
           "struct Entry {", "    std::array<std::wstring_view, 2> name;                       // English, Japanese",
           f"    std::array<std::array<std::wstring_view, {LINES}>, 2> help;",
           "    std::array<std::array<int, 5>, 2> box;                       // x y w h in the picture, in thousandths (w 0 = not in it), and the corner of its number: 1 right, 2 low", "};",
           "struct Page { std::array<std::wstring_view, 2> name; const wchar_t* picture; int count; std::array<Entry, 7> entry; };",
           f"inline constexpr std::array<Page, {len(pages)}> kPages{{{{"]
    for p in pages:
        out.append(f"    {{{{L{quote(p['whole'][1])}, L{quote(p['whole'][0])}}}, L{quote('GUIDE_' + p['picture'].upper() if p['picture'] else '')}, {len(p['entries'])}, {{{{")
        for e in p["entries"]:
            text = [", ".join("L" + quote(x) for x in e["help"][k]) for k in (1, 0)]
            out.append(f"        {{{{L{quote(e['name'][1])}, L{quote(e['name'][0])}}}, {{{{{{{text[0]}}}, {{{text[1]}}}}}}}, {{{{{', '.join('{' + ', '.join(map(str, b)) + '}' for b in e['box'])}}}}}}},")
        out.append("    }}},")
    out += ["}};",
            "// In the normal view its own page comes first.",
            "[[nodiscard]] constexpr int pages(bool) noexcept { return int(kPages.size()); }",
            "[[nodiscard]] constexpr const Page& page(bool normal, int n) noexcept { return kPages[size_t(normal ? (n + int(kPages.size()) - 1) % int(kPages.size()) : n)]; }",
            "// The page to begin with: for a player without VR hands that of the gamepad.",
            f"[[nodiscard]] constexpr int start(bool normal, bool hands) noexcept {{ return normal || hands ? 0 : {[p['key'] for p in pages].index('gamepad')}; }}",
            "[[nodiscard]] constexpr int entries(bool normal, int n) noexcept { return page(normal, n).count; }", "}  // namespace ac6::guide", ""]
    return "\n".join(out)


def cs(pages):
    out = ["// The guide to the controls in AC6VR.exe. Made by tools/guide/make_guide.py from guide.json: change that one.",
           "static class GuideText", "{",
           "    // [page][0] = {name Japanese, name English, picture, its group Japanese, English}; then for every entry {name, name, help, help}, and x, y, w, h, corner of its two boxes: thousandths of the picture (w 0: none); its number is at the corner, 1 right, 2 low. Last: the word in the add-on that the entry needs (or nothing), and its two helps without it (nothing: no such entry then).",
           "    public static readonly string[][][] Pages={"]
    for p in pages:
        out.append("        new[]{new[]{" + ",".join(quote(x) for x in (*p["name"], "GUIDE_" + p["picture"].upper() + ".jpg" if p["picture"] else "", *p["group"])) + "},")
        for e in p["entries"]:
            out.append("            new[]{" + ",".join(quote(x) for x in (*e["name"], *("\n".join(h) for h in e["help"]), *(str(v) for b in e["box"] for v in b),
                                                                  e.get("needs", ""), *("\n".join(h) for h in e.get("without", [[], []])))).replace("\n", "\\n") + "},")
        out[-1] = out[-1][:-1] + "},"
    out[-1] = out[-1][:-1]
    out += ["    };", "}", ""]
    return "\n".join(out)


def main():
    pages = load()
    bad = 0
    for path, text in ((ROOT / "src/pause_guide.hpp", hpp(told(pages))), (ROOT / "tools/GuideText.cs", cs(pages))):
        if path.exists() and path.read_text(encoding="utf-8") == text:
            continue
        if "--check" in sys.argv:
            print("not as guide.json and the sources say:", path.name, "- run", Path(__file__).name, "without --check")
            bad = 1
        else:
            path.write_text(text, encoding="utf-8", newline="\n")
            print("made", path.name)
    return bad


if __name__ == "__main__":
    sys.exit(main())
