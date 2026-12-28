"""Score colour outliers next to a garage cable. No emitter classification."""
import argparse
import csv
import json
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from garage_discharge_review import audit, draw, need, snapshot


def score(region, median):
    # Only rank candidate frames for human inspection. This does not count
    # particles. Geometry, reflections and lighting may produce false positives.
    red, _, blue = region.astype(np.float32).transpose(2, 0, 1)
    delta = region-median
    changed = (blue > 120) & (blue > red) & (delta[:, :, 2] > 50) & (delta[:, :, 1] > 25)
    return int(changed[430-348:501-348, 1040-765:1081-765].sum())


def measure(folder):
    summary = json.loads(draw.g.regular(folder/"auto-ac-test-summary.json", 1 << 20).read_text(encoding="utf-8-sig"))
    need(summary["session"] == folder.name and folder.name.endswith("-"+str(summary["pid"])) and
         summary["launcher_exited"] is True and "AC6VR.log" in summary["logs"], "unclosed launcher")
    log = draw.g.regular(folder/"AC6VR.log", 32 << 20).read_text(encoding="utf-8", errors="replace")
    evidence = {}
    if "Garage discharge interval " in log:
        evidence = {i["frame"]: i["intervals"][-1] for i in audit(folder)["images"]}
    for image in (2, 4):
        t = draw.menu.stock.ticket(folder, image, True)
        need(t.stage == "OPERATION", "wrong stage")
        meta, _, _ = draw.read(folder/f"garage-motion-{t.frame}.tsv", image, t.frame, log, True)
        need(meta[0] == t.frame and 0 <= t.tick - meta[1]*1000/meta[2] < 500, "ticket drift")
        header = draw.menu.stock.HEADER
        path = draw.g.regular(folder/f"{t.stem}.ppm", len(header)+1920*1080*3)
        raw = path.read_bytes()
        need(raw.startswith(header) and len(raw) == len(header)+1920*1080*3, "unrecognized capture")
        rgb = np.frombuffer(raw, np.uint8, offset=len(header)).reshape(1080, 1920, 3)
        row = evidence.get(t.frame)
        need(not evidence or (row and row["qpc"] == meta[1]), "mixed evidence")
        yield dict(session=folder.name, image=image, frame=t.frame, qpc=meta[1],
                   final_interval=row), rgb[348:506, 765:1184].copy()


def compare(folders):
    need(len(folders) >= 3 and len(set(p.resolve() for p in folders)) == len(folders), "three distinct sessions")
    def stamps():
        return [(snapshot(p), [(f.st_size, f.st_mtime_ns, f.st_ino) for f in
                 ((p/f"inspect-{n:03}.ppm").stat() for n in (2, 4))]) for p in folders]
    before = stamps()
    frames, regions = zip(*(row for folder in folders for row in measure(folder)))
    need(len({f["qpc"] for f in frames}) == len(frames), "reused timestamp")
    median = np.median(np.stack(regions), axis=0)
    for entry, rgb in zip(frames, regions):
        corr = np.corrcoef(rgb.mean(2).ravel(), median.mean(2).ravel())[0, 1]
        need(corr > .90, "different garage view")
        entry.update(region_correlation=round(float(corr), 5), blue_pixels=score(rgb, median))
    need(stamps() == before, "recording changed")
    return dict(sessions=len(folders), frames=frames, candidate_only=True,
                cable_confirmed=False, provider_usable=False, live=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", nargs="+", type=Path)
    try:
        print(json.dumps(compare(parser.parse_args().folders), indent=2))
    except (OSError, ValueError, KeyError, TypeError, IndexError, csv.Error) as exc:
        print(json.dumps(dict(error=str(exc), provider_usable=False, live=False)))
        sys.exit(2)
