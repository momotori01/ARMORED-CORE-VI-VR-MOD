"""Saved captures only. Assert that command similarity never grants ownership."""
from pathlib import Path
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_gauge_prefix as prefix


def reject(fn):
    try:
        fn()
    except (ValueError,KeyError,TypeError,IndexError):
        return
    raise ValueError("invalid input was accepted")


def run(control,subject):
    old,current=map(prefix.audit,(control,subject))
    require=prefix.require
    require((old['frame'],old['witness'],old['position_profile'])==(5950,5959,False),"control")
    require((current['frame'],current['witness'],current['position_profile'])==(5952,5961,True),"subject")
    for result in (old,current):
        require(result['profile_matches'] and not result['hardware_enabled'] and not result['replay']
                and not result['original_before_proven'] and not result['remove']
                and result['ACS'] is result['BOOST'] is None,"ownership inferred")
    require(old['index_starts']!=current['index_starts'],"wrong fixture")
    log=(subject/'AC6VR.log').read_text(encoding='utf-8-sig')
    for bad in ('',log+log,log.replace('firstDraw=1','firstDraw=0'),log+'\n[hud] FirstDraw -> 0'):
        reject(lambda:prefix.verify_config(bad))
    line=("AC TEST gauge prefix core=4 qpc=5 matched=1 candidates=1 list=12 clearEvents=1 "
          "full=1 transparent=1 sameView=1 beforeLastBind=1 afterLastBind=0 binds=1 "
          "inPassOrUnknown=0 invalidOrUnknown=0 overflow=0 readback=0 removed=0\n")
    pair=line+line.replace("core=4 qpc=5 matched=1","core=6 qpc=7 matched=0")
    parse=lambda s:prefix.events(s,4,5,1,12)
    require(parse("") is None and parse(pair)["beforeLastBind"]==1,"missing optional receipt")
    for bad in (line,line+line,pair.replace("list=12","list=13"),pair.replace("qpc=5","qpc=8"),
                pair.replace("clearEvents=1","clearEvents=0"),pair.replace("readback=0","readback=1")):
        reject(lambda:parse(bad))
    print("PASS optional order evidence and 6 corrupt receipts")
    _,rows=prefix.status.RET['eligibility_group'](subject,log,current['frame'],current['qpc'])
    faults=((0,"rtCount","2"),(0,"rt","0"),(0,"ordinal","2"),(0,"depthEnable","1"),
            (1,"rt0WriteMask","0"),(1,"stencilEnable","1"),(1,"kind","indexed"),
            (0,"ibEnd","0"),(0,"ibCapacity","2"),(2,"dsv","0"),(2,"stride0","12"),
            (1,"first","1"),(2,"constantChanges",""),(1,"openQueries","1"),
            (0,"eventHistoryInvalid","1"),(1,"inRenderPass","1"),(0,"resetSeen","0"),
            (1,"readOnlyRanges","0"),(2,"streamOutputMask","1"),(1,"replayAllowed","1"))
    for i,k,v in faults:
        altered=rows.copy()
        altered[i]=dict(rows[i],**{k:v})
        reject(lambda:prefix.inspect(altered,True))
    print("PASS F5950/5959 + F5952/5961, variable index offsets, 4 configuration and 20 draw faults")


if __name__=='__main__':
    run(Path(sys.argv[1]),Path(sys.argv[2]))
