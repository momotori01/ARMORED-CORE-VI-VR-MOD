"""Keep local snapshots of review sheets independently of the build directory."""
import argparse
from datetime import datetime
from html import escape
from pathlib import Path
import shutil
from urllib.parse import quote
from uuid import uuid4

ROOT = Path(__file__).resolve().parents[1]
GALLERY = ROOT / "確認画像"
IMAGES = {".png", ".jpg", ".jpeg", ".webp", ".gif"}


def images(folder):
    return sorted((p for p in folder.iterdir() if p.is_file() and p.suffix.lower() in IMAGES),
                  key=lambda p: (p.stat().st_mtime_ns, p.name), reverse=True)


def index():
    page = ['''<!doctype html><html lang="ja"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>AC6VR | 確認画像</title>
<style>body{background:#101317;color:#eef2f6;font:16px system-ui;margin:4vw}
h1{font-size:24px}summary{cursor:pointer;padding:1em 0;color:#adc5d8}
section{display:grid;grid-template-columns:repeat(auto-fill,minmax(min(360px,100%),1fr));gap:18px}
a{color:inherit;text-decoration:none;background:#1e262e;padding:10px;overflow-wrap:anywhere}
img{width:100%;height:245px;object-fit:contain;background:#090b0c;display:block;margin-bottom:10px}
a:hover{outline:1px solid #8acdd7}small{color:#92a5b3}</style>
<h1>AC6VR　確認画像</h1><p>新しい順に表示しています。画像を選ぶと原寸で開きます。</p>''']
    for group in sorted(GALLERY.iterdir(), reverse=True):
        if not group.is_dir() or not group.name[:8].isdigit():
            continue
        files = images(group)
        page.append(f'<details open><summary>{escape(group.name)}　{len(files)} 枚</summary><section>')
        for f in files:
            url = quote(f.relative_to(GALLERY).as_posix())
            name = escape(f.name)
            stamp = datetime.fromtimestamp(f.stat().st_mtime).strftime("%m/%d %H:%M")
            page.append(f'<a href="{url}"><img loading="lazy" alt="{name}" src="{url}">{name} <small>{stamp}</small></a>')
        page.append('</section></details>')
    page.append('</html>')
    tmp = GALLERY / (uuid4().hex + ".tmp")
    tmp.write_text("\n".join(page), encoding="utf-8")
    tmp.replace(GALLERY / "index.html")


def archive(paths, label="モック"):
    if not paths or any(p.suffix.lower() not in IMAGES or not p.is_file() for p in paths):
        raise ValueError("Missing review images")
    if not label or any(c in label for c in '/\\:*?"<>|'):
        raise ValueError("Invalid review title")
    GALLERY.mkdir(exist_ok=True)
    stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
    folder = GALLERY / f"{stamp}_{label}"
    if folder.exists():
        folder = GALLERY / f"{stamp}_{label}_{uuid4().hex[:6]}"
    folder.mkdir()
    for src in paths:
        dst = folder / src.name
        with src.open("rb") as source, dst.open("xb") as out:
            shutil.copyfileobj(source, out)
        shutil.copystat(src, dst)
        if dst.stat().st_size != src.stat().st_size:
            raise IOError(dst)
    index()
    print(f"{len(paths)} images: {folder}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("label")
    parser.add_argument("names", nargs="*")
    args = parser.parse_args()
    build = ROOT / "build"
    archive([build / p for p in args.names] if args.names else images(build), args.label)
