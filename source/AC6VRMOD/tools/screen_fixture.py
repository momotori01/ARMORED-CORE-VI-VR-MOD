"""Make optional WARP fixtures for an independently verified raw HUD."""
import sys
from pathlib import Path
import re
import struct
import json

sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_seat_hud as audit
from warp_readback import fixture

run=Path(sys.argv[1])
out=Path(sys.argv[2])
report=audit.audit(run)
require=audit.require
require(report.get('raw_verified') is True, 'raw layer not verified')
require(report['blend']=={'94':'additive','95':'screen','96':'screen'},'missing RGB evidence')
black=(run/'display.ac6hud').read_bytes()
layer=audit.LAYER['decode']((run/'reticle.ac6layer').read_bytes())
audit.LAYER['check_final'](layer,black)
inner={i for i,p in layer.pixels if p>>24}
ticks=set()
for part in audit.RET['components'](inner):
    x,y,u,v=audit.RET['bounds'](part)
    small,large=sorted((u-x,v-y))
    if small<=4 and 9<=large<=14:ticks.update(part)
require(len(ticks)==layer.second,'unsupported tick shape')
log=(run/'AC6VR.log').read_text(encoding='utf-8-sig')
rows=[]
for row in report['boundary'][:3]:
    prefix=f"AC TEST layer blend core={layer.frame} list={row['list']} ordinal={row['ordinal']} pso={row['pso']} "
    values=audit.one(log,re.escape(prefix)+r'enable=(\d+) rgb=(\d+,\d+,\d+) alpha=(\d+,\d+,\d+) logic=(-?\d+) atoc=(\d+)$','PSO')
    rows.append(' '.join((row['ordinal'],row['pso'],row['count'],row['rt0WriteMask'],*values)).replace(',',' '))
offset=audit.RET['HEADER'].size
plane=layer.width*layer.height*4
seat_ok=report.get('verified') and 'seat' in report
if seat_ok:
    src=report['seat']['source']
    t=report['timeline']
    require((layer.frame,layer.qpc)==(t['core'],t['qpc']) and src+1==layer.frame,
            'not the command serving the HUD frame')
    evidence,poses=fixture(run,black,layer.frame,layer.qpc,report['seat']['source_qpc'])
    evidence.update(atlas_dot=report['profile']['center'],trigger=t.get('trigger','timer'))
out.mkdir(exist_ok=False)
with (out/'blend.txt').open('x',encoding='ascii') as f:
    print(layer.frame,report['command_list'],layer.qpc,layer.first,layer.second,layer.additive,file=f)
    print(*rows,sep='\n',file=f)
with (out/'layer.bin').open('xb') as f:
    f.write(black[offset:offset+plane])
    for i,px in layer.pixels:
        f.write(struct.pack('<II',i,px))
with (out/'pair.bin').open('xb') as f:
    f.write(black[offset:offset+2*plane])
    f.write(bytes(i in ticks for i,px in layer.pixels))
# Only a verified seat command may provide a measured view. Older raw
# fixtures stay usable as isolated texture tests without any seat claims.
if seat_ok:
    with (out/'seat.txt').open('x',encoding='ascii') as f:
        print(layer.frame,layer.qpc,src,evidence['source_qpc'],*evidence['atlas_dot'],file=f)
        for pose in poses:
            print(*pose,file=f)
    (out/'readback.json').write_text(json.dumps(evidence,indent=2),encoding='utf-8')
    print('Verified seat',src,'->',layer.frame,'synthetic 64 mm IPD')
else:
    print('Raw group only',layer.frame,layer.qpc,len(layer.pixels),report['blend'])
