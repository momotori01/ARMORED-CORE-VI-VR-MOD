"""Read-only census of offline AC captures. Never infer or publish an owner."""
from pathlib import Path
from collections import Counter, defaultdict
import csv, hashlib, json, math, re, sys

def require(value,msg):
    if not value:
        raise ValueError(msg)

def key(row):
    return tuple(row[f] for f in ('sample','coreFrame','model','lod'))

def reference(row):
    return key(row)+(row['generation'],row['ticket'])

def header(f):
    sep=',' if f.suffix=='.csv' else '\t'
    with f.open(encoding='utf-8-sig',errors='replace',newline='') as stream:
        return next(csv.reader(stream,delimiter=sep),[])

def table(f):
    if not f.is_file():
        return
    with f.open(encoding='utf-8-sig',newline='') as stream:
        parser=csv.DictReader(stream,delimiter='\t',strict=True)
        require(parser.fieldnames and len(set(parser.fieldnames))==len(parser.fieldnames),f)
        for r in parser:
            require(None not in r and None not in r.values(),f)
            yield r

def audit(raw,out):
    require(raw.is_dir() and raw!=out and raw not in out.parents,'use a separate report directory')
    out.mkdir(exist_ok=True,parents=True)
    census=Counter()
    owners=defaultdict(Counter)
    schemas=defaultdict(set)
    capture_files=[]
    identifiers=Counter()
    slots=Counter()
    aliases=defaultdict(set)
    paired_models=Counter()
    export=[]
    rows=[]
    wanted={'pilot','pilotid','pilotaccount','owner','ownerid','steamid','steamid64','user','userid',
            'account','accountid','localuser','member','memberid','participant','peer','peerid','controller',
            'controllerid','actor','actorid','machine','machineid','actorinstance','lobby','lobbyid','room',
            'session','sessionid','sortie','connection','connectionid','rigbinding','roster'}
    for folder in sorted(raw.iterdir()):
        if not folder.is_dir() or not re.fullmatch(r'(?:ac-test|core|burst)-[\d-]+',folder.name):
            continue
        sample=Counter()
        for f in sorted(folder.iterdir()):
            if not f.is_file() or f.suffix not in ('.tsv','.csv'):
                continue
            names=header(f)
            census['tables']+=1
            schemas[re.sub(r'-[0-9]+(?=\.)','-N',f.name)].add(tuple(names))
            for name in names:
                field=re.sub('[^a-z0-9]','',name.lower())
                if field in wanted:
                    identifiers[f.name+' / '+name]+=1
            if not ('ownerKnown' in names or f.name in
                    ('core-actor-timing.tsv','pose-receipt.tsv','core-skin.tsv','manual-steam.tsv')):
                continue
            capture_files.append((folder.name,f.name,hashlib.sha256(f.read_bytes()).hexdigest()))
            if 'ownerKnown' in names:
                owners[f.name]['files']+=1
                for r in table(f):
                    owners[f.name]['rows']+=1
                    owners[f.name]['unknown' if r['ownerKnown']=='0' else 'review']+=1
        if not (folder/'core-actors.tsv').is_file():
            if any(folder.glob('*.tsv')) or any(folder.glob('*.csv')):
                census['otherRuns']+=1
        for r in table(folder/'core-skin.tsv'):
            slots[r['instance']]+=1
        if not (folder/'core-actors.tsv').is_file():
            continue
        census['actorRuns']+=1
        measured={}
        per_frame=defaultdict(set)
        for r in table(folder/'core-actors.tsv'):
            k=key(r)
            require(k not in measured,'duplicate actor key')
            measured[k]=r
            sample['actorRows']+=1
            if r['valid']=='1' and r['paired']=='1':
                xyz=[float(r['b4Pos'+s]) for s in 'XYZ']
                require(all(map(math.isfinite,xyz)),'non-finite b4')
                sample['pairedValid']+=1
                paired_models[r['model']+'/'+r['lod']]+=1
                per_frame[(r['sample'],r['coreFrame'])].add(r['model'])
        sample['twoModelFrames']=sum(len(v)>1 for v in per_frame.values())
        hypothesis=defaultdict(set)
        for r in table(folder/'core-actors-b5.tsv'):
            sample['b5Rows']+=1
            if r['hypothesisOnly']=='1':
                sample['hypothesisOnly']+=1
            if r['status']=='rigid' and r['ownerKnown']=='0' and r['paired']=='1':
                hypothesis[reference(r)].add(r['slot'])
        receipts=set()
        for r in table(folder/'pose-receipt.tsv'):
            sample['receipts']+=1
            if all(r[f]=='1' for f in ('finalSeatMatch','finalPairMatch','finalMountMatch')):
                sample['finalMatches']+=1
                for label,model in [('player','8070'),('trainer','1010')]:
                    receipts.add((r['coreFrame'],model,r[label+'Generation'],r[label+'Ticket'],r[label+'Submit']))
        for r in table(folder/'core-actor-timing.tsv'):
            sample['timingRows']+=1
            f,m,g,t,s=[r[n] for n in ('coreFrame','model','generation','ticket','submission')]
            actor=measured.get(key(r))
            if not (actor and actor['valid']=='1' and actor['ownerKnown']=='0' and
                    r['paired']=='1' and r['valid']=='1' and r['b5Candidate']=='1' and
                    reference(r) in hypothesis):
                continue
            sample['timedRigid']+=1
            match=int((f,m,g,t,s) in receipts)
            sample['receiptMatches']+=match
            aliases[(m,g,t)].add(folder.name)
            # These are capture labels only. No participant or simulated actor
            # is ever fabricated for a measured draw, even on full agreement.
            export.append(tuple(map(int,(folder.name.split('-')[-1],f,m,g,t,s,match))))
        rows.append((folder.name,sample))
        census.update(sample)
    require(census['actorRows'] and export,'no actor evidence')
    report={'counts':dict(census),'ownerKnown':dict(owners),'pairedModels':dict(paired_models),
        'potentialIdentityHeaders':dict(identifiers),'b4InstanceIndex':dict(slots),
        'uniqueCaptureKeys':len(aliases),
        'modelGenerationTicketSharedAcrossRuns':sum(len(v)>1 for v in aliases.values()),
        'reviewRequired':bool(identifiers or any(r['review'] for r in owners.values())),
        'decision':'reject: no trusted participant-to-actor binding in this reader'}
    def write(name,fields,records):
        with (out/name).open('w',newline='',encoding='utf-8') as stream:
            w=csv.writer(stream,delimiter='\t',lineterminator='\n')
            w.writerow(fields)
            w.writerows(records)
    fields='actorRows pairedValid twoModelFrames b5Rows hypothesisOnly timingRows timedRigid receipts finalMatches receiptMatches'.split()
    write('sessions.tsv',['capture']+fields,([d]+[s[k] for k in fields] for d,s in rows))
    write('reused-keys.tsv',['model','drawGeneration','drawTicket','runs','captures'],
          ((*k,len(v),','.join(sorted(v))) for k,v in sorted(aliases.items())))
    write('sources.tsv',['capture','file','sha256'],capture_files)
    write('schemas.tsv',['table','columns'],((n,' '.join(v)) for n,variants in sorted(schemas.items()) for v in sorted(variants)))
    write('candidates.tsv','pid frame model drawGeneration drawTicket submission receiptMatch'.split(),export)
    text=json.dumps(report,indent=2,sort_keys=True)
    (out/'audit.json').write_text(text+'\n',encoding='utf-8')
    print(text)

if __name__=='__main__':
    if len(sys.argv)!=3:
        raise SystemExit('usage: coop_owner30_audit.py offline/addons OUTPUT')
    audit(Path(sys.argv[1]).resolve(),Path(sys.argv[2]).resolve())
