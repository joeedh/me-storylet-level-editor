"""Checks melevel's reader against me-gamedata-export's dumps of the same packages.

For each package in tests/le3_packages.json, runs `melevel dump` and compares every field
it writes with the same field in the exporter's dump. Fields only one side writes are
skipped, and so are exports of the classes listed as knownUnread. Prints a summary per
package and exits 1 on any difference or missing input.

    python tools/compare_dumps.py --melevel <exe> --game <LE3 dir> --dumps build/dumps
"""

import argparse
import json
import os
import struct
import subprocess
import sys

SHOW = 5  # differences listed per section
# Keys whose spelling differs between the two dumps by design: LEC names an array's
# element type from its own database, melevel from the schema.
SKIP = {"elementType"}
PROPERTY_KEYS = ("propsStart", "preProps", "netIndex", "properties", "propsEnd",
                 "binarySize")


def same_float(a, b):
    """Equal as 32-bit floats: both dumps print a float, but not with the same digits."""
    return struct.pack("<f", a) == struct.pack("<f", b)


def compare(section, ours, theirs, path, diffs):
    """Appends (section, path, ours, theirs) for every field of `ours` that differs."""
    if isinstance(ours, dict):
        if not isinstance(theirs, dict):
            diffs.append((section, path, ours, theirs))
            return
        for k, v in ours.items():
            if k in theirs and k not in SKIP:
                compare(section, v, theirs[k], f"{path}.{k}", diffs)
    elif isinstance(ours, list):
        if not isinstance(theirs, list) or len(ours) != len(theirs):
            diffs.append((section, path + " (length)", len(ours),
                          len(theirs) if isinstance(theirs, list) else theirs))
            return
        for i, (a, b) in enumerate(zip(ours, theirs)):
            compare(section, a, b, f"{path}[{i}]", diffs)
    elif isinstance(ours, float) or isinstance(theirs, float):
        if not (isinstance(ours, (int, float)) and isinstance(theirs, (int, float))
                and not isinstance(ours, bool) and same_float(ours, theirs)):
            diffs.append((section, path, ours, theirs))
    elif ours != theirs:
        diffs.append((section, path, ours, theirs))


def check(melevel, game, build, dumps, case, scratch, known):
    package = case["package"].replace("{game}", game).replace("{build}", build)
    lec_path = os.path.join(dumps, case["dump"])
    for p in (package, lec_path):
        if not os.path.exists(p):
            return [("input", p, "missing", None)], 0
    out = os.path.join(scratch, os.path.basename(case["dump"]))
    run = subprocess.run([melevel, "dump", package, "--game", game, "--out", out],
                         capture_output=True, text=True)
    if run.returncode != 0:
        return [("melevel", package, run.stdout.strip(), run.stderr.strip())], 0
    with open(out, encoding="utf-8") as f:
        ours = json.load(f)
    with open(lec_path, encoding="utf-8") as f:
        theirs = json.load(f)
    diffs = []
    for section in ("file", "header", "layout", "names", "imports"):
        compare(section, ours[section], theirs[section], section, diffs)
    compare("exports", [e["entry"] for e in ours["exports"]],
            [e["entry"] for e in theirs["exports"]], "exports", diffs)
    if len(ours["exports"]) == len(theirs["exports"]):
        for a, b in zip(ours["exports"], theirs["exports"]):
            where = f"exports[{a['entry']['index']}] {a['entry']['path']}"
            if "propertiesError" in a:
                if any(f"the class {k['class']}:" in a["propertiesError"] for k in known):
                    continue
                diffs.append(("unread", where, a["propertiesError"],
                              b.get("propertiesError", "LEC read them")))
                continue
            if "propertiesError" in b:
                diffs.append(("lec-unread", where, "melevel read them", b["propertiesError"]))
                continue
            compare("properties", {k: a[k] for k in PROPERTY_KEYS if k in a},
                    {k: b[k] for k in PROPERTY_KEYS if k in b}, where, diffs)
    return diffs, len(ours["exports"])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--melevel", required=True)
    ap.add_argument("--game", required=True)
    ap.add_argument("--dumps", required=True)
    ap.add_argument("--cases", default=os.path.join(os.path.dirname(__file__), "..", "tests",
                                                    "le3_packages.json"))
    ap.add_argument("--scratch", help="where melevel's dumps go (default: <dumps>/melevel)")
    args = ap.parse_args()
    args.melevel = os.path.abspath(args.melevel)
    build = os.path.dirname(os.path.abspath(args.dumps))
    scratch = args.scratch or os.path.join(args.dumps, "melevel")
    os.makedirs(scratch, exist_ok=True)
    with open(args.cases, encoding="utf-8") as f:
        listing = json.load(f)
    cases = listing["packages"]
    known = listing.get("knownUnread", [])

    failed = 0
    for case in cases:
        diffs, exports = check(args.melevel, args.game, build, args.dumps, case, scratch,
                               known)
        if not diffs:
            print(f"ok    {case['dump']}: {exports} exports")
            continue
        failed += 1
        print(f"FAIL  {case['dump']}: {len(diffs)} differences")
        shown = {}
        reasons = {}
        for section, path, a, b in diffs:
            if section == "unread":
                # Exports melevel couldn't read, grouped by why.
                reasons.setdefault(str(a)[:160], []).append(path)
                continue
            shown[section] = shown.get(section, 0) + 1
            if shown[section] <= SHOW:
                print(f"        {path}: melevel {a!r}, LEC {b!r}")
        for section, n in shown.items():
            if n > SHOW:
                print(f"        ... {n - SHOW} more in {section}")
        for why, paths in sorted(reasons.items(), key=lambda kv: -len(kv[1]))[:SHOW]:
            print(f"        unread x{len(paths)} (e.g. {paths[0]}): {why}")
        if len(reasons) > SHOW:
            print(f"        ... {len(reasons) - SHOW} more reasons for unread exports")
    print(f"{len(cases) - failed} of {len(cases)} packages match"
          + (f" (exports of {len(known)} known unreadable classes skipped)" if known else ""))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
