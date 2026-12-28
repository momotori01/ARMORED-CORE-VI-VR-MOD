"""Read already separated AC6 BD_M parts; raw coordinates from FLVER bind pose.
Reference: https://github.com/soulsmods/SoulsFormats/tree/master/SoulsFormats/Formats/FLVER
"""
import numpy as np
from math import cos,sin
from pathlib import Path
import ctypes as ct,struct as st
def decode(src):
    if len(src)<76: raise ValueError('truncated DCX')
    if not src.startswith(b'DCX\x00') or src[40:44]!=b'KRAK' or src[68:72]!=b'DCA\x00':raise ValueError('not AC6 KRAK')
    size,compressed=st.unpack_from('>II',src,28)
    if not 1<=size<=128<<20 or not 1<=compressed<=len(src)-76:raise ValueError('unexpected size')
    dst=ct.create_string_buffer(size+256)
    game=next((a/'Game' for a in Path(__file__).resolve().parents if (a/'Game/oo2core_8_win64.dll').is_file()),None)
    if not game: raise FileNotFoundError('Game/oo2core_8_win64.dll')
    dll=ct.CDLL(str(game/'oo2core_8_win64.dll'))
    decode=dll.OodleLZ_Decompress
    decode.argtypes=[ct.c_void_p,ct.c_ssize_t,ct.c_void_p,ct.c_ssize_t,ct.c_int,ct.c_int,ct.c_int,ct.c_void_p,ct.c_ssize_t,ct.c_void_p,ct.c_void_p,ct.c_void_p,ct.c_ssize_t,ct.c_int]
    decode.restype=ct.c_ssize_t
    if decode(src[76:76+compressed],compressed,dst,size,1,0,0,None,0,None,None,None,0,3)!=size:raise ValueError('decode failed')
    return dst.raw[:size]

def _unpack(path):
    path=Path(path)
    data=decode(path.read_bytes()) if path.suffix.lower()=='.dcx' else path.read_bytes()
    if data.startswith(b'FLVER\0'):return data
    if not data.startswith(b'BND4') or st.unpack_from('<Q',data,32)[0]!=36:
        raise ValueError('unsupported binder')
    for i in range(st.unpack_from('<I',data,12)[0]):
        packed,size,pos,kind,_=st.unpack_from('<QQIII',data,72+i*36)
        if kind==200 and packed==size and pos+size<=len(data) and data[pos:pos+6]==b'FLVER\0':
            return data[pos:pos+size]
    raise ValueError('missing FLVER')

def _transform(node):
    x,y,z=node[4:7]
    rx=np.array([[1,0,0],[0,cos(x),-sin(x)],[0,sin(x),cos(x)]])
    ry=np.array([[cos(y),0,sin(y)],[0,1,0],[-sin(y),0,cos(y)]])
    rz=np.array([[cos(z),-sin(z),0],[sin(z),cos(z),0],[0,0,1]])
    mat=np.eye(4)
    mat[:3,:3]=ry@rz@rx@np.diag(node[9:12])
    mat[:3,3]=node[:3]
    return mat

