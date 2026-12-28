"""Bake the TECI pilot. Use -- --teci-hands --out DIR to stage a PLT02 pair."""
import argparse
from pathlib import Path
import struct
import sys
import tempfile
import zipfile
import bpy
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
REF = ROOT/"参考"
CLOTH_SIZE = 1024


def texture(archive, material, channel, size):
    name, = [s for s in archive.namelist() if s.endswith("_"+material+"_"+channel+".png")]
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)/"panel.png"
        path.write_bytes(archive.read(name))
        image = bpy.data.images.load(str(path),check_existing=False)
        try:
            # Keep sRGB code values in BaseColor. D3D's SRGB view decodes them.
            image.colorspace_settings.name = "Non-Color"
            image.scale(size,size)
            pixels = np.empty(size*size*4,np.float32)
            image.pixels.foreach_get(pixels)
        finally:
            bpy.data.images.remove(image)
    if not np.isfinite(pixels).all():
        raise ValueError("Invalid texture "+name)
    return pixels.reshape(size,size,4)


def shading(archive, material, uv):
    # Preserve the original fallback tones, downsampled directly from source.
    level = np.ones(len(uv))
    for channel in ("BaseColor","AO"):
        pixels = texture(archive,material,channel,512)
        u,v = np.floor((uv%1)*512).astype(int).T
        values = pixels[v,u,:3].mean(1)
        level *= .38+values*1.45 if channel=="BaseColor" else .45+.55*values
    return np.clip(level,.15,1.8)


def influences(obj,vertex,hands=False):
    weights = np.zeros(44 if hands else 12)
    for group in vertex.groups:
        name = obj.vertex_groups[group.group].name.replace("Roll","")
        base = 2 if name.startswith("Left") else 7
        region = name.removeprefix("Left").removeprefix("Right")
        if region in ("Arm","ForeArm","UpLeg","Leg","Foot","ToeBase"):
            joint = base+min(4,("Arm","ForeArm","UpLeg","Leg","Foot","ToeBase").index(region))
        elif hands and region.startswith("Hand"):
            joint = 12 if base==2 else 28
            name = region[4:]
            if name not in ("","Ring"):
                joint += 3*("Index","Middle","Ring","Pinky","Thumb").index(name[:-1])+int(name[-1])
        elif region.startswith("Hand"):
            joint = base+1
        elif region in ("Pelvis","Spine","Spine1","Spine2"):
            t = np.clip((vertex.co.z-.045)/.35,0,1)
            weights[0] += group.weight*(1-t)
            weights[1] += group.weight*t
            continue
        else:
            joint = 1
        weights[joint] += group.weight
    indices = np.argsort(-weights)[:4]
    w = weights[indices]
    if w.sum()<.001:
        raise ValueError("Unweighted pilot vertex")
    # Both integer codes fit in the 24-bit significand of a float.
    radix = 64 if hands else 16
    return [indices@[1,radix,radix**2,radix**3],np.floor(255*w[:3]/w.sum())@[1,256,65536]]


def check_order(path, data, magic):
    # Repeated positions occur at split normals and at material boundaries.
    # Compare every packed corner except the fallback brightness.
    with path.open("rb") as stream:
        if stream.read(12)!=struct.pack("<8sI",magic,len(data)):
            raise ValueError("Installed pilot revision or vertex count differs")
        payload = stream.read(data.nbytes+1)
    if len(payload)!=data.nbytes:
        raise ValueError("Invalid installed pilot size")
    old = np.frombuffer(payload,dtype="<f4").reshape(data.shape)
    if not (np.array_equal(old[:,:8],data[:,:8]) and np.array_equal(np.floor(old[:,8]),data[:,8])):
        raise ValueError("Installed pilot corner order, weights or materials differ")


