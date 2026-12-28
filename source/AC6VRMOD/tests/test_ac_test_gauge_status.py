"""Read-only comparison and in-memory faults. Pass a captured joint session."""
import io
from pathlib import Path
import struct
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_gauge_status as status


class Table:
    def __init__(self, body): self.body=body
    def stat(self): return self
    @property
    def st_size(self): return len(self.body)
    def open(self,**kwargs): return io.StringIO(self.body)


def run(folder):
    info=status.audit(folder, folder)
    sample,rows=status.load(folder)
    require=status.require
    require(not info["changes"]["alignment"] and
            not info["changes"]["changed_b0"] and not info["suppress"] and
            info["ACS"] is info["BOOST"] is None, "inferred inactive status")
    require([a["first"] for a in info["control_intervals"]]==list(status.joint.RANKS),
            "ambiguous interval")
    if sample["frame"]==5950:
        require(info["events"]==34012 and info["locations"]==27978 and sample["qpc"]==308430143661,
                "F5950 identity")
    extra=dict(rows[25],count="42")
    test=rows[:22]+[extra,extra]+rows[22:]
    require(status.compare(rows,test)["alignment"] ==
            [dict(operation="insert",reference=[],ranks=[23,24],after_reference=22)],"shifted draw pair")
    altered=rows.copy()
    altered[22]=dict(rows[22],constantChanges=rows[22]["constantChanges"].replace("e30f7d5b","e30f7d5a"))
    require(status.compare(rows,altered)["changed_b0"]==[23],"signature drift")
    require(status.compare(rows,altered)["changed_color_writers"]==[23],"color change")
    require(status.compare(rows,rows[:22]+[dict(extra,rt0WriteMask="0")]+rows[22:])["changed_color_writers"]==[],
            "stencil-only draw treated as visible")
    cells=bytearray((folder/"display.ac6hud").read_bytes())
    require(not any(a["union"] for a in status.regions(cells).values()),"reference not empty")
    for n,(x,y,_,_) in enumerate(status.REGIONS.values()):
        struct.pack_into("<I",cells,104+4*(n*1920*1080+y*1920+x), 0x77777777)
    m=status.regions(cells)
    require(m["ACS"]["black"]==1 and m["BOOST"]["white"]==1 and
            all(v["state"]=="occupied-unclassified" for v in m.values()),"background-only shift")
    r=rows[22]
    header="# coreFrame=100\tqpc=110\tmatched=1\trows=200\n"+"\t".join(status.NAMES)+"\n"
    line="\t".join((r["list"],r["ordinal"],r["pso"],r["count"],r["stride0"],status.signature(r),
                   "32","960","901","1","1"))+"\n"
    read=lambda body:status.origins(Table(body),100,110,1,200,rows)
    require(read(header+line)[0]["hints"]==["ACS"],"nominal origin hint")
    for bad in (header.replace("100","101")+line,header.replace("110","111")+line,
                header.replace("matched=1","matched=0")+line,header+line+line,
                header+line.replace("960","nan"),header+line.replace("e30f7d5b","ffffffff")):
        try: read(bad)
        except ValueError: continue
        raise ValueError("accepted mixed or duplicate hypothesis")
    log="[hud] draw-stream events registered (mode=quad target=auto firstDraw=1)"
    at=dict(rank=1,row=32,x=960.,y=899.3,sx=.006,sy=.00017,hints=["ACS"])
    edge=dict(rank=2,row=32,x=951.,y=889.999939,sx=18.,sy=17.9999981,hints=[])
    checks=[dict(rows[0],rt0WriteMask="15"),
            dict(rows[1],kind="draw",count="6",stride0="12",rt0WriteMask="15"),
            dict(rows[2],rt0WriteMask="0")]
    def scan(text, candidate=edge):
        return status.survey_candidates(text,checks,[at,candidate,dict(at,rank=3)])
    found=scan(log)
    require([(c["rank"],c["match"],c["skipped_by_config"]) for c in found["candidates"]]==
            [(1,"inside",True),(2,"top-edge",False)] and not found["ownership"], "capture boundary")
    for uncertain in ("",log+"\n"+log,log+"\n[hud] FirstDraw -> 0"):
        require(all(c["skipped_by_config"] is None for c in scan(uncertain)["candidates"]),"ambiguous FirstDraw")
    for bad in (dict(edge,y=889.99),dict(edge,sy=19.),dict(edge,sx=-1.)):
        require(len(scan(log,bad)["candidates"])==1,"spurious edge hint")
    require(not scan(log.replace("Draw=1","Draw=0"))["candidates"][0]["skipped_by_config"],"captured first draw")
    print("PASS joint, rank shift, changed b0, blank and one-sided windows, origin, frame/QPC, duplicate, NaN, digest, FirstDraw coverage")


if __name__=="__main__":
    run(Path(sys.argv[1]))
