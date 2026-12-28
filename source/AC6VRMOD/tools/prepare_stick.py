"""The bought control stick -> stick.ac6mesh and stick_hand.hpp (docs/cockpit_stick.md).

python -I tools/prepare_stick.py --texconv texconv.exe [--zip ...] [--blender blender.exe] [--programs build/Release] [--work build/stick]
Takes about four minutes. Writes <work>/out/stick.ac6mesh (goes to offline/addons) and <work>/out/stick_hand.hpp (goes to
src). Needs NumPy, Pillow, Blender 5.2, texconv, the programs stick_bake and stick_field (CMake targets of these names) and
glove.ac6mesh and pilot.ac6mesh in offline/addons. The model may not be passed on, neither as it is nor converted.
"""
import argparse
import os
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
PARTS=ROOT/"tools/stick"


def main():
    p=argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--zip",type=Path,default=ROOT/"参考/aircraft-control-joystick.zip")
    p.add_argument("--blender",default="C:/Program Files/Blender Foundation/Blender 5.2/blender.exe")
    p.add_argument("--texconv",required=True)
    p.add_argument("--programs",type=Path,default=ROOT/"build/Release")
    p.add_argument("--work",type=Path,default=ROOT/"build/stick")
    p.add_argument("--threads",type=int,default=8)
    a=p.parse_args()
    w=a.work.resolve(); temp=w/"work"; out=w/"out"
    for d in (temp,out,w/"bin"): d.mkdir(parents=True,exist_ok=True)
    for name in ("grip.npz","weights.npz"): (temp/name).unlink(missing_ok=True) # of an earlier run
    for name in ("stick_bake.exe","stick_field.exe"): shutil.copy2(a.programs/name,w/"bin"/name)
    with zipfile.ZipFile(a.zip) as z,z.open("joystikS.fbx") as src,open(temp/"stick.fbx","wb") as dst: shutil.copyfileobj(src,dst)
    env=dict(os.environ,AC6_STICK_WORK=str(w),OPENBLAS_NUM_THREADS=str(a.threads))
    def run(*command):
        print(">",Path(command[0]).name if len(command)<2 else " ".join(Path(str(c)).name for c in command[:6]),flush=True)
        subprocess.run([str(c) for c in command],check=True,env=env,cwd=ROOT)
    def step(name,*more): run(sys.executable,"-I","-B",PARTS/name,*more)
    step("read_fbx.py",temp/"stick.fbx",temp/"cages.npz")
    run(a.blender,"-b","--factory-startup","-t",a.threads,"--python-exit-code",1,"-P",PARTS/"shape.py","--",temp/"cages.npz",temp/"shape.npz",17000)
    step("bake.py",w,2048,a.threads)
    step("paint.py",w)
    step("fields.py",w)
    step("pack.py",w,a.texconv,out/"stick.ac6mesh")       # the sticks alone: the grip is checked against them
    step("fit.py"); step("grip.py")
    step("body_fit.py"); step("hand_header.py")
    step("pack.py",w,a.texconv,out/"stick.ac6mesh")
    print("Next: tools/check_stick.py --folder",out,"(with glove.ac6mesh and pilot.ac6mesh beside it)")
    print("The hand of the body: src/stick_hand.hpp fits as long as the shape of the stick stays; take the new one only if the check passes with it")


if __name__=="__main__": main()
