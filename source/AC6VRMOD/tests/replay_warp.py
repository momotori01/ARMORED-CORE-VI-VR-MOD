"""Run one offline WARP replay with new fixture and image paths on every CTest invocation."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

TOOLS = Path(__file__).resolve().parents[1] / "tools"


def tool(name, *args):
    subprocess.run([sys.executable, "-I", "-B", TOOLS / name, *args], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("case", choices=("seat_mock", "reticle_warp"))
    parser.add_argument("exe", type=Path)
    parser.add_argument("capture", type=Path)
    parser.add_argument("cockpit", type=Path)
    args = parser.parse_args()
    # Stay in the binary directory. Exclusive-create fixtures must never be reused.
    with tempfile.TemporaryDirectory(prefix=args.case + "-", dir=".") as scratch:
        run(args, Path(scratch))


def run(args, work):
    images = work / "images"
    if args.case == "seat_mock":
        fixture = work / "seat.txt"
        tool("seat_mock_fixture.py", args.capture, fixture)
        result = subprocess.run([args.exe, images, fixture, args.cockpit],
                                stdout=subprocess.PIPE, check=True)
        log = work / "targets.log"
        log.write_bytes(result.stdout)
        print(result.stdout.decode("ascii"), end="", flush=True)
        tool("seat_mock_compare.py", images, log)
    else:
        fixture = work / "reticle.bin"
        dual = work / "dual.bin"
        tool("verify_reticle_fixture.py", args.capture, fixture, dual)
        subprocess.run([args.exe, fixture, images, dual], check=True)


if __name__ == "__main__":
    main()
