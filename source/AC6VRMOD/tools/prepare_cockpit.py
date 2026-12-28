"""Use Blender's tessellator and DirectXTex. No Blender scene or user preferences required."""
import bpy
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zipfile

ROOT=Path(__file__).resolve().parents[1]
SOURCES=(
    "Textures/Cockpit/Clean/VA_Scifi_Cockpit7_Body_Clean_Albedo.png",
    "Textures/Cockpit/VA_Scifi_Cockpit7_Body_Emission.png",
    "Textures/Screen/VA_Scifi_Cockpit7_Displays_Albedo.png",
)
GROUPS=("CockpitBody","ThrottleControl","Cockpit_Seat","Joystick","CanopyFrame",
        "CentralConsole","MainDisplay","SecondaryScreen")


def mesh(z):
    positions,normals,uvs=[],[],[]
    result=bytearray()
    faces, corners=[],[]
    sizes=dict.fromkeys(GROUPS,0)
    for line in z.read("VA_Scifi_Cockpit_7.obj").decode("ascii").splitlines():
        items=line.split()
        if not items:continue
        key=items[0]
        if key=="v":
            x,y,zp=map(float,items[1:4])
            positions.append((-x*.01,y*.01,zp*.01))
        elif key=="vn":
            x,y,zp=map(float,items[1:4])
            normals.append((-x,y,zp))
        elif key=="vt":
            u,v=map(float,items[1:3])
            uvs.append((u,1-v))
        elif key=="g":
            group=items[1]
            part=GROUPS.index(group)
        elif key=="f":
            face=[]
            for item in items[1:]:
                i,j,k=map(int,item.split("/"))
                if min(i,j,k)<=0:raise ValueError("Unexpected relative OBJ index")
                face.append(i-1)
                corners.append((*positions[i-1],*normals[k-1],*uvs[j-1],float(part)))
            faces.append(face)
    model=bpy.data.meshes.new("cockpit")
    model.from_pydata(positions,[],faces)
    model.calc_loop_triangles()
    if len(model.loop_triangles)!=len(corners)-len(faces)*2:
        raise ValueError("Incomplete triangulation")
    mounts=0
    for triangle in model.loop_triangles:
        a,b,c=triangle.loops
        part=int(corners[a][-1])
        sizes[GROUPS[part]]+=1
        if part==1:  # Discard the horizontal throttle, including its moving linkage.
            continue
        # The supplied OBJ has one connected trigger and a five-piece thumb
        # hat in each stick. Keep a distinct ID for each side and control.
        control=part
        if part==3:
            index=sizes["Joystick"]-1
            if 2478<=index<2698:
                control=13
                bounds=(.356,.368,.655,.701,.147,.171)
            elif 1584<=index<1724:
                control=15
                bounds=(.345,.371,.714,.740,.142,.159)
            if control!=part:
                l,r,bottom,top,near,far=bounds
                if not all(l<=x<=r and bottom<=y<=top and near<=z<=far
                           for x,y,z,*_ in (corners[n] for n in (a,b,c))):
                    raise ValueError("Unknown stick component")
        for n in (a,c,b):
            result.extend(struct.pack("<9f",*corners[n][:8],control))
        # The fixed mounting plate, socket and four lamps are in the body.
        # Mirror these only, retaining the original left-side buttons.
        mount=part==0 and all(.310<=x<=.439 and .507<=y<=.527 and .043<=z<=.190
                              for x,y,z,*_ in (corners[n] for n in (a,b,c)))
        if part==3 or mount:
            mounts+=int(mount)
            for n in (a,b,c):
                x,y,z,nx,ny,nz,u,v,_=corners[n]
                mirrored=0 if mount else 1 if control==3 else control-1
                result.extend(struct.pack("<9f",-x,y,z,-nx,ny,nz,u,v,mirrored))
    bpy.data.meshes.remove(model)
    if not all(sizes.values()):raise ValueError("Incomplete cockpit")
    if mounts!=748 or sizes["Joystick"]!=3066:
        raise ValueError("Unexpected stick assembly")
    print("Cockpit triangles",len(result)//108,"per stick",sizes["Joystick"],"left mount",mounts,flush=True)
    return result


def cook():
    texconv=Path(sys.argv[sys.argv.index("--")+1]).resolve(strict=True)
    output=ROOT/"offline"/"addons"/"cockpit.ac6mesh"
    if "--stage-only" in sys.argv:
        output=ROOT/"build"/"cockpit-controls.ac6mesh"
    with tempfile.TemporaryDirectory(dir=ROOT/"build") as scratch, zipfile.ZipFile(
            ROOT/"参考"/"ScifiCockpit7_by_VattalusAssets.zip") as source:
        vertices=mesh(source)
        dest=Path(scratch)/"cockpit.tmp"
        with dest.open("wb") as stream:
            stream.write(struct.pack("<8sI",b"AC6CAB03",len(vertices)//36))
            stream.write(vertices)
            for i,filename in enumerate(SOURCES):
                path=Path(scratch)/f"map{i}.png"
                path.write_bytes(source.read(filename))
                side=2048 if i<2 else 1024
                subprocess.run([str(texconv),"-nologo","-m","0","-w",str(side),"-h",str(side),
                        "-f","BC1_UNORM_SRGB","-srgb","-dx10","-nogpu","-o",scratch,str(path)],check=True)
                dds=path.with_suffix(".dds").read_bytes()
                if dds[:4]!=b"DDS " or struct.unpack_from("<I",dds,128)[0]!=72:
                    raise ValueError("Expected BC1 sRGB DX10")
                mips=struct.unpack_from("<I",dds,28)[0]
                if mips!=side.bit_length():raise ValueError("Incomplete mip chain")
                stream.write(struct.pack("<III",side,mips,len(dds)-148))
                stream.write(dds[148:])
        dest.replace(output)
        print("Local cockpit",output.stat().st_size,"bytes")


if __name__=="__main__":
    cook()