def prepare(cloth_only=False,teci_hands=False,out=None):
    path = (out or ROOT/"offline/addons")/"pilot.ac6mesh"
    if cloth_only:
        with path.open("rb") as current:
            teci_hands = current.read(8)==b"AC6PLT02"
    magic = b"AC6PLT02" if teci_hands else b"AC6PLT01"
    # Read the rest mesh directly. No evaluation of the asset's posing scripts or IK.
    with bpy.data.libraries.load(str(REF/"teci_pilot_b291.blend"),link=False) as (_,target):
        target.objects = ["TECI_Pilot"]
    obj = target.objects[0]
    mesh = obj.data
    if len(mesh.vertices)!=16691 or [m.name for m in mesh.materials[:3]]!=["torso","arm","pants"]:
        raise ValueError("Unexpected TECI pilot revision")
    mesh.calc_loop_triangles()
    vertices = np.array([(-v.co.x,v.co.z,-v.co.y) for v in mesh.vertices])
    normals = np.array([(-n.vector.x,n.vector.z,-n.vector.y) for n in mesh.corner_normals])
    tex = np.array([v.uv[:] for v in mesh.uv_layers.active.data])
    # The native hand extends under the sleeve. Include its sewn-on pieces
    # but exclude the upper-arm armour and retain the original UVs.
    pieces,coordinates,colors = [],[],[]
    with zipfile.ZipFile(REF/"textures.zip") as archive:
        for material,name in enumerate(("torso","arm","pants")):
            tris = [t for t in mesh.loop_triangles if t.material_index==material]
            if material==1:
                groups = np.arange(len(vertices))
                edges = np.asarray([t.vertices[:] for t in tris])
                for _ in range(40):
                    links = groups[edges]
                    if np.all(links==links[:,:1]):break
                    np.minimum.at(groups,links,links.min(1,keepdims=True))
                    groups = groups[groups]
                counts = np.bincount(groups)
                # Right upper-arm armour and the cuff plate both have 50
                # vertices. Select the glove components by region as well.
                def keep(t):
                    i=t.vertices[0]
                    n=counts[groups[i]]
                    return n in (141,131,167) or (
                        teci_hands and n in (2349,50,25) and abs(vertices[i,0])>.5)
                tris = [t for t in tris if keep(t)]
                if teci_hands and sum(counts==2349)!=2:
                    raise ValueError("Missing native TECI hand")
            ids = np.asarray([t.vertices[:] for t in tris]).ravel()
            corners = np.asarray([t.loops[:] for t in tris]).ravel()
            if len(ids)<900:raise ValueError("Missing suit panels")
            palette = {i:influences(obj,mesh.vertices[i],teci_hands) for i in np.unique(ids)}
            bones = np.asarray([palette[i] for i in ids])
            uv = tex[corners]
            if not np.isfinite(uv).all():
                raise ValueError("Invalid UVs for "+name)
            tone = np.zeros(len(ids)) if cloth_only else shading(archive,name,uv)
            pieces.append(np.column_stack([vertices[ids],normals[corners],bones,16+material+tone*.5]))
            # Blender's loop UV and pixel rows both start at the bottom.
            # Flip both for D3D. Leave seam coordinates unwrapped until sampling.
            coordinates.append(np.column_stack((uv[:,0],1-uv[:,1])))
            pixels = texture(archive,name,"BaseColor",CLOTH_SIZE)
            colors.append(np.rint(np.clip(pixels[::-1],0,1)*255).astype(np.uint8))
            print(name,len(ids)//3,"triangles")
    data = np.concatenate(pieces).astype("<f4")
    if not np.isfinite(data).all() or not 0<len(data)<=150000:
        raise ValueError("Invalid pilot mesh")
    if cloth_only:
        check_order(path,data,magic)
    else:
        path.parent.mkdir(parents=True,exist_ok=True)
        tmp = path.with_suffix(".tmp")
        tmp.write_bytes(struct.pack("<8sI",magic,len(data))+data.tobytes())
        tmp.replace(path)
        print(len(data)//3,"pilot triangles",path)
    cloth = (out or ROOT/"build")/"pilot.ac6cloth"
    cloth.parent.mkdir(parents=True,exist_ok=True)
    tmp = cloth.with_suffix(".ac6cloth.tmp")
    with tmp.open("wb") as out:
        out.write(struct.pack("<8sI",b"AC6UV001",len(data)))
        out.write(np.concatenate(coordinates).astype("<f4").tobytes())
        for color in colors:
            out.write(color.tobytes())
    tmp.replace(cloth)
    print(len(data),"pilot UVs and 3 base color maps",cloth)


if __name__=="__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cloth-only",action="store_true")
    parser.add_argument("--teci-hands",action="store_true")
    parser.add_argument("--out",type=Path)
    args=parser.parse_args(sys.argv[sys.argv.index("--")+1:] if "--" in sys.argv else [])
    if args.teci_hands and not args.out:
        parser.error("--teci-hands requires --out for staging the matching mesh and cloth together")
    prepare(**vars(args))
