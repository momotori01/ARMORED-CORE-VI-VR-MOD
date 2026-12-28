"""Compare the offline C++ trainer commands with the Python route on the same saved RGB crops."""
from pathlib import Path
import subprocess
import sys
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import auto_ac_test as route
import ac_test_arrival as arrival


def main():
    folder = ROOT / 'offline/addons'
    menus = route.trainer_reference(folder / 'ac-test-20261221-204500-58728')
    hud = folder / 'ac-test-20261221-213035-23084'
    # Keep faded frame 80 for rejection tests only.
    frames = (17, 18, 71, 98, 73, 75, 76, 77, 78, 79, 79, 107)
    steps = route.TRAINER[:-1]
    if len(steps) != len(frames) or route.TRAINER[-1][0] != 'TRAINER_DONE':
        raise ValueError('Unexpected trainer protocol')
    expected = []
    for number, (verb, _, boxes) in zip(frames, steps):
        if number < 20:
            image = route.read_image(hud / f'inspect-{number:03}.ppm')
        elif number in (98, 107):
            with Image.open(folder / f'ac-test-20261221-202313-53528/manual-{number:04}.ppm') as src:
                image = np.asarray(src).repeat(3, axis=0).repeat(3, axis=1)
            if route.trainer_label(image, menus, arrival) != 'pause_enemy' or not route.readable(route.crop(image, boxes[0])):
                raise ValueError(f'Unverified pause menu in frame {number}')
        else:
            image = menus[number].repeat(3, axis=0).repeat(3, axis=1)
        expected.append(verb + ' ' + route.signature(image, boxes))

    exe = ROOT / 'build/Release/trainer_route_test.exe'
    output = subprocess.check_output([exe], cwd=ROOT, text=True, timeout=30)
    actual = [line for line in output.splitlines() if line.startswith('TRAINER_')]
    if actual != expected:
        raise ValueError(f'Trainer command mismatch: {actual!r} vs {expected!r}')
    print('PASS 12 trainer commands, crop coordinates and RGB signatures agree with the C++ reader')


if __name__ == '__main__':
    main()
