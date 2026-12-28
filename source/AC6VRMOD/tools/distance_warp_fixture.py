"""Diagnostic only: command 111 real payload, command 110 mask witness,
unproven dual backdrop. NOT a producer for any game or removal path."""
from pathlib import Path
import csv, re, struct, sys, json
sys.path.insert(0, str(Path(__file__).resolve().parent))
from ac_test_distance_probe import audit,decode,RET,require

def build(folder,out,estimate=False):
    report=audit(folder)
    require(report['verified_probe'] and not report['nonzero_before'] and not report['later_changes']
            and not report['alpha_changes'], 'distance did not survive')
    frame,qpc=report['frame'],report['qpc']
    log=(folder/'AC6VR.log').read_text(encoding='utf-8-sig',errors='replace')
    def one(pattern):
        hits=re.findall(pattern,log)
        require(len(hits)==1, 'missing or ambiguous '+pattern)
        return hits[0]
    for core,cmd in ((frame,report['command']),(report['followup_frame'],report['witness'])):
        one(f"AC TEST distance probe core={core} list={cmd['command_list']} rank=111 ordinal={cmd['ordinal']} "
            f"pso={cmd['pso']} enable=1 rgb=6,7,0 alpha=0,7,0 logic=-1 atoc=0")
    one(f"AC TEST seat HUD sample core={frame} elapsed=\\d+ source={frame-1} qpc={qpc} accepted=1")
    def record(path,key,value):
        with path.open(encoding='ascii',newline='') as f:
            row,=[r for r in csv.DictReader(f,delimiter='\t') if int(r[key])==value]
        return row
    seat=record(folder/'seat-probe.tsv','frame',frame-1)
    cam=record(folder/'manual-camera.tsv','coreFrame',frame)
    fields=[a+b for a in 'pruf' for b in 'xyz']
    require(seat['valid']==cam['valid']=='1' and 0<int(seat['qpc'])<qpc==int(cam['qpc']) and
            float(seat['unitsPerMetre'])==1 and all(float(seat[k])==float(cam[k]) for k in fields),
            'seat and camera are not on the same display frame')
    body=(folder/'display.ac6hud').read_bytes()
    header=RET['HEADER'];W=1920;H=1080;N=W*H
    actual=header.unpack_from(body)
    require(actual[5]==61 and (actual[4],actual[8])==(frame,qpc) and
            struct.pack('<13f',*(float(cam[k]) for k in fields[3:]+fields[:3]+['verticalRad']))==body[header.size-52:header.size],
            'dual final camera mismatch')
    dual=memoryview(body)[header.size:].cast('I')
    raw=decode((folder/'distance.ac6probe').read_bytes(),frame,qpc,report['command'])
    glyphs={i:c for i,b,c in raw}
    if estimate:
        require(len(glyphs)==438 and report['changes']['box']==(939,616,993,628),'unexpected text')
        # Hypothesis derived from the stationary profile: two 2px vertical strokes
        # plus caps. Verify all 2073600 binary positions against the command digest.
        rim={y*W+x for y in range(613,631) for x in range(920,999)
             if x<=921 or x>=997 or ((y<=614 or y>=629) and (x<=925 or x>=994))}
        key=RET['key'](rim)
        one(f"AC TEST HUD distance core={frame} present=61 list={report['command']['command_list']} width=1920 height=1080 "
            f"mask110={key} changed110=100 rgb110=100 alpha110=0 box110=920,613,999,631 ")
        require(not rim.intersection(glyphs), 'overlap with glyphs')
        require(frame==9493 and qpc==219224423277 and not any(folder.glob('distance-*.ac6probe'))
                and 'AC TEST white distance core=' not in log, 'estimate restricted to original F9493')
        # Diagnostic screen fallback remains a veto on real adoption. These
        # rim colours and transmission factors are NOT a raw rank-110 proof.
        layer={i:(v,1) for i,v in glyphs.items()}
        layer.update({i:(dual[i],2) for i in rim})
        # Do not copy unclassified HUD pixels. Test a known dimmer model and
        # require both backgrounds and one-pixel surroundings to agree exactly.
        for y in range(612,632):
            for x in range(919,1000):
                i=y*W+x
                if i in layer:continue
                if y in (612,631) or x in (919,999):
                    require(dual[i]==0 and dual[N+i]==0xffffffff,'unexpected neighbour')
                    continue
                t=156 if y==613 else 253 if y==630 else 153
                require(dual[i]==0 and dual[N+i]==t*0x01010101,'other HUD or different dimmer')
                layer[i]=(0,3)
        require(len(layer)==1422,'unsupported dimmer')
        packet=bytearray()
        white_error=0
        for i,(v,kind) in sorted(layer.items()):
            white=dual[N+i]; t=white>>24
            require(v==dual[i] and v>>24==0 and t<255 and (kind==3 or v),'changed layer')
            for k in (0,8,16):
                error=abs(((white>>k)&255)-min(255,((v>>k)&255)+t))
                white_error=max(error,white_error)
            packet.extend(struct.pack('<4I',i,v|((255-t)<<24),white,kind))
        require(white_error<=1,'non-affine or altered white result')
    else:
        from ac_test_distance_dual import audit as check_dual
        info,measured=check_dual(folder)
        require(info['warp_ready'] and (info['frame'],info['qpc'])==(frame,qpc),
                'no intact dual command layer')
        # Geometry is a veto, never a source of pixels. The actual
        # glyphs, flanks and dimmer all come from the four observations.
        rim={i for i,(_,_,k) in measured.items() if k==2}
        key=RET['key'](rim)
        require({i for i,(_,_,k) in measured.items() if k==1}==set(glyphs),
                'glyph payload mismatch')
        left,top,right,bottom=RET['bounds'](rim)
        x,y,u,v=RET['bounds'](glyphs)
        parts=sorted(RET['bounds'](g) for g in RET['components'](rim))
        require(len(parts)==2 and parts[0][2]<=x<u<=parts[1][0] and top<=y<v<=bottom
                and all(hi-lo<=9 and t==top and b==bottom for lo,t,hi,b in parts)
                and 70<=right-left<=80 and 12<=bottom-top<=24, 'unexpected distance parts')
        require(0<len(measured)<=80*24 and info['white_only']>0, 'missing dimmer')
        require(all((rgba&0xffffff)==dual[i] and white==dual[N+i] for i,(rgba,white,k) in measured.items()),
                'dual publication changed during audit')
        white_error=info['endpoint_error']
        layer=measured
        packet=b''.join(struct.pack('<4I',i,*entry) for i,entry in sorted(measured.items()))
        report.update(dual_commands=info)
    out.mkdir(exist_ok=True)
    with (out/'seat.txt').open('w',encoding='ascii') as f:
        print(frame,qpc,frame-1,seat['qpc'],file=f)
        for prefix in ('','l','r'):print(*(seat[prefix+k] for k in fields),file=f)
    with (out/'transfer.bin').open('wb') as f:
        f.write(struct.pack('<IqI',frame,qpc,len(layer)))
        f.write(memoryview(body)[header.size:])
        f.write(packet)
    report.update(bracket_mask=key,backdrop_assumed=884 if estimate else 0,warp_only=True,
                  bracket_black_from_final=estimate,dual_max_error=white_error,source_seat=frame-1)
    (out/'report.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    print(json.dumps(report,indent=2))
if __name__=='__main__':
    import argparse
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    parser.add_argument("out",type=Path)
    parser.add_argument("--estimate-f9493",action="store_true")
    args=parser.parse_args()
    build(args.folder,args.out,args.estimate_f9493)
