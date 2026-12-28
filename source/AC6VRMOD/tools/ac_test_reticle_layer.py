"""Verify a local AC TEST group capture. --archive writes a fresh review directory.

All rendered pixels come from reticle.ac6layer. The final dual HUD is strictly
a validation input. No screen capture, game access or external dependencies.
"""
import argparse
import csv
from datetime import datetime
from html import escape
import json
import os
from pathlib import Path
import runpy
import struct
from typing import NamedTuple

ROOT = Path(__file__).resolve().parents[1]
RET = runpy.run_path(str(Path(__file__).with_name("ac_test_reticle.py")))
require = RET["require"]
HEADER = struct.Struct("<8sIIIqIII")
PIXEL = struct.Struct("<II")
LIMIT = 16384


class Layer(NamedTuple):
    frame: int
    width: int
    height: int
    qpc: int
    first: int
    second: int
    additive: int
    pixels: tuple


def decode(data):
    require(HEADER.size <= len(data) <= HEADER.size+LIMIT*PIXEL.size, "layer length")
    magic, frame, width, height, qpc, first, second, additive = HEADER.unpack_from(data)
    require(magic == b"AC6LYR01" and frame and qpc > 0, "layer header")
    require((width, height) == (RET["WIDTH"], RET["HEIGHT"]), "unexpected resolution")
    require(first and second and additive <= first + second <= LIMIT
            and len(data) == HEADER.size+(first+second)*PIXEL.size, "layer counters")
    pixels = tuple(PIXEL.iter_unpack(memoryview(data)[HEADER.size:]))
    previous = -1
    zero_alpha = 0
    for index, rgba in pixels:
        require(previous < index < width*height and rgba, "duplicate, unordered or invalid pixel")
        previous = index
        zero_alpha += rgba >> 24 == 0
    require(additive == zero_alpha, "additive count mismatch")
    return Layer(frame, width, height, qpc, first, second, additive, pixels)


def check_log(text, layer):
    prefix = "AC TEST reticle layer "
    lines = [line.partition(prefix)[2] for line in text.splitlines() if prefix in line]
    expected = (f"core={layer.frame} qpc={layer.qpc} width={layer.width} height={layer.height} "
                f"first={layer.first} second={layer.second} additive={layer.additive} removed=0")
    require(lines == [expected] and "AC TEST layer file incomplete" not in text
            and "AC TEST layer file unavailable" not in text, "missing, mismatched or failed layer log")


def check_final(layer, data):
    header = RET["HEADER"]
    plane = layer.width*layer.height*4
    require(len(data) == header.size+2*plane, "incomplete final HUD")
    magic, w, h, fmt, frame, present, reads, writes, qpc, *_ = header.unpack_from(data)
    require((magic, w, h, fmt, frame, present, reads, writes, qpc) ==
            (b"AC6DSP01", layer.width, layer.height, 28, layer.frame, 61, 1, 1, layer.qpc),
            "final HUD frame mismatch")
    white_vs_over = 0
    for i, rgba in layer.pixels:
        offset = header.size+i*4
        require(struct.unpack_from("<I", data, offset)[0] == rgba, "different final black pixel")
        require(struct.unpack_from("<I", data, offset+plane)[0] == 0xffffffff, "different final white pixel")
        white_vs_over += composite(rgba, 255) != (255, 255, 255)
    return dict(black_matches=len(layer.pixels), white_unchanged=len(layer.pixels),
                white_vs_over=white_vs_over)


def verify(layer, report):
    require(report["kind"] == "group" and report["verified"] and
            (report["core"], report["qpc"]) == (layer.frame, layer.qpc), "not a verified same-frame group")
    # This classifier covers the stationary trainer only. No color filtering
    # is used to populate the layer. An unexpected pixel rejects the entire file.
    outer, inner = set(), set()
    for i, rgba in layer.pixels:
        red, alpha = rgba & 255, rgba >> 24
        require(red and not rgba & 0x00ffff00 and alpha in (0, red), "unexpected lock color profile")
        (outer if alpha == 0 else inner).add(i)
    groups = RET["classify"](outer, inner)
    require(groups == report["predicted"], "layer positions differ from final HUD")
    for n, count, alpha in (("9495", layer.first, layer.first-layer.additive),
                            ("96", layer.second, layer.second)):
        values = report["measured"][n]
        require(all(values[k] == v for k,v in groups[n].items())
                and (values["changed"], values["rgb"], values["alpha"]) == (count, count, alpha),
                "group mask or channel counts disagree with layer")
    return dict(verified=True, source="reticle.ac6layer", frame=layer.frame, qpc=layer.qpc,
                width=layer.width, height=layer.height, first=layer.first, second=layer.second,
                additive=layer.additive, total=RET["summary"](outer|inner), groups=groups,
                command_list=report["command_list"], follow_up=report["follow_up"],
                removed_from_hud=False)


def inspect_session(folder):
    folder = Path(folder)
    with (folder/"reticle.ac6layer").open("rb") as stream:
        layer = decode(stream.read(HEADER.size+LIMIT*PIXEL.size+1))
    # ac_test_reticle checks the pass, publication, clock, camera and both
    # group change signatures independently of the sparse-layer parser.
    report = RET["analyze"](folder)
    check_log((folder/"AC6VR.log").read_text(encoding="utf-8-sig", errors="replace"), layer)
    comparison = check_final(layer, (folder/"display.ac6hud").read_bytes())
    return layer, dict(verify(layer, report), comparison=comparison)


def analyze(folder):
    return inspect_session(folder)[1]


