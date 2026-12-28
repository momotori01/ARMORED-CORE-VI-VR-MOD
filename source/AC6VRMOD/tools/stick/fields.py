import sys, os, subprocess
import numpy as np
W = os.path.abspath(sys.argv[1]); d = np.load(W + "/work/shape.npz")
hp, ht, hk = d["hpos"], d["htri"], d["hpiece"]
G = {"trigger": {34}, "hat": {35}, "A": {32}, "B": {31}, "paddle": {28, 29}}
mov = set().union(*G.values()); G["body"] = set(np.unique(hk).tolist()) - mov
o, n, s = (300., 535., 80.), (120, 230, 155), 1.0
def run(a):
    name, set_ = a; t = hp[ht[np.isin(hk, list(set_))]].reshape(-1, 9).astype("<f4"); t.tofile(W + f"/work/f_{name}.bin")
    r = subprocess.run([W + "/bin/stick_field.exe", W + f"/work/f_{name}.bin", W + f"/work/sdf_{name}.bin", *map(str, o), *map(str, n), str(s)], capture_output=True, text=True); return name + ": " + r.stdout.strip() + r.stderr
for a in G.items(): print(run(a), flush=True)
