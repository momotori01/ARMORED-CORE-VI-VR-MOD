"""Offline AC TEST garage census. Pipeline bindings are never treated as emitters."""
import argparse
import csv
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import garage_draw_review as draw

need = draw.need
CLASS = {3: "other", 6: "Emit", 7: "EmitCorrect", 8: "Yurayura", 9: "CorrectYurayura",
         10: "ForceYurayura", 11: "CorrectForceYurayura"}
PS = ("other", "CheapAboveShadow", "CheapDirLightAboveShadow", "CheapGlowAboveShadow",
      "CheapDirLightGlowAboveShadow", "Cheap", "CheapDirLight", "CheapGlow",
      "CheapDirLightGlow", "Glow", "DirLightGlow")
HINT = ("unknown", "otherPS", "vfxPS", "sparkPS", "otherCS", "vfxCS", "sparkEmit", "sparkCorrect")
BASIC = "image frame present qpc "
INTERVAL = "display other kinds displayHints otherHints"
BINDINGS = "queue ps cs"
CENSUS = "graphics filtered missing unnamed vfx spark excluded indirect first pso rt kept indirectFirst"
PROBE = ("vsVfx vsExcluded retained rejected firstBlend pso rt kept indirect dispatch csIndirect csMissing "
         "csUnnamed csVfx emit correct sparkIndirect emitPso correctPso unknownIndirect")
SIZES = {"display": 10, "other": 10, "kinds": 2, "displayHints": 8, "otherHints": 8,
         "ps": 11, "cs": 7, "retained": 7, "rejected": 7, "firstBlend": 2, "first": 2, "rt": 3}


def parse(suffix, columns):
    keys = (BASIC+columns).split()
    tokens = suffix.split()
    need(len(keys) == len(tokens), "column count")
    row = {}
    for key, token in zip(keys, tokens):
        name, sep, n = token.partition("=")
        need(name == key and sep, "field name")
        if key == "rt":
            need(re.fullmatch(r"[0-9]+x[0-9]+:[0-9]+", n), "surface")
            n = n.replace("x", ":")
        nums = n.split(":")
        need(len(nums) == SIZES.get(key, 1) and all(re.fullmatch("[0-9]{1,19}", v) for v in nums),
             "shape "+key)
        values = list(map(int, nums))
        need(max(values) < (1 << (63 if key == "qpc" else 32)), "integer overflow")
        row[key] = values if len(values) > 1 else values[0]
    stamp = tuple(row.pop(key) for key in BASIC.split())
    need(min(stamp) > 0, "zero stamp")
    return stamp, row


def collect(lines, label, columns):
    result = {}
    for line in lines:
        if label not in line:
            continue
        key, row = parse(line.split(label, 1)[1], columns)
        if columns == BINDINGS:
            need(row["queue"] in (0, 1), "bad queue")
            key += (row["queue"],)
        need(key not in result, "duplicate "+label)
        result[key] = row
    return result


def describe(row, bindings):
    output = {}
    for i, queue in enumerate(("display", "other")):
        graphic, vfx, spark, filtered, blend, calls, effects, emit, correct, indirect = row[queue]
        hints, bits = row[queue+"Hints"], row["kinds"][i]
        need(filtered <= spark <= vfx and vfx+blend <= graphic, "PS total")
        need(emit+correct <= effects <= calls, "CS total")
        other = effects-emit-correct
        need(not bits & ~sum(1 << n for n in CLASS) and bool(bits) == bool(other) and
             bits.bit_count() <= other, "inconsistent compute families")
        need(sum(hints) == indirect, "unknown indirect count")
        family = None
        if bindings is not None:
            b = bindings[i]
            need(sum(b["ps"]) == hints[2] and sum(b["cs"]) == hints[5], "binding count")
            family = dict(pixel={k: v for k, v in zip(PS, b["ps"]) if v},
                          compute={k: v for k, v in zip(CLASS.values(), b["cs"]) if v})
        output[queue] = dict(spark_ps=spark, spark_emit=emit, spark_correct=correct, vfx_cs=effects,
                             general_cs_classes=[s for n, s in CLASS.items() if bits & (1 << n)],
                             indirect_unknown=indirect, context={k: v for k, v in zip(HINT, hints) if v},
                             bound_general_vfx=family)
    return output


