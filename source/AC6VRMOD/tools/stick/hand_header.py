"""work/body.json, work/body_moves.npz -> out/stick_hand.hpp"""
import json, sys, os, io
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import body_fit, body, hand
W = hand.W; b, F = body_fit.setup(); q = json.load(open(W + "/work/body.json")); m = np.load(W + "/work/body_moves.npz"); M = body.M
R, t = b.matrices(q)[0]; A = R @ M; wrist = (R @ (body.AT + body.HELD) + t - body.AT) / 1000
vec = lambda v: "{" + ",".join((f"{x:.6f}".rstrip("0").rstrip(".") or "0").replace("-0f", "0") + ("f" if "." in f"{x:.6f}".rstrip("0").rstrip(".") else ".f") for x in v) + "}"
rows = [hand.Glove.angles(q, d) for d in body.ORDER]
o = io.StringIO(); w = o.write
w('''#pragma once
#include "stereo.hpp"
// The hand of the pilot's body (PLT02) around the stick of stick.ac6mesh. Made by tools/prepare_stick.py (body_fit),
// which fits the joints to the surface of the stick: do not edit by hand. For the right hand, in metres. The left is its
// mirror image. Turns are rotation vectors in the space of the rest mesh, each about the pivot of its joint.
namespace ac6::stickhand {
''')
w("// The wrist from the contact point, and the axes of the palm: outward, up, forward.\n")
w(f"constexpr Vec wrist{vec(wrist)};\nconstexpr Vec palm[3]={{{vec(A[:,0])},{vec(A[:,1])},{vec(A[:,2])}}};\n")
w("// Index, middle, ring, little finger, thumb: base to tip.\nconstexpr Vec turns[5][3]={\n" + ",\n".join("    {" + ",".join(vec(M.T @ np.asarray(v, float)) for v in r) + "}" for r in rows) + "};\n")
w("// What the thumb adds for the hat to the right, up and pressed, for A and for B, and the index for the trigger.\nconstexpr Vec moves[6][3]={\n" + ",\n".join("    {" + ",".join(vec(M.T @ v) for v in r) + "}" for r in m["turn"]) + "};\n")
w("// The root of the thumb gives way as well, and the thumb rises over the hat on the way to a button.\nconstexpr Vec shifts[5]={" + ",".join(vec(M.T @ v / 1000) for v in m["shift"][:5]) + "};\n")
w(f"constexpr Vec lift{vec(M.T @ m['lift'] / 1000)};\n}}\n")
open(W + "/out/stick_hand.hpp", "w", newline="\r\n").write(o.getvalue())
