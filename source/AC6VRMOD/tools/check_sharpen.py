"""Small CPU simulation of eye_sharpen.hlsl, plus an in-memory Windows PS check.

python -I tools/check_sharpen.py [build/garage-1440-motion]
Optional P6 input reads small centre patches only. No GPU or headset needed.
"""
import argparse
import ctypes as ct
from pathlib import Path
import re
import sys
import numpy as np


HLSL = (Path(__file__).resolve().parents[1] / "src/eye_sharpen.hlsl").read_text("utf8")
PARAM = {k: float(v) for k, v in re.findall(r"const float (\w+) = ([\d.]+);", HLSL)}


def compile_ps():
    if sys.platform != "win32":
        print("Skipping D3DCompile outside Windows")
        return
    src = ("Texture2D gTex : register(t0);\nSamplerState gSmp : register(s0);\n" + HLSL +
           "\nfloat4 PSMain(float2 uv:TEXCOORD0):SV_Target {"
           "return float4(sharpenEye(uv,gTex.Sample(gSmp,uv).rgb),1); }").encode("utf8")
    p = ct.c_void_p
    shader, errors = p(), p()
    compile_fn = ct.WinDLL("d3dcompiler_47.dll").D3DCompile
    compile_fn.argtypes = [ct.c_char_p, ct.c_size_t, ct.c_char_p, p, p, ct.c_char_p,
                           ct.c_char_p, ct.c_uint, ct.c_uint, ct.POINTER(p), ct.POINTER(p)]
    compile_fn.restype = ct.c_long
    hr = compile_fn(src, len(src), b"eye_sharpen.hlsl", None, None, b"PSMain", b"ps_5_0",
                    0, 0, ct.byref(shader), ct.byref(errors))

    def method(blob, index, result):
        table = ct.cast(blob, ct.POINTER(ct.POINTER(p))).contents
        return ct.WINFUNCTYPE(result, p)(table[index])(blob)

    try:
        if errors:
            print(ct.string_at(method(errors, 3, p)).decode(errors="replace"))
        if hr < 0 or not shader:
            raise RuntimeError(f"D3DCompile failed: {hr:#x}")
        print("ps_5_0 compiled in memory")
    finally:
        for blob in (errors, shader):
            if blob:
                method(blob, 2, ct.c_ulong)


def simulate(image, x, y):
    """Sample in source texel coordinates, with integer centres and edge clamp."""
    h, w = image.shape[:2]
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = (x-x0)[..., None], (y-y0)[..., None]

    def tap(dx, dy):
        a, b = np.clip(x0+dx, 0, w-1), np.clip(x0+dx+1, 0, w-1)
        c, d = np.clip(y0+dy, 0, h-1), np.clip(y0+dy+1, 0, h-1)
        return ((1-fx)*image[c,a] + fx*image[c,b])*(1-fy) + ((1-fx)*image[d,a] + fx*image[d,b])*fy

    src = tap(0,0)
    taps = [tap(-1,0), tap(1,0), tap(0,-1), tap(0,1)]
    lo, hi = np.min([src]+taps, axis=0), np.max([src]+taps, axis=0)
    span = (hi-lo).max(axis=-1, keepdims=True)
    gain = PARAM["strength"] * np.clip((span-PARAM["noiseFloor"])*20, 0, 1)
    gain *= np.clip((PARAM["edgeStop"]-span)*4, 0, 1)
    border = np.minimum(np.minimum(x+.5,w-.5-x), np.minimum(y+.5,h-.5-y))
    gain *= np.clip(border-1.5, 0, 1)[...,None]
    limit = PARAM["maxChange"]
    delta = np.clip((src-sum(taps)*.25)*gain, -limit, limit)
    out = src + np.clip(delta, PARAM["approach"]*(lo-src), PARAM["approach"]*(hi-src))
    assert np.isfinite(out).all() and (lo <= out).all() and (out <= hi).all()
    assert np.abs(out-src).max() <= min(limit, 4/255)+1e-7
    return src, out


