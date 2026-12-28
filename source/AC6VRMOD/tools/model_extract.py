"""Inspect a separate stock BD model locally. Never load archives or screenshots."""
import argparse
from datetime import datetime
import json
from pathlib import Path
import re
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from fit_cores import ASSEMBLY, SIGN
from read_core import read_core
from review_cores import shade, section
from review_stock_garage import catalog
from verify_registration import fit
from model_extract_fit import compare, samples

OUTPUT = ROOT / "build/model-extract"
JOINTS = ("BD_Root", "Spine1", "Neck", "Head", "L_ArmJoint", "R_ArmJoint")
COLORS = ("#aebbd2", "#fcfeff", "#e4cf78", "#ffa450", "#5fe7cb", "#ea91c8")


def binder_model(data, model):
    """Require a unique uncompressed kind 200 entry with a canonical leaf name."""
    count, = struct.unpack_from("<I", data, 12)
    table_end = 64 + 36 * count
    if not 1 <= count <= 64 or table_end > len(data) or struct.unpack_from("<Q", data, 32)[0] != 36:
        raise ValueError("unsupported BND4 table")
    entries = [struct.unpack_from("<QQIII", data, 72 + 36*i) for i in range(count)]
    parts = [entry for entry in entries if entry[3] == 200]
    if len(parts) != 1:
        raise ValueError("expected one model entry")
    packed, size, start, _, name = parts[0]
    if packed != size or start + size > len(data) or not table_end <= name < start or name % 2:
        raise ValueError("invalid BND4 model")
    end = next((i for i in range(name, min(name+1024, start-1), 2) if data[i:i+2] == b"\0\0"), None)
    if end is None:
        raise ValueError("unterminated model name")
    leaf = data[name:end].decode("utf-16-le").replace("\\", "/").split("/")[-1]
    if leaf.lower() != f"bd_m_{model:04d}.flver":
        raise ValueError("binder model name mismatch")
    return data[start:start+size]


def verify_layout(data, model):
    """Repeat rig_anchor.hpp's three-field geometry check on complete FLVER data."""
    if len(data) < 128 or data[:12] != b"FLVER\0L\0\x1b\0\x02\0":
        raise ValueError("expected AC6 FLVER 0x2001b")
    header, size, dummies, materials, nodes, meshes, buffers = struct.unpack_from("<7I", data, 12)
    faces, = struct.unpack_from("<I", data, 80)
    bones = 128 + 64*dummies + 32*materials
    first = bones + 128*nodes + 48*meshes
    vb = first + 32*faces
    if not (header+size <= len(data) and 6 <= nodes <= 8192 and 2 <= meshes == buffers <= 2048
            and 1 <= faces <= 65536 and vb+32*buffers <= header):
        raise ValueError("incomplete FLVER")
    count, offset = struct.unpack_from("<II", data, first+8)
    stride, n, start, second = struct.unpack_from("<II12xI8xI", data, vb+8)
    offsets = np.ndarray((faces,), "<u4", buffer=data, offset=first+12, strides=(32,))
    following = offsets[(offsets > start) & (offsets < size)]
    if offset or stride != 44 or second != 36 or not len(following) or count*2 > start:
        raise ValueError("unsupported vertex layout")
    stop = int(following.min())
    if not 0 <= stop-start-n*44 < 16 or catalog().get((start, stop, count)) != model:
        raise ValueError("geometry does not match the stock layout")


def load_part(path):
    match = re.fullmatch(r"bd_m_(\d{4})\.(flver|partsbnd|bnd4)", path.name, re.I)
    if not match or int(match[1]) not in ASSEMBLY:
        raise ValueError("expected a selectable stock bd_m_NNNN.flver or .partsbnd")
    model = int(match[1])
    if path.stat().st_size > 128 << 20:
        raise ValueError("model exceeds 128 MiB")
    data = path.read_bytes()
    if match[2].lower() != "flver":
        if not data.startswith(b"BND4"):
            raise ValueError("expected uncompressed BND4")
        data = binder_model(data, model)
    verify_layout(data, model)
    part = read_core(path)
    bones = part["bones"]
    if any(name not in bones or any(key.startswith(name+"@") for key in bones) for name in JOINTS):
        raise ValueError("missing or duplicate joint")
    joints = np.array([bones[name]["position"] for name in JOINTS]) * SIGN
    triangles = (part["vertices"] * SIGN)[part["faces"]]
    return model, triangles, joints


