"""Offline aggregate report from the one-shot HUD diagnostic. Never reads textures."""
import argparse
from dataclasses import dataclass
from pathlib import Path
import re


@dataclass(frozen=True)
class Delta:
    core: int
    present: int
    list_num: int
    ordinal: int
    changed: int
    rgb: int
    alpha: int
    x0: int
    y0: int
    x1: int
    y1: int
    width: int
    height: int

    def validate(self, warp):
        if (self.present, self.width, self.height) != ((76, 641, 359) if warp else (61, 1920, 1080)):
            raise ValueError("unexpected capture format or epoch")
        if not (self.core and self.list_num and self.ordinal == 94):
            raise ValueError("missing metadata or unexpected draw")
        if not max(self.rgb, self.alpha) <= self.changed <= self.rgb + self.alpha:
            raise ValueError("invalid channel counts")
        if not self.changed:
            if any((self.x0, self.y0, self.x1, self.y1)):
                raise ValueError("nonempty bounds for empty delta")
            return
        if not (0 <= self.x0 < self.x1 <= self.width and 0 <= self.y0 < self.y1 <= self.height):
            raise ValueError("invalid half-open bounds")
        if self.changed > (self.x1 - self.x0) * (self.y1 - self.y0):
            raise ValueError("pixel count exceeds bounding area")


PREFIX = "AC TEST HUD delta "
KEYS = "core present list ordinal changed rgb alpha x0 y0 x1 y1 width height"
FORMAT = re.compile(" ".join(k + r"=([0-9]{1,10})" for k in KEYS.split()))
WARP = re.compile(r"PASS WARP synthetic: only one indexed draw, frame=([0-9]+) "
                  r"epoch=([0-9]+) list=([0-9]+) ord=([0-9]+) RGB=([0-9]+) A=0 "
                  r"\[([0-9]+),([0-9]+)\.\.([0-9]+),([0-9]+)\) pitch padded width=641")


def parse(lines, warp=False):
    result = None
    for line in lines:
        if warp:
            if "PASS WARP synthetic:" not in line:
                continue
            match = WARP.fullmatch(line.strip())
            if not match:
                raise ValueError("unknown WARP result")
            core, epoch, num, rank, rgb, *bounds = map(int, match.groups())
            new = Delta(core, epoch, num, rank, rgb, rgb, 0, *bounds, 641, 359)
        else:
            if PREFIX not in line:
                continue
            match = FORMAT.fullmatch(line.partition(PREFIX)[2].strip())
            if not match:
                raise ValueError("rejected or incomplete delta")
            new = Delta(*map(int, match.groups()))
        if result is not None:
            raise ValueError("select one session only")
        new.validate(warp)
        result = new
    if result is None:
        raise ValueError("no diagnostic result")
    return result


