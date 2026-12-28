"""The #112 overlap profile must never become an extraction exception."""
import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_distance_tail as t


def run(previous,current):
    baseline=t.audit(previous)
    assert baseline['frame']==9878 and not baseline['raw112']['final_verified']
    try:
        t.audit(current)
    except t.LaterOverwrite as exc:
        assert str(exc)=="rank112 later overwrite"
        r=exc.report
    else:
        raise ValueError("F9987 must still be rejected")
    assert (r["frame"],r["qpc"],r["serial"],r["followup"])==(9987,344762432519,13,9996)
    assert not any(r[k] for k in ("remove","live","final_verified","compass_transfer","preexisting"))
    assert r["changed"]==r["both"]==14 and r["untouched"]==195 and r["clear_endpoint_error"]==0
    assert tuple(r["bounds"])==(960,1003,962,1010) and r["mask"]=="ecbfe9b50a7c477b"
    assert r["rgba_changes"]==[[8,14,14,0],[14,14,14,14]]
    assert r["distance"]["warp_ready"] and not r["distance"]["later_change"]
    # Every individual one-level error, even in the known footprint, must veto.
    final=memoryview(bytearray(t.SIZE*8)).cast("I")
    i=1003*1920+960
    cells={i:(0,0x003838e1,0xffffffff,0x1e5656ff)}
    final[i],final[i+t.SIZE]=cells[i][1],cells[i][3]
    for side in (0,1):
        for k in range(4):
            j=side*t.SIZE+i
            final[j]^=1<<(8*k)
            try:
                t.recompose(cells,final)
            except t.LaterOverwrite as exc:
                detail=exc.report
                assert detail["both"]==0 and detail["changed"]==1
                assert detail["rgba_changes"][side][k]==1 and sum(map(sum,detail["rgba_changes"]))==1
            else:
                raise ValueError("one-bit change admitted")
            final[j]^=1<<(8*k)
    assert t.recompose(cells,final)["final_verified"]
    print("PASS F9878 baseline, F9987 rejected, exact same-frame control plus 8 single-channel vetoes")


if __name__=="__main__":
    run(Path(sys.argv[1]),Path(sys.argv[2]))
