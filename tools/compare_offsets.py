"""Checks the file offsets melevel finds in export data against me-gamedata-export's dumps.

For each package in tests/le3_packages.json, runs `melevel offsets` and compares, export by
export, with the offsets the exporter's dump confirms (found by LEC's save or its binary
parsers, sources `lec-save` and `lec-binary`):

- the positions must be the same;
- the stale ones must be the same: melevel's value isn't the export's data offset plus its
  target exactly where LEC's parser computes a value other than the stored one;
- every offset that isn't stale must point where the dump's target says.

Prints a summary per package and exits 1 on any difference or missing input.

    python tools/compare_offsets.py --melevel <exe> --game <LE3 dir> --dumps build/dumps
"""

import argparse
import json
import os
import subprocess
import sys

SHOW = 5


def confirmed(offset):
    return "lec-binary" in offset["sources"] or "lec-save" in offset["sources"]


def check(melevel, game, build, dumps, case, scratch):
    """The differences for one package, and the number of offsets compared."""
    package = case["package"].replace("{game}", game).replace("{build}", build)
    lec_path = os.path.join(dumps, case["dump"])
    for p in (package, lec_path):
        if not os.path.exists(p):
            return [f"{p} is missing"], 0
    out = os.path.join(scratch, os.path.basename(case["dump"]))
    run = subprocess.run([melevel, "offsets", package, "--game", game, "--out", out],
                         capture_output=True, text=True)
    if run.returncode != 0:
        return [f"melevel failed: {run.stdout.strip()} {run.stderr.strip()}"], 0
    with open(out, encoding="utf-8") as f:
        ours = {e["index"]: e for e in json.load(f)["exports"]}
    with open(lec_path, encoding="utf-8") as f:
        lec = json.load(f)

    diffs = []
    compared = 0
    for e in lec["exports"]:
        index = e["entry"]["index"]
        base = e["entry"]["dataOffset"]
        theirs = {o["at"]: o for o in e.get("offsets", []) if confirmed(o)}
        mine = {o["at"]: o for o in ours.get(index, {}).get("offsets", [])}
        label = f"export {index} ({e['entry']['className']})"
        if sorted(mine) != sorted(theirs):
            only_ours = sorted(set(mine) - set(theirs))[:SHOW]
            only_lec = sorted(set(theirs) - set(mine))[:SHOW]
            diffs.append(f"{label}: positions differ; only melevel {only_ours}, "
                         f"only LEC {only_lec}")
            continue
        for at, o in mine.items():
            compared += 1
            t = theirs[at]
            stale = o["value"] != base + o["target"]
            lec_stale = "lecValue" in t and t["lecValue"] != t["value"]
            if stale != lec_stale:
                diffs.append(f"{label} at {at}: melevel says stale {stale}, LEC {lec_stale}")
            elif not stale and t["target"].get("self") != o["target"]:
                diffs.append(f"{label} at {at}: melevel's target {o['target']}, "
                             f"LEC's {t['target']}")
    unmatched = sorted(set(ours) - {e["entry"]["index"] for e in lec["exports"]})
    if unmatched:
        diffs.append(f"exports melevel lists that the dump doesn't have: {unmatched[:SHOW]}")
    return diffs, compared


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--melevel", required=True)
    ap.add_argument("--game", required=True)
    ap.add_argument("--dumps", required=True)
    ap.add_argument("--cases", default=os.path.join(os.path.dirname(__file__), "..", "tests",
                                                    "le3_packages.json"))
    ap.add_argument("--scratch", help="where melevel's lists go (default: <dumps>/melevel)")
    args = ap.parse_args()
    args.melevel = os.path.abspath(args.melevel)
    build = os.path.dirname(os.path.abspath(args.dumps))
    scratch = args.scratch or os.path.join(args.dumps, "melevel")
    os.makedirs(scratch, exist_ok=True)
    with open(args.cases, encoding="utf-8") as f:
        cases = json.load(f)["packages"]

    failed = 0
    for case in cases:
        diffs, compared = check(args.melevel, args.game, build, args.dumps, case, scratch)
        if not diffs:
            print(f"ok    {case['dump']}: {compared} offsets")
            continue
        failed += 1
        print(f"FAIL  {case['dump']}: {len(diffs)} differences")
        for d in diffs[:SHOW]:
            print(f"        {d}")
        if len(diffs) > SHOW:
            print(f"        ... {len(diffs) - SHOW} more")
    print(f"{len(cases) - failed} of {len(cases)} packages match")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