def svg(d, warp=False):
    d.validate(warp)
    dx, dy = d.x1 - d.x0, d.y1 - d.y0
    panel = "WARP 合成試験  ／  ゲーム実測ではありません" if warp else "AC TEST  ／  黒背景の専用描画先"
    caption = (f"[{d.x0}, {d.x1}) × [{d.y0}, {d.y1})    ·    {dx} × {dy} px"
               if d.changed else "差分なし  ／  描画の有無は未確定")
    ratio = f"{100*d.changed/(dx*dy):.2f} %" if d.changed else "—"
    frame = f"F{d.core}    LIST {d.list_num}    HUD #94    {d.width} × {d.height}"
    # Outlines show only the enclosing rectangle. No inferred per-pixel mask.
    marks = ""
    if d.changed:
        marks = (f'<rect x="{d.x0}" y="{d.y0}" width="{dx}" height="{dy}" '
                 'fill="none" stroke="#ffb76d" stroke-width="3" vector-effect="non-scaling-stroke"/>')
    return f'''<svg xmlns="http://www.w3.org/2000/svg" width="1200" height="702" viewBox="0 0 1200 702">
<defs><pattern id="g" width="50" height="50" patternUnits="userSpaceOnUse">
<path d="M50 0H0V50" stroke="#293d48" fill="none"/></pattern></defs>
<rect width="1200" height="702" fill="#0d171f"/>
<g font-family="Yu Gothic UI,Meiryo,sans-serif" fill="#e0eaf1">
<text x="48" y="53" font-size="27" font-weight="bold">HUD 1描画の変化範囲</text>
<text x="1152" y="52" text-anchor="end" fill="#ffb76d" font-size="21">{panel}</text>
<text x="48" y="95" font-size="18" fill="#94bacb">{frame}</text>
<rect x="48" y="120" width="800" height="450" fill="url(#g)" stroke="#577789"/>
<svg x="48" y="120" width="800" height="450" viewBox="0 0 {d.width} {d.height}" preserveAspectRatio="none">{marks}</svg>
<g transform="translate(891 0)">
<text y="149" font-size="18" fill="#94bacb">変化した画素の合計</text>
<text y="212" font-size="53" font-weight="bold">{d.changed:,}</text>
<g font-size="19">
<text y="272">RGB</text><text x="258" y="272" text-anchor="end">{d.rgb:,}</text>
<text y="312">α</text><text x="258" y="312" text-anchor="end">{d.alpha:,}</text>
<text y="352">両方に変化</text><text x="258" y="352" text-anchor="end">{d.rgb+d.alpha-d.changed:,}</text>
<path d="M0 384H258" stroke="#425665"/>
<text y="426">外接矩形面積</text><text x="258" y="426" text-anchor="end">{dx*dy:,}</text>
<text y="470">矩形内の割合</text><text x="258" y="470" text-anchor="end">{ratio}</text>
</g></g>
<text x="48" y="615" font-size="22" fill="#ffb76d">{caption}</text>
<text x="48" y="662" fill="#94bacb" font-size="17">左上原点で右端と下端を除く外接矩形です。後続描画による遮蔽や対象の種類、ワールド座標は判定していません。</text>
</g></svg>'''


def self_test():
    sample = PREFIX + "core=1 present=61 list=16 ordinal=94 changed=4 rgb=3 alpha=2 x0=0 y0=0 x1=2 y1=2 width=1920 height=1080"
    assert "100.00 %" in svg(parse([sample]))
    empty = sample.replace("changed=4 rgb=3 alpha=2", "changed=0 rgb=0 alpha=0").replace("x1=2 y1=2", "x1=0 y1=0")
    assert "差分なし" in svg(parse([empty]))
    for lines in ([], [PREFIX+"rejected, retained=1"], [sample, sample], [sample[:-6]],
                  [sample.replace("rgb=3", "rgb=5")], [sample.replace("x1=2", "x1=1921")],
                  [sample.replace("y1=2", "y1=1")], [sample.replace("ordinal=94", "ordinal=95")],
                  [sample.replace("present=61", "present=62")], [empty.replace("x1=0", "x1=1")]):
        try:
            parse(lines)
        except ValueError:
            continue
        raise AssertionError("invalid report accepted")
    print("PASS report counts, empty bounds and ten rejection cases")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("log", type=Path, nargs="?")
    cli.add_argument("output", type=Path, nargs="?")
    cli.add_argument("--warp", action="store_true", help="read only synthetic WARP output")
    cli.add_argument("--self-test", action="store_true")
    args = cli.parse_args()
    if args.self_test:
        self_test()
    if args.log or args.output or not args.self_test:
        if not args.log or not args.output or args.output.suffix.lower() != ".svg":
            cli.error("expected input log and new output .svg")
        with args.log.open(encoding="utf-8-sig", errors="replace") as stream:
            result = parse(stream, args.warp)
        args.output.parent.mkdir(exist_ok=True, parents=True)
        with args.output.open("x", encoding="utf-8") as out:
            out.write(svg(result, args.warp))
        print(result)