def self_test():
    assert HLSL.count("gTex.SampleLevel(") == 4
    compile_ps()
    rng = np.random.default_rng(6)
    x = np.linspace(-.5, 31.5, 32*32+1)
    y = np.full_like(x, 3.25)
    line = np.arange(32)
    for row in (np.full(32,.3), .1+.02*line, .2+rng.random(32)*.01,
                (line>=16)*1., ((line==6) | (line>=26))*1., .45+.1*(line%2)):
        src, out = simulate(np.tile(row[None,:,None], (8,1,3)), x, y)
        np.testing.assert_allclose(out, src, atol=1e-7)

    # Mid-contrast features at 1/32 texel increments. Compare the change
    # between phases against a bilinear scan of the same feature.
    row = .5 + .09*np.sin(line*np.pi/3)
    src, out = simulate(np.tile(row[None,:,None], (8,1,3)), x, y)
    slope = lambda a: np.diff(a[80:-80,0])
    rms = lambda a: np.sqrt(np.mean(a*a))
    ratio = rms(slope(out))/rms(slope(src))
    ripple = np.abs(slope(out)-slope(src)).max()*255
    assert 1.02 < ratio < 1.15 and ripple < .6, (ratio, ripple)
    print(f"moving pattern gradient RMS {ratio:.3f}x, peak correction step {ripple:.3f}/255")

    # Subpixel scan across white glyphs with a dark outline. Preserve full
    # black/white and avoid shifting the half-coverage contour at a hard edge.
    text = np.full((16,22,3), .15)
    text[2:14,2:20] = 0
    text[4:12,4:6] = text[4:12,10:12] = text[7:9,6:10] = 1
    text[4:6,15:17] = text[7:12,15:17] = 1
    y,x = np.mgrid[0:15:.125,0:21:.125]
    src, out = simulate(text,x,y)
    assert np.array_equal(src >= .5, out >= .5)
    solid = (src == 0) | (src == 1)
    np.testing.assert_array_equal(out[solid], src[solid])

    # Non-square texture, subpixel motion, mirror symmetry and isolated chroma.
    image = rng.uniform(.3,.6,(13,21,3))
    image[:,:,2] = .4
    y, x = np.mgrid[-.5:12.51:.25, -.5:20.51:.25]
    src, out = simulate(image,x,y)
    np.testing.assert_allclose(out, simulate(image[:,::-1],20-x,y)[1], atol=1e-7)
    np.testing.assert_allclose(out, simulate(image.transpose(1,0,2),y,x)[1], atol=1e-7)
    np.testing.assert_allclose(out[:,:,2], src[:,:,2], atol=1e-7)
    assert np.abs(out-src).max() > .005


def patch(path):
    with path.open("rb") as f:
        assert f.readline().strip() == b"P6"
        w, h = map(int, f.readline().split())
        assert f.readline().strip() == b"255" and min(w,h) >= 64
        start = f.tell()
        rows = []
        for row in range(h//2-32,h//2+32):
            f.seek(start+3*(row*w+w//2-32))
            rows.append(np.frombuffer(f.read(3*64),np.uint8).reshape(64,3))
    y,x = np.mgrid[1:62:.44, 1:62:.44]
    src, out = simulate(np.array(rows)/255., x, y)
    delta = np.abs(out-src)*255
    def gradient(rgb):
        luma = rgb @ np.array([.2126,.7152,.0722])
        return np.mean(np.hypot(*np.gradient(luma)))
    before = gradient(src)
    ratio = gradient(out)/before if before > 1e-8 else 1.
    print(f"{path.name} centre 64x64 RGB change mean={delta.mean():.3f}, "
          f"max={delta.max():.3f}/255, mean luma gradient {ratio:.3f}x")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", nargs="?", type=Path)
    args = parser.parse_args()
    self_test()
    if args.directory:
        for eye in "LR":
            patch(args.directory / f"pair-90-{eye}.ppm")
