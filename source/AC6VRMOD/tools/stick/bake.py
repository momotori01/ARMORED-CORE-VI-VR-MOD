"""shape.npz -> bake.npz: rays from the coarse to the smooth shape."""
import sys, subprocess
import numpy as np
import os
W = os.path.abspath(sys.argv[1]); SIDE = int(sys.argv[2]); THREADS = sys.argv[3]
d = np.load(W + "/work/shape.npz")
lt, ht = d["tri"], d["htri"]
low = np.zeros(len(lt), dtype=[("p", "<f4", 9), ("n", "<f4", 9), ("uv", "<f4", 6), ("k", "<i4")])
low["p"] = d["pos"][lt].reshape(-1, 9); low["n"] = d["nor"].reshape(-1, 9)
uv = d["uv"].copy(); uv[..., 1] = 1 - uv[..., 1]; low["uv"] = uv.reshape(-1, 6); low["k"] = d["piece"]
high = np.zeros(len(ht), dtype=[("p", "<f4", 9), ("n", "<f4", 9), ("k", "<i4")])
high["p"] = d["hpos"][ht].reshape(-1, 9); high["n"] = d["hnor"].reshape(-1, 9); high["k"] = d["hpiece"]
with open(W + "/work/bake_in.bin", "wb") as f:
    np.array([len(low), len(high)], "<u4").tofile(f); low.tofile(f); high.tofile(f)
subprocess.run([W + "/bin/stick_bake.exe", W + "/work/bake_in.bin", W + "/work/bake_out.bin", str(SIDE), THREADS], check=True)
r = np.fromfile(W + "/work/bake_out.bin", "<f4")
nor = r[:len(lt) * 9].reshape(-1, 3, 3); t = r[len(lt) * 9:].reshape(SIDE, SIDE, 9)
np.savez(W + "/work/bake.npz", nor=nor, uv=uv, tex=t)
print("open", np.percentile(t[t[..., 8] > 0][:, 5], [5, 50, 95]).round(3), "crevice", np.percentile(t[t[..., 8] > 0][:, 6], [5, 50, 95, 99]).round(3), "edge", np.percentile(t[t[..., 8] > 0][:, 7], [5, 50, 95, 99]).round(3), "slope", np.abs(t[..., 3:5]).mean())
