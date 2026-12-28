"""Contact sheets from the local WARP output. No scene generation or overlays."""
from pathlib import Path
import sys
from PIL import Image

BUILD = Path(__file__).resolve().parents[1] / "build"
outputs = []


def sheet(name, frames, columns, width, height, crop=None):
    rows = (len(frames) + columns - 1) // columns
    out = Image.new("RGB", (columns * width, rows * height))
    for i, frame in enumerate(frames):
        with Image.open(BUILD / ("replay-" + frame + ".ppm")) as image:
            if crop:
                if crop[2] > image.width or crop[3] > image.height:
                    raise ValueError("Unexpected render size")
                image = image.crop(crop)
            tile = image.resize((width, height), Image.Resampling.LANCZOS)
            out.paste(tile, ((i % columns) * width, (i // columns) * height))
    out.save(BUILD / (name + ".png"))
    outputs.append(BUILD / (name + ".png"))


if __name__ == "__main__":
    sheet("core-cover-study", ["layout/crown", "layout/neck", "layout/shoulder"], 3, 430, 430)
    sheet("monitor-folds", [f"flight/flight-{k}-L" for k in (8, 9, 10)], 3, 420, 420)
    sheet("monitor-arch", ["flight/panorama-3","flight/panorama-8"],2,615,460,(0,104,1440,1181))
    sheet("purge-deck", ["layout/purge", "layout/base"], 2, 515, 702, (342, 42, 1681, 1867))
    sheet("purge-seated", ["flight/flight-14-L", "flight/flight-15-L"], 2, 490, 490)
    sheet("purge-press", [f"flight/flight-{k}-L" for k in range(16, 20)], 2, 440, 440)
    sheet("purge-thumb", [f"flight/flight-{k}-L" for k in range(20, 24)], 2, 440, 440)
    sheet("purge-contact", [f"flight/flight-{k}-pad" for k in range(16, 24)], 4, 288, 288)
    sheet("emergency-lights", [f"flight/flight-{k}-L" for k in (11, 12, 13)], 3, 444, 444)
    sheet("hand-contact", [f"still/control-00-{angle}" for angle in "ABCDEF"], 3, 340, 340)
    sheet("combat-panel-detail", ["flight/flight-0-L"], 1, 694, 345, (397, 534, 1091, 879))
    sheet("combat-both", ["flight/flight-0-" + eye for eye in "LR"], 2, 684, 307, (378, 544, 1062, 851))
    sheet("flight-views", [f"flight/flight-{k}-L" for k in (0, 1, 2, 3, 4, 7)], 3, 396, 396)
    sheet("power-states", ["ignition/" + k + "-L" for k in ("000-dark", "239-ready", "978-online")],
          3, 368, 197, (168, 542, 904, 936))
    sheet("grip-and-switches", ["pilot/down-L", "pilot/forward-L", "pilot/rise-L",
          "ignition/018-switch1-L", "ignition/228-switch8-L", "ignition/258-ignite-L"], 3, 388, 388)
    sys.path.insert(0,str(Path(__file__).resolve().parent))
    from archive_reviews import archive
    archive(outputs)