def dot(a, b):
    return np.einsum("ij,ij->i", a, b)


def closest(triangles, point):
    """Closest point on a triangle soup, including face interiors and collapsed edges."""
    best = np.inf
    hit = None
    for i in range(0, len(triangles), 32768):
        a, b, c = triangles[i:i+32768].transpose(1, 0, 2)
        ab, ac = b-a, c-a
        normal = np.cross(ab, ac)
        area2 = dot(normal, normal)
        ap = point-a
        u = dot(np.cross(ap, ac), normal)
        v = dot(np.cross(ab, ap), normal)
        ok = (area2 > 0) & (u >= 0) & (v >= 0) & (u+v <= area2)
        projected = point - normal[ok] * (dot(normal[ok], ap[ok])/area2[ok])[:, None]
        candidates = [projected]
        for p, q in ((a, b), (b, c), (c, a)):
            d = q-p
            length2 = dot(d, d)
            t = np.divide(dot(point-p, d), length2, out=np.zeros_like(length2), where=length2 > 0)
            candidates.append(p + np.clip(t, 0, 1)[:, None]*d)
        xyz = np.concatenate(candidates)
        delta = xyz-point
        dist2 = dot(delta, delta)
        j = dist2.argmin()
        if dist2[j] < best:
            best, hit = dist2[j], xyz[j]
    return hit, float(np.sqrt(best))


def load_points(path):
    if path.stat().st_size > 112+65535*12:
        raise ValueError("oversized ACP1")
    data = path.read_bytes()
    tag, model, dst, sample, frame, vb, stop, indices, vertices, count = struct.unpack_from("<4s9I", data)
    if (tag != b"ACP1" or model not in ASSEMBLY or path.name.lower() != f"core-points-{model}.bin"
            or not (dst and sample and frame) or catalog().get((vb, stop, indices)) != model
            or not 0 <= stop-vb-vertices*44 < 16 or not 32 <= count <= min(vertices, indices, 65535)
            or len(data) != 112+count*12):
        raise ValueError("invalid ACP1 metadata or length")
    coords = np.frombuffer(data, "<f4", offset=40).reshape(-1, 3).astype(float)
    joints, xyz = coords[:6], coords[6:]
    if not np.isfinite(coords).all() or not np.array_equal(np.unique(xyz, axis=0), xyz):
        raise ValueError("expected sorted unique finite ACP1 points")
    info = dict(dst=dst, sample=sample, frame=frame, vb=vb, next=stop,
                indices=indices, vertices=vertices, pointCount=count)
    return model, xyz, joints, info


def inspect(model, geometry, joints, source):
    mesh = geometry.ndim == 3
    if (model not in ASSEMBLY or joints.shape != (6, 3)
            or geometry.shape[1:] != ((3, 3) if mesh else (3,)) or not len(geometry)
            or not np.isfinite(geometry).all() or not np.isfinite(joints).all()
            or np.abs(geometry).max() > 100):
        raise ValueError("invalid geometry or bind points")
    eye, spine, _, _, left, right = fit(joints, model)
    xyz = geometry.reshape(-1, 3)
    extent = np.ptp(xyz, axis=0)
    if extent.min() <= 0 or (mesh and not np.any(np.cross(geometry[:, 1]-geometry[:, 0],
                                                         geometry[:, 2]-geometry[:, 0]))):
        raise ValueError("degenerate geometry")
    result = dict(id=model, name=ASSEMBLY[model], source=source, axes="right up forward",
                  units="model units", triangles=len(geometry) if mesh else None, tracking=False,
                  min=xyz.min(0).tolist(), max=xyz.max(0).tolist(), size=extent.tolist(),
                  eye=eye.tolist(), arm_span=float(np.linalg.norm(left-right)), joints={})
    for name, point in zip(JOINTS, joints):
        entry = dict(bind=point.tolist(), from_spine=(point-spine).tolist(),
                     from_eye=(point-eye).tolist())
        if mesh:
            hit, entry["distance"] = closest(geometry, point)
            entry["nearest_surface"] = hit.tolist()
        else:
            distances = np.linalg.norm(xyz-point, axis=1)
            entry["nearest_sample"] = xyz[distances.argmin()].tolist()
            entry["sample_distance"] = float(distances.min())
        result["joints"][name] = entry
    return result