def composite(rgba, background):
    """ONE / INV_SRC_ALPHA, UNORM8, with emission even at zero alpha."""
    remaining = ((255-(rgba >> 24))*background+127)//255
    return tuple(min(255, ((rgba >> shift) & 255)+remaining) for shift in (0,8,16))


def diagram(layer):
    # Keep the drawing independent of the HUD, passes and logs. The third view
    # is a categorical legend, not a second approximation of the source colors.
    w, h = 1816, 850
    ops = []
    def box(x,y,width,height,color):
        ops.append(("rect", x,y,width,height,color))
    def text(x,y,label,size=22,color="#e2edf4",bold=False):
        ops.append(("text",x,y,label,size,color,bold))
    bg, muted, accent = "#0d1722", "#a7bfce", "#64dfd7"
    box(0,0,w,h,bg)
    text(44,29,"AC TEST   /   RGBA8     •     AC6LYR01",19,accent,True)
    text(44,66,"専用照準レイヤーの確認",39,bold=True)
    text(1142,39,f"F{layer.frame}     QPC {layer.qpc}",24,bold=True)
    text(1142,84,f"{layer.width} × {layer.height}     合計 {len(layer.pixels):,} 画素",22,muted)
    x0,y0,x1,y1 = RET["bounds"]([p for p,_ in layer.pixels])
    scale = min(4, 528//(x1-x0), 344//(y1-y0))
    require(scale >= 1, "unexpected diagram bounds")
    for k,title in enumerate(("黒背景に合成","白背景での予測（保存した α を使用）","専用層の画素分類")):
        left=44+584*k
        text(left,157,title,25,bold=True)
        box(left-1,205,562,386,"#455a6b")
        box(left,206,560,384,("#000000","#ffffff","#162739")[k])
        ox=left+(560-(x1-x0)*scale)//2
        oy=206+(384-(y1-y0)*scale)//2
        for i,rgba in layer.pixels:
            if k==2:
                color="#ff8776" if rgba>>24 else accent
            else:
                color="#%02x%02x%02x" % composite(rgba,255*k)
            box(ox+(i%layer.width-x0)*scale,oy+(i//layer.width-y0)*scale,scale,scale,color)
    text(44,610,"加算色を含む元の RGB を表示",20,muted)
    text(628,610,"ONE / INV_SRC_ALPHA で合成",20,muted)
    text(1212,610,f"加算 {layer.additive} 画素",20,accent,True)
    text(1440,610,f"α あり {len(layer.pixels)-layer.additive} 画素",20,"#ff8776",True)
    box(44,666,1728,1,"#3f5364")
    text(44,689,f"外弧・内弧・中心点   {layer.first} 画素      ＋      4 目盛   {layer.second} 画素",25,bold=True)
    text(1115,689,f"外接範囲 {x1-x0} × {y1-y0} px     拡大率 {scale} 倍",23,muted)
    text(44,749,"実測では黒面が専用層と一致し、白面は全対象画素が白でした。中央の図は合成式を仮定した予測です。",21,muted)
    text(44,790,"通常面の照準は残っています。対象の機体やワールド座標との対応は未確認です。",20,muted)
    return w,h,ops


def svg(w,h,ops):
    parts=[f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">',
           '<g font-family="Yu Gothic UI,Meiryo,sans-serif">']
    for op in ops:
        if op[0]=="rect":
            _,x,y,a,b,color=op
            parts.append(f'<rect x="{x}" y="{y}" width="{a}" height="{b}" fill="{color}"/>')
        else:
            _,x,y,s,size,color,bold=op
            weight=700 if bold else 400
            parts.append(f'<text x="{x}" y="{y+size}" fill="{color}" font-size="{size}" '
                         f'font-weight="{weight}">{escape(s)}</text>')
    return "\n".join(parts+["</g></svg>"])


def preview(w,h,ops):
    """Optional PNG for local viewers. SVG is always available."""
    fontdir=Path(os.environ.get("WINDIR","C:/Windows"))/"Fonts"
    fonts=[fontdir/"meiryo.ttc",fontdir/"meiryob.ttc"]
    if not all(f.is_file() for f in fonts):
        return None
    try:
        from PIL import Image, ImageDraw, ImageFont
    except ImportError:
        return None
    img=Image.new("RGB",(w,h))
    draw=ImageDraw.Draw(img)
    cache={}
    for op in ops:
        if op[0]=="rect":
            _,x,y,a,b,color=op
            draw.rectangle((x,y,x+a-1,y+b-1),fill=color)
        else:
            _,x,y,s,size,color,bold=op
            if (size,bold) not in cache:
                cache[size,bold]=ImageFont.truetype(str(fonts[bold]),size)
            draw.text((x,y),s,font=cache[size,bold],fill=color,anchor="lt")
    return img


def archive(folder):
    layer, report = inspect_session(folder)
    scene = diagram(layer)
    vector = svg(*scene)
    raster = preview(*scene)
    stamp = datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    dest = ROOT/"確認画像"/f"{stamp}_AC_TEST_専用照準_F{layer.frame}"
    dest.mkdir(parents=True,exist_ok=False)
    with (dest/"reticle.svg").open("x",encoding="utf-8") as out:
        out.write(vector)
    if raster is not None:
        with (dest/"reticle.png").open("xb") as out:
            raster.save(out,format="PNG")
    with (dest/"summary.json").open("x",encoding="utf-8") as out:
        json.dump(report,out,indent=2)
    return dict(report,archive=str(dest))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session",type=Path)
    parser.add_argument("--archive",action="store_true",help="save a new timestamped review directory")
    args=parser.parse_args()
    try:
        print(json.dumps((archive if args.archive else analyze)(args.session),indent=2))
    except (OSError,ValueError,KeyError,IndexError,TypeError,struct.error,csv.Error) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