def join(samples, end, expected, bindings):
    keys = [key for key in samples if key[0] == end[0]]
    need(0 < len(keys) <= 12 and keys[-1] == end and samples[end]["display"] == expected,
         "missing or stale interval end")
    need(all(all(u < v for u, v in zip(a[1:], b[1:])) for a, b in zip(keys, keys[1:])), "clock order")
    result = []
    for key in keys:
        families = None
        if bindings is not None:
            need(all(key+(i,) in bindings for i in (0, 1)), "incomplete binding evidence")
            families = [bindings.pop(key+(i,)) for i in (0, 1)]
        result.append(dict(frame=key[1], present=key[2], qpc=key[3], **describe(samples.pop(key), families)))
    return result


def snapshot(folder):
    return {p.name: (s.st_ino, s.st_size, s.st_mtime_ns)
            for pattern in ("AC6VR.log", "auto-ac-test-summary.json", "garage-motion-*.tsv", "inspect-*.txt")
            for p in folder.glob(pattern) for s in [p.stat()]}


def audit(folder, require_bindings=False):
    before = snapshot(folder)
    info = json.loads(draw.g.regular(folder/"auto-ac-test-summary.json", 1 << 20).read_text(encoding="utf-8-sig"))
    need(info["launcher_exited"] is True and info["session"] == folder.name and
         folder.name.endswith("-"+str(info["pid"])) and "AC6VR.log" in info["logs"], "unclosed launcher")
    log = draw.g.regular(folder/"AC6VR.log", 32 << 20).read_text(encoding="utf8", errors="replace")
    lines = log.splitlines()
    census = collect(lines, "Garage spark census ", CENSUS)
    probes = collect(lines, "Garage discharge probe ", PROBE)
    samples = collect(lines, "Garage discharge interval ", INTERVAL)
    bindings = collect(lines, "Garage discharge bindings ", BINDINGS) or None
    need(not require_bindings or bindings, "binding evidence not recorded")
    need(0 < len(census) <= 2 and census.keys() == probes.keys(), "unmeasured or partial probe")
    need(len({k[0] for k in census}) == len(census), "duplicate image")
    need({k[0] for k in samples} == {k[0] for k in census}, "unmeasured intervals")
    need({p.name for p in folder.glob("garage-motion-*.tsv")} ==
         {f"garage-motion-{k[1]}.tsv" for k in probes}, "unmatched motion table")
    captured = []
    for key, p in probes.items():
        image, frame, present, qpc = key
        ticket = draw.menu.stock.ticket(folder, image, True)
        need(ticket.stage == "OPERATION" and ticket.frame == frame and image in (2, 4), "inspection mismatch")
        meta, rows, _ = draw.read(folder/f"garage-motion-{frame}.tsv", image, frame, log, True)
        need((meta[1], meta[3]) == (qpc, present), "motion stamp")
        c = census[key]
        gfx = [r for r in rows if r["kind"] in ("draw", "indexed", "indirect", "indexed_indirect")]
        need(c["filtered"]+len(gfx) == c["graphics"] and sum(p["retained"])+sum(p["rejected"]) ==
             c["unnamed"] and c["missing"]+c["unnamed"]+c["vfx"] <= c["graphics"], "motion total")
        need(c["excluded"]+sum(r["ps"] == "PS_VFX_SparkSingleTextureGlowLP.ppo.pdb" for r in gfx) ==
             c["spark"], "spark evidence")
        need(p["csMissing"]+p["csUnnamed"]+p["csVfx"] <= p["dispatch"] and
             p["sparkIndirect"] <= p["csIndirect"] <= p["dispatch"] and
             p["sparkIndirect"] <= p["emit"]+p["correct"] <= p["csVfx"], "dispatch total")
        expected = [c["graphics"], c["vfx"], c["spark"], c["excluded"], p["retained"][5]+p["rejected"][5],
                    p["dispatch"], p["csVfx"], p["emit"], p["correct"], p["unknownIndirect"]]
        captured.append(dict(image=image, frame=frame, intervals=join(samples, key, expected, bindings)))
    need(not samples and not bindings and before == snapshot(folder), "orphan or changed observation")
    return dict(session=folder.name, images=captured, binding_details=bindings is not None,
                cable_confirmed=False, provider_usable=False, live=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", nargs="+", type=Path)
    parser.add_argument("--require-bindings", action="store_true")
    args = parser.parse_args()
    try:
        print(json.dumps([audit(folder, args.require_bindings) for folder in args.folders], indent=2))
    except (OSError, ValueError, TypeError, KeyError, IndexError, csv.Error) as exc:
        print(json.dumps(dict(error=str(exc), cable_confirmed=False, provider_usable=False, live=False)))
        sys.exit(2)
