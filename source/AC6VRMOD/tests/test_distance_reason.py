"""Read-only regression using local PID26132 and PID36356 recordings."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
from ac_test_distance_reason import boundary, diagnose, probe


def run(success, rejected):
    require = probe.require
    ok, failure = map(diagnose, (success, rejected))
    for info in (ok, failure):
        require(info["sample"]["writes"] == info["followup"]["writes"] == 130
                and info["sample"]["candidate_error"] is None, "wrong target or sample")
        require(info["diagnostic_only"], "diagnostic escaped scope")
    require((ok["core"],ok["followup_core"]) == (9847,9856)
            and not ok["delta_rejected"] and ok["payload_present"] and ok["survey_error"] is None
            and not ok["followup"]["missing_b0"], "successful pair")
    require((failure["core"], failure["followup_core"]) == (10047,10056)
            and failure["delta_rejected"] and not failure["payload_present"]
            and failure["survey_error"] == "constant witness", "rejection not explained")
    later = failure["followup"]
    require(failure["other_target_ordinals"] == [41,51,61,102,104]
            and [d["ordinal"] for d in later["draws"]] == [115,116,117]
            and later["missing_b0"] == [112], "confused ordinal with rank")
    last = later["draws"][-1]
    require((last["offset"], last["declared"], last["declared_end"], last["status"]) ==
            (64256,1536,65792,"range") and last["observed_bytes"] == 0, "range")
    # Simulate a shifted list with all constants present, then remove evidence.
    _, rows = probe.RET["eligibility_group"](success, (success/"AC6VR.log").read_text(encoding="utf-8-sig"),
                                              ok["core"], ok["qpc"])
    for r in rows:
        r["ordinal"] = str(int(r["ordinal"])+5)
    require(boundary(rows,True)["candidate_error"] is None, "ordinal shift alone vetoed")
    require(boundary(rows[:-1], True)["candidate_error"] == "wrong number of HUD writes", "short table")
    rows[111]["constantChanges"] = "0:b0.0=212@64256:range:0:0"
    require(boundary(rows, True)["candidate_error"] == "constant witness", "ignored range")
    rows[111]["constantChanges"] = ""
    require(boundary(rows, True)["missing_b0"] == [112], "missing slot")
    print("PASS valid pair, rejected pair, shifted ordinals, short table, range and missing b0")


if __name__ == "__main__":
    run(Path(sys.argv[1]), Path(sys.argv[2]))