def render(report, triangles, joints):
    image = Image.new("RGB", (1600, 970), "#0a151e")
    draw = ImageDraw.Draw(image)

    def text(x, y, s, color="#d3e4ec", size=19):
        draw.text((x, y), s, color, font=ImageFont.truetype("consola.ttf", size))

    text(30, 20, f"{report['id']}  {report['name']}  /  {report['source']}", size=29)
    text(30, 68, "BIND SPACE    +X RIGHT    +Y UP    +Z FORWARD    /    MODEL UNITS", "#9eb4c6")
    text(1100, 68, "W %.3f    H %.3f    D %.3f" % tuple(report["size"]))
    bounds = np.vstack((report["min"], report["max"], joints))
    centre = (bounds.max(0)+bounds.min(0))/2
    scale = 420 / np.ptp(bounds, axis=0).max()
    hits = np.array([report["joints"][key]["nearest_surface"] for key in JOINTS])
    for i, (title, x, y, depth, sign, cut) in enumerate((
            ("REAR    /    Z = LEFT ARM", 0, 1, 2, -1, 4),
            ("SIDE    /    X = NECK", 2, 1, 0, -1, 2),
            ("TOP     /    Y = LEFT ARM", 0, 2, 1, 1, 4))):
        x0 = 20+525*i
        draw.rectangle((x0, 115, x0+510, 630), "#102535")
        text(x0+20, 130, title)

        def project(p):
            return [x0+255, 395] + (p[..., [x, y]]-centre[[x, y]])*[scale, -scale]

        shade(image, triangles, "#52728b", project, lambda p: sign*p[..., depth])
        for line in project(section(triangles-joints[cut], depth)+joints[cut]):
            draw.line(line.ravel().tolist(), "#bedbea")
        for p, q, color in zip(project(joints), project(hits), COLORS):
            draw.line([*p, *q], color, 2)
            draw.rectangle([*(q-2), *(q+2)], color)
            draw.ellipse([*(p-5), *(p+5)], "#08131a", color, 2)
    text(32, 662, "JOINT                  X           Y           Z       TO SURFACE", "#9eb4c6")
    for row, (name, color) in enumerate(zip(JOINTS, COLORS)):
        rec = report["joints"][name]
        text(32, 699+row*40, f"{name:<14}" + "".join(f"{v:12.5f}" for v in rec["bind"])
             + f"{rec['distance']:15.5f}", color)
    text(905, 665, "CIRCLE   Joint in bind pose")
    text(905, 708, "SQUARE   Nearest point on the sampled mesh")
    text(905, 751, "LINE     Plane cut through the specified joint")
    text(905, 818, f"{report['triangles']:,} triangles   /   arm span {report['arm_span']:.4f}")
    text(905, 876, "Unsigned distances include internal faces.", "#9eb4c6")
    text(905, 910, "No socket, collision or live pose inferred.", "#9eb4c6")
    return image


def export(model, geometry, joints, source, capture=None):
    report = inspect(model, geometry, joints, source)
    if capture is not None:
        report["capture"] = capture
    image = render(report, geometry, joints) if geometry.ndim == 3 else None
    cabin = None
    if (ROOT / "offline/addons/cockpit.ac6mesh").is_file():
        cabin = compare(report, np.unique(geometry.reshape(-1, 3), axis=0), joints, samples())
    else:
        print("CAB03 unavailable, skipping seat comparison", file=sys.stderr)
    out = OUTPUT / f"{datetime.now():%Y%m%d-%H%M%S-%f}-{model}"
    out.mkdir(parents=True)
    if image is not None:
        image.save(out / "inspection.png")
    if cabin is not None:
        cabin.save(out / "seat-sections.png")
    (out / "inspection.json").write_text(json.dumps(report, indent=2, allow_nan=False)+"\n",
                                         encoding="utf-8")
    row = str(model) + " " + " ".join(f"{v:.9g}" for v in joints.flat)
    (out / "core-joints.txt").write_text(row+"\n", encoding="ascii")
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("part", type=Path)
    args = parser.parse_args()
    try:
        if args.part.suffix.lower() == ".bin":
            model, points, joints, capture = load_points(args.part)
            print(export(model, points, joints, "ACP1 FIRST DRAW", capture))
        else:
            print(export(*load_part(args.part), "FLVER LOD0"))
    except (ValueError, OSError, struct.error, IndexError, KeyError, RecursionError, OverflowError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