def read_core(path):
    f=_unpack(path)
    if not f.startswith(b'FLVER\0L\0\x1b\0\x02\0'):raise ValueError('expected AC6 FLVER 0x2001b')
    off,size,nd,nmat,nb,nmesh,nvb,*bb=st.unpack_from('<7I6f',f,12)
    if off+size>len(f) or not (1<=nb<=8192 and 1<=nvb==nmesh<=2048): raise ValueError('bad FLVER counts')
    offset=128+nd*64+nmat*32
    offm=offset+128*nb
    nmf,nlayouts,nt=st.unpack_from('<3I',f,80)
    off_f=offm+48*nmesh
    offb=off_f+32*nmf
    offl=offb+32*nvb
    sk=offl+16*nlayouts+32*nt
    n1,n2,os1,os2=st.unpack_from('<HHII',f,sk)
    if n2!=nb: raise ValueError('extended skeleton count differs')
    names=[]; nodes=[]
    for i in range(nb):
        a=st.unpack_from('<3fI3fhh3fhh3fi3f',f,offset+i*128)
        name=f[a[3]:a[3]+256].decode('utf-16-le','ignore').split('\0')[0]
        if name in names:name+='@'+str(i)
        names.append(name)
        nodes.append(a)
    # FLVER 0x2001B's second skeleton re-links nodes flagged as disabled.
    # Their stored transformation is relative to their closest enabled
    # ancestor, not to the previous disabled dummy in the extended chain.
    skl=[st.unpack_from('<4hII',f,os2+16*i) for i in range(n2)]
    parents={item[4]:skl[item[0]][4] if item[0]>=0 else -1 for item in skl}
    result={}
    visiting=set()
    def world(i):
        if i in result:return result[i]
        if i in visiting or not 0<=i<nb:raise ValueError('cyclic or invalid hierarchy')
        visiting.add(i)
        a=nodes[i]; p=a[7]
        if a[17]&1:
            p=parents[i]
            seen=set()
            while p>=0 and nodes[p][17]&1:
                if p in seen:raise ValueError('loop in auxiliary nodes')
                seen.add(p);p=parents[p]
        mat=_transform(a)
        if p>=0:mat=world(p)['matrix']@mat
        r=dict(position=mat[:3,3],matrix=mat,parent=names[p] if p>=0 else None,flags=a[17])
        result[i]=r
        visiting.remove(i)
        return r
    bones={n:world(i) for i,n in enumerate(names)}
    dummies=[]
    for i in range(nd):
        a=st.unpack_from('<3fI3fhh3fhBB4i',f,128+64*i)
        dummies.append(dict(id=a[7],position=np.array(a[:3]),attach=names[a[12]] if 0<=a[12]<nb else None))
    vertices=[];faces=[];base=0
    for i in range(nmesh):
        mesh=st.unpack_from('<12I',f,offm+48*i)
        if mesh[10]!=1:raise ValueError('split mesh')
        j=st.unpack_from('<I',f,mesh[11])[0]
        _,layout,stride,n,_,_,buf,s=st.unpack_from('<8I',f,offb+32*j)
        entry=st.unpack_from('<4I',f,offl+layout*16)[3]
        if st.unpack_from('<5I',f,entry)!=(0,0,2,0,0) or stride<12 or s+n*stride>size:
            raise ValueError('unexpected position format')
        ps=np.ndarray((n,3),'<f4',buffer=f,offset=off+s,strides=(stride,4))
        vertices.append(ps)
        for k in st.unpack_from('<'+str(mesh[8])+'I',f,mesh[9]):
            flags,info,count,start,_,_,bits,_=st.unpack_from('<8I',f,off_f+32*k)
            if flags or not count:continue # main LOD, no motion blur
            if info&255 or bits not in (16,32) or count%3 or start+count*bits//8>size:
                raise ValueError('unexpected index format')
            ids=np.frombuffer(f,dtype='<u'+str(bits//8),offset=off+start,count=count)
            if ids.max()>=n:raise ValueError('face index out of range')
            faces.append(ids.reshape((-1,3)).astype(np.int32)+base)
        base+=n
    vertices=np.concatenate(vertices)
    faces=np.concatenate(faces)
    used=vertices[np.unique(faces)]
    if not np.isfinite(vertices).all(): raise ValueError('invalid vertex')
    bounds=np.stack((used.min(axis=0),used.max(axis=0)))
    return dict(vertices=vertices,faces=faces,bounds=bounds,header_bounds=np.array(bb).reshape(2,3),
                bones=bones,dummies=dummies)

if __name__=='__main__':
    import sys
    for path in sys.argv[1:]:
        model=read_core(path)
        print(Path(path).name,len(model['vertices']),'vertices',len(model['faces']),'faces')
        print('bounds',model['bounds'])
        for key in ('BD_Root','Spine1','Neck','Head','L_ArmJoint','R_ArmJoint'):
            if key in model['bones']:print(key,model['bones'][key]['position'].round(4))
