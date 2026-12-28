"""Synthetic, local regression test for garage telemetry and placement."""
import sys,csv,tempfile
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import check_core_reads as c,review_garage_fit as v
import numpy as np
from review_stock_garage import catalog, collect

layouts=catalog()
assert len(layouts)==17 and layouts[229792,1217504,58290]==1400
def request_log(start=789):
    total=0
    for t,n in enumerate([80,65520,65536,65536,80+16]):
        yield dict(ms=t,archive='Data0.bdt',requested_offset=start+total if start>=0 else -1,requested_bytes=n,dropped=0)
        total+=n
for start in [-1,789]:
    a=list(request_log(start))
    assert list(c.requests(a))==[(0,'Data0.bdt',start,196768)]
    a[1]['dropped']=2
    assert not list(c.requests(a))
a=list(request_log())
a[2]['requested_offset']+=5
assert not list(c.requests(a))
a=list(request_log())
del a[2]
assert not list(c.requests(a))
with tempfile.TemporaryDirectory() as td:
    d=Path(td)
    def write(name,items):
        with (d/f'core-{name}.csv').open('w',newline='') as f:
            w=csv.DictWriter(f,fieldnames=items[0])
            w.writeheader()
            w.writerows(items)
    b=dict(ms=2000,dst=8,vb_offset=121600,vertices=9500,min_x=-1.55,max_x=1.55,min_y=7,max_y=11,min_z=-3,max_z=2.2)
    write('bounds',[b])
    write('copy',[dict(ms=2000,dst=8,dst_offset=0,src_heap=2,bytes=600000,truncated=0)])
    a=dict(vb=8,ib=8,vb_offset=121600,stride=44,first_index=0,index_count=15000,ms=2400,
                                ib_offset=0,index_size=2,vertex_offset=0,truncated=0)
    end=dict(a,vb_offset=541600,stride=36,first_index=269800)
    write('draw',[end]+[dict(a,ms=i) for i in (2400,2900,3400,6000,6500,7000)])
    assert len(list(c.intervals(d,{(121600,15000)})))==2
    assert len(list(c.measurements(d,*c.draws(d))))==1
    bands=[dict(ms=b['ms'],dst=b['dst'],vb_offset=b['vb_offset'],band=i,count=395+int(i<20),min_x=-1.55,max_x=1.55,min_z=-3,max_z=2.2) for i in range(24)]
    write('sections',bands)
    record=list(c.measurements(d,*c.draws(d)))[0]
    assert not collect([d])  # plausible geometry without a stock signature
    known=dict(a,vb_offset=229792,index_count=58290)
    following=dict(end,first_index=608752,vb_offset=1316384)
    write('draw',[known,following])
    write('copy',[dict(ms=2000,dst=8,dst_offset=0,src_heap=2,bytes=1819904,truncated=0)])
    write('bounds',[dict(b,vb_offset=229792,vertices=22448)])
    write('sections',[dict(row,vb_offset=229792,count=935+int(i<8)) for i,row in enumerate(bands)])
    assert set(collect([d,d]))=={1400}
    write('draw',[dict(known,index_count=58287),following])
    assert not collect([d])
    write('draw',[a,end])
    write('bounds',[b])
    assert not list(c.measurements(d,c.draws(d)[0],{8:{539616}}))
    v.cabin=lambda:np.array([[-.7,-1.,-1.2],[.7,.5,1.8]])
    assert v.proposal(b,record[2])[-1]>.3
    # A forward pedal near the limit must take precedence over the skirt.
    pedal=np.array([[.15,-.72,2.65]])
    s,lo,step,q,eye,margin=v.proposal(b,record[2],pedal)
    assert v.clearance(pedal,s,lo,step,eye)>=.05-1e-8
    assert abs(margin-v.clearance(np.vstack([q,pedal]),s,lo,step,eye))<1e-8
    impossible=np.array([[0.,-.72,-3.],[0.,-.72,3.]])
    fit=v.proposal(b,record[2],impossible)
    assert fit[-1]<0 and v.clearance(impossible,s,lo,step,fit[-2])<0
    for i in (7,12,17):bands[i]['count']=0
    try:v.proposal(b,bands)
    except ValueError:pass
    else:raise AssertionError('gap accepted')
    write('sections',bands)
    try:list(c.measurements(d,*c.draws(d)))
    except ValueError:pass
    else:raise AssertionError('invalid counts accepted')
print('garage correlation and height bands OK')
