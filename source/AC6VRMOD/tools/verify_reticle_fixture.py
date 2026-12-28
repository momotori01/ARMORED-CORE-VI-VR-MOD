"""Validate F10022 dual-pass and independent layer before WARP transfer."""
from pathlib import Path
import sys
import struct

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_reticle_layer as a

folder=Path(sys.argv[1])
layer,report=a.inspect_session(folder)
a.require(report['verified'] and (layer.frame,layer.qpc)==(10022,168828524199)
          and len(layer.pixels)==674 and layer.additive==304, 'unexpected capture')
data=(folder/'display.ac6hud').read_bytes()
a.check_final(layer,data)
offset=a.RET['HEADER'].size
plane=layer.width*layer.height*4
with Path(sys.argv[2]).open('xb') as out:
    out.write(data[offset:offset+plane])
    for idx,rgba in layer.pixels:
        out.write(struct.pack('<II',idx,rgba))
print('verified black/white pair, 674 additive samples, 304 zero-alpha + 370 nonzero-alpha')

# Optional same-draw transfer fixture. Keep this classifier out of the add-on.
# The old two-argument invocation and the original binary are unchanged.
if len(sys.argv)==4:
    inside={i for i,p in layer.pixels if p>>24}
    ticks=set()
    for part in a.RET['components'](inside):
        x,y,u,v=a.RET['bounds'](part)
        small,large=sorted((u-x,v-y))
        if small<=4 and 9<=large<=14:
            ticks.update(part)
    a.require(a.RET['summary'](ticks)==report['groups']['96'],'draw 96 mismatch')
    with Path(sys.argv[3]).open('xb') as out:
        out.write(data[offset:offset+2*plane])
        out.write(bytes(i in ticks for i,p in layer.pixels))
