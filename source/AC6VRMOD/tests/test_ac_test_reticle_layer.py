"""Synthetic sparse-layer tests. Optionally pass a real AC TEST session."""
from contextlib import contextmanager
import io
from pathlib import Path
import re
import runpy
import struct
import sys
import unittest
from unittest.mock import patch
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
T = runpy.run_path(str(ROOT/"tools/ac_test_reticle_layer.py"))
RET = T["RET"]
SOURCE = ROOT/"offline/addons/ac-test-20261222-025830-51644"
RECORD = None
W, H = 1920, 1080
FIRST, SECOND = 0x00000080, 0xb00000b0


def fake_pixels():
    """Hand-authored synthetic geometry, with no imported texture or HUD pixels."""
    outer, inner, ticks = set(), set(), set()
    for sign in (-1, 1):
        for y in range(-38,39):
            outer.add((548+y)*W+960+sign*(60-abs(y)//3))
        for other in (-1, 1):
            for n in range(20):
                inner.add((548+other*(27-n))*W+960+sign*(8+n))
        for n in range(21,32):
            for offset in (-1,0):
                ticks.add((548+offset)*W+960+sign*n)
                ticks.add((548+sign*n)*W+960+offset)
    inner.update(y*W+x for x in (959,960) for y in (547,548,549))
    return outer, inner, ticks


def reference(points):
    raw = bytearray(W*H)
    for i in points:
        raw[i] = 1
    h=14695981039346656037
    for value in raw:
        h=((h ^ value)*1099511628211) & ((1<<64)-1)
    xs=[i%W for i in points]
    return dict(mask=f"{h:016x}",box=(min(xs),min(points)//W,max(xs)+1,max(points)//W+1),
                changed=len(points))


def synthetic():
    outer, inner, ticks = fake_pixels()
    all_pixels = outer | inner | ticks
    ordered = [(i,FIRST if i in outer else SECOND) for i in sorted(all_pixels)]
    first, second, additive = len(outer|inner), len(ticks), len(outer)
    core, qpc = 9950, 146991408106
    header = struct.pack("<8sIIIqIII", b"AC6LYR01",core,W,H,qpc,first,second,additive)
    data = header + b"".join(struct.pack("<II", *p) for p in ordered)
    hud = bytearray(struct.pack("<8s7Iqq13f", b"AC6DSP01",W,H,28,core,61,1,1,qpc,10000000,
                                -1,0,0,0,1,0,0,0,-1,0,0,0,0.79))
    hud.extend(bytes(4*W*H))
    hud.extend(b"\xff"*(4*W*H))
    # A separate HUD element must have no effect on the review figure.
    struct.pack_into("<I", hud, 104, 0xff56ab23)
    for index,rgba in ordered:
        struct.pack_into("<I", hud, 104+index*4, rgba)
    masks={n:reference(g) for n,g in (("94",outer),("95",inner),("9495",outer|inner),("96",ticks))}
    records={}
    group=f"AC TEST HUD group core={core} present=61 list=16 width=1920 height=1080"
    for n,alpha in (("9495",len(inner)),("96",second)):
        count=masks[n]["changed"]
        records[n]=dict(masks[n],rgb=count,alpha=alpha,support_match=True)
        box=",".join(map(str,masks[n]["box"]))
        group += f" mask{n}={masks[n]['mask']} changed{n}={count} rgb{n}={count} alpha{n}={alpha} box{n}={box}"
    log=(f"AC TEST reticle layer core={core} qpc={qpc} width={W} height={H} "
         f"first={first} second={second} additive={additive} removed=0")
    report=dict(kind="group",verified=True,core=core,qpc=qpc,predicted=masks,measured=records,
                command_list=16,follow_up=9959)
    return data, hud, log, report, group


@contextmanager
def files(folder, mapping):
    original=Path.open
    def override(path,*args,**kwargs):
        if path.parent == folder and path.name in mapping:
            value=mapping[path.name]
            return io.StringIO(value) if isinstance(value,str) else io.BytesIO(value)
        return original(path,*args,**kwargs)
    with patch.object(Path,"open",override):
        yield


class ReticleLayer(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data,cls.hud,cls.log,cls.report,cls.group=synthetic()
        cls.layer=T["decode"](cls.data)

    def test_decode_and_full_frame_masks(self):
        self.assertEqual(T["HEADER"].size, 40)
        T["check_log"](self.log,self.layer)
        comparison=T["check_final"](self.layer,self.hud)
        total=len(self.layer.pixels)
        self.assertEqual(comparison,dict(black_matches=total,white_unchanged=total,
                                         white_vs_over=total-self.layer.additive))
        result=T["verify"](self.layer,self.report)
        self.assertTrue(result["verified"])
        self.assertFalse(result["removed_from_hud"])
        self.assertEqual(result["total"]["changed"], self.layer.first+self.layer.second)
        self.assertEqual(result["groups"], self.report["predicted"])

    def test_bad_data(self):
        cases=[self.data[:39],self.data[:-1],self.data+b"\0",self.data[:48]+self.data[40:48]+self.data[56:],
               self.data[:40]+self.data[48:56]+self.data[40:48]+self.data[56:]]
        for offset,kind,value in ((0,"8s",b"AC6LYR00"), (8,"I",0), (12,"I",1600), (16,"I",720),
                                  (20,"q",-1), (28,"I",0), (32,"I",16385), (36,"I",1),
                                  (40,"I",W*H), (44,"I",0)):
            d=bytearray(self.data)
            struct.pack_into("<"+kind,d,offset,value)
            cases.append(d)
        for i,data in enumerate(cases):
            with self.subTest(i=i),self.assertRaises(ValueError):
                T["decode"](data)

    def test_stamp_and_publication(self):
        for text in ("", self.log+"\n"+self.log, self.log.replace("core=9950","core=9951"),
                     self.log.replace("removed=0","removed=1"),self.log+"\nAC TEST layer file incomplete",
                     self.log+"\nAC TEST reticle layer rejected core=9950"):
            with self.assertRaises(ValueError):
                T["check_log"](text,self.layer)
        for changes in (dict(core=9951),dict(qpc=1),dict(verified=False),dict(kind="pair")):
            with self.assertRaises(ValueError):
                T["verify"](self.layer,dict(self.report,**changes))

    def test_both_backgrounds_and_misassigned_draws(self):
        for position in (8, 20, 36, 104+4*self.layer.pixels[0][0], 104+4*(W*H+self.layer.pixels[-1][0])):
            corrupt=bytearray(self.hud)
            corrupt[position]^=1
            with self.assertRaises(ValueError):
                T["check_final"](self.layer,corrupt)
        for n,edit in (("96",dict(mask="0"*16)),("9495",dict(alpha=0)),("96",dict(rgb=0))):
            records=dict(self.report["measured"])
            records[n]=dict(records[n],**edit)
            with self.assertRaises(ValueError):
                T["verify"](self.layer,dict(self.report,measured=records))
        swapped=self.layer._replace(first=self.layer.second,second=self.layer.first)
        with self.assertRaises(ValueError):
            T["verify"](swapped,self.report)

    def test_render_only_layer(self):
        self.assertEqual(T["composite"](FIRST,0),(128,0,0))
        self.assertEqual(T["composite"](FIRST,255),(255,255,255))
        self.assertEqual(T["composite"](SECOND,255),(255,79,79))
        scene=T["diagram"](self.layer)
        svg=T["svg"](*scene)
        self.assertNotIn("#23ab56",svg)
        self.assertNotIn("<image",svg)
        self.assertIn("#800000",svg)
        self.assertIn("#ff4f4f",svg)
        self.assertIn("白背景での予測",svg)
        self.assertIn("ONE / INV_SRC_ALPHA",svg)
        ET.fromstring(svg)
        preview=T["preview"](*scene)
        if preview is not None:
            self.assertEqual(preview.size,scene[:2])

    def test_archive_is_new_and_fails_closed(self):
        # No copies on disk. Simulate an occupied directory, then a bad input.
        with patch.dict(T["archive"].__globals__,inspect_session=lambda _: (self.layer,{})):
            with patch.object(Path,"mkdir",side_effect=FileExistsError) as create:
                with self.assertRaises(FileExistsError):
                    T["archive"](SOURCE)
                self.assertFalse(create.call_args.kwargs["exist_ok"])
        with files(SOURCE,{"reticle.ac6layer": self.data[:-1]}),patch.object(Path,"mkdir") as create:
            with self.assertRaises(ValueError):
                T["archive"](SOURCE)
            create.assert_not_called()

    @unittest.skipUnless((SOURCE/"AC6VR.log").exists(),"no local PID51644 trace")
    def test_real_group_trace_with_synthetic_layer(self):
        # Use only existing metadata and the camera; supply generated colors for
        # BOTH planes, the group line and the layer. This is not a measured layer.
        log=(SOURCE/"AC6VR.log").read_text(encoding="utf-8",errors="replace")
        log,n=re.subn(r"AC TEST HUD group [^\r\n]+",self.group+"\n"+self.log,log)
        self.assertEqual(n,1)
        header=(SOURCE/"display.ac6hud").open("rb")
        with header:
            hud=header.read(104)+self.hud[104:]
        with files(SOURCE,{"reticle.ac6layer":self.data, "AC6VR.log":log, "display.ac6hud":hud}):
            self.assertTrue(T["analyze"](SOURCE)["verified"])

    def test_measured_layer_if_provided(self):
        if RECORD is None:
            self.skipTest("pass a completed AC6LYR01 session for measured verification")
        self.assertTrue(T["analyze"](RECORD)["verified"])


if __name__ == "__main__":
    if len(sys.argv)>1 and not sys.argv[1].startswith("-"):
        RECORD=Path(sys.argv.pop(1))
    unittest.main(verbosity=2)
