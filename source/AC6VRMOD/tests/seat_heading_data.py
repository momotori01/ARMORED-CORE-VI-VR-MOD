"""Build a local, fail-closed replay from AC TEST diagnostics. No live inputs."""
from pathlib import Path
import csv,sys,collections,math
def table(n):
    with (folder/(n+'.tsv')).open(encoding='utf-8-sig') as stream:
        yield from csv.DictReader(stream,delimiter='\t')
def unique(rows,key):
    result={}
    for r in rows:
        k=int(r[key])
        if k in result:raise ValueError(f'duplicate {key} {k}')
        result[k]=r
    return result
def camera(row):
    return [float(row[a+c]) for a in 'rufp' for c in 'xyz']
def validate(value,where):
    if not value:raise ValueError(where)
def prepare():
    seat=unique((r for r in table('seat-probe') if r['valid']=='1' and r['model']=='8070'),'frame')
    cameraRows=unique((r for r in table('manual-camera') if r['valid']=='1'),'coreFrame')
    v=unique(table('seat-views'),'coreFrame')
    timing=unique(table('view-timing'),'coreFrame')
    upper=unique((r for r in table('core-actors-b5') if r['model']=='8070' and r['lod']=='full' and
        r['status']=='rigid' and r['slot']==r['index']=='8'),'coreFrame')
    other=unique((r for r in table('core-actors') if r['model']=='1010' and r['lod']=='medium' and
        r['paired']==r['valid']=='1'),'coreFrame')
    count=collections.Counter()
    with (dest/'heading-input.txt').open('w',encoding='utf8') as out:
        for f,row in sorted(v.items()):
            src=int(row['source'])
            if not src:continue
            validate(src==f-1 and row['flat']=='1' and row['original'] and row['readback'],f)
            a=seat[src];r=cameraRows[f];t=timing[f]
            validate(a['qpc']==row['sourceQpc'] and row['qpc']==r['qpc']==t['qpc'] and
                row['writeQpc']==t['writeQpc'] and row['readQpc']==t['readQpc'] and
                row['intervalId']==t['intervalId'] and row['frequency']==t['frequency'],f)
            orig=list(map(float,row['original'].split(',')))
            read=list(map(float,row['readback'].split(',')))
            validate(len(orig)==len(read)==13 and abs(orig[-1]-read[-1])<.00001 and
                math.dist(read,camera(r)+[float(r['verticalRad'])])<.0001,f)
            # b5 and b4 are independent world-space candidates. Do not multiply.
            up=upper.get(src)
            level=0;axes=[]
            if up and up['comparison'] in ('same-references','other-unresolved'):
                level=2 if up['comparison']=='same-references' else 1
                axes=[float(up['b5'+axis+k])*(1 if axis=='Up' else -1)
                    for axis in ('Right','Up','Forward') for k in 'XYZ']
            target=[]
            if f in other:
                target=[float(other[f]['b4Pos'+c]) for c in 'XYZ']
            count['upper'+str(level)]+=1
            count['referencePresent']+=bool(target)
            count['clean']+=int(row['clean'])
            count['mode']+=int(row['mode'])!=0
            count['ordered']+=int(row['ordered'])
            count['submitBeforeWrite']+=0<int(row['submitQpc'])<int(row['writeQpc'])
            count['bindBeforeWrite']+=0<int(row['bindQpc'])<int(row['writeQpc'])
            print(f,src,row['qpc'],row['sourceQpc'],row['writeQpc'],row['readQpc'],
                *camera(a),*orig[:-1],*read[:-1],orig[-1],r['ms'],row['frequency'],
                level,*axes,int(bool(target)),*target,file=out)
    print(count)
if __name__=='__main__':
    folder=Path(sys.argv[1])
    dest=Path(sys.argv[2])
    prepare()
