"""Checks that melevel writes every export's tagged properties back from the schemas.

For each package in tests/le3_packages.json, runs `melevel reserialise`, which reads each
export's properties and writes them again, building every tag from the schema. A vanilla
package (one in the game folder) must come back byte-equal, export by export. A package
LEC built may instead have exports whose values read back the same in another order,
since LEC writes properties in the order they were set, and exports holding properties
the schema lacks, which melevel can't write: those must be in the list's
`knownExtraProperties`, and the rest of the export must read back the same.

For each `replays` entry it also names the classes add-conversation created or changed
(from the edits between the host and the built level), and requires every export of those
classes in the host to come back byte-equal. Some of them (the conversation's own) occur
only in the `_LOC_INT` packages, so each is also counted over every vanilla package, and a
class with no vanilla export at all fails: nothing would have tested it.

Exports the reader can't read (the list's `knownUnread`) are counted, not written; the
reader's own test covers them. Exits 1 on any failure.

    python tools/check_properties.py --melevel <exe> --game <LE3 dir>
"""

import argparse
import json
import os
import subprocess
import sys


def reserialise(melevel, package, game, built=None):
    cmd = [os.path.abspath(melevel), "reserialise", package, "--game", game]
    if built:
        cmd += ["--built", built]
    run = subprocess.run(cmd, capture_output=True, text=True)
    try:
        return json.loads(run.stdout)
    except json.JSONDecodeError:
        return {"error": {"message": run.stdout.strip() + run.stderr.strip()}}


def failures(result, limit=3):
    """The first mismatches, as text."""
    out = []
    for name, c in sorted(result["classes"].items()):
        for m in c.get("mismatches", [])[:limit]:
            out.append(f"{name} {m['index']} {m['path']}: {m['why']}")
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--melevel", required=True)
    ap.add_argument("--game", required=True)
    ap.add_argument("--build", default=os.path.join(os.path.dirname(__file__), "..", "build"),
                    help="this repo's build/ folder, for {build} in the package list")
    ap.add_argument("--cases", default=os.path.join(os.path.dirname(__file__), "..", "tests",
                                                    "le3_packages.json"))
    args = ap.parse_args()
    build = os.path.abspath(args.build)
    with open(args.cases, encoding="utf-8") as f:
        cases = json.load(f)
    expand = lambda p: p.replace("{game}", args.game).replace("{build}", build)
    knownExtras = {e["property"] for e in cases.get("knownExtraProperties", [])}

    failed = 0
    # Per class over the vanilla packages: [byte-equal, exports].
    vanillaClasses = {}
    for entry in cases["packages"]:
        vanilla = entry["package"].startswith("{game}")
        package = expand(entry["package"])
        label = os.path.basename(package) + " (" + entry["dump"] + ")"
        r = reserialise(args.melevel, package, args.game)
        if "error" in r:
            failed += 1
            print(f"FAIL  {label}: {r['error']['message']}")
            continue
        if vanilla:
            for name, c in r["classes"].items():
                v = vanillaClasses.setdefault(name, [0, 0])
                v[0] += c["equal"]
                v[1] += c["exports"]
        allowed = 0 if vanilla else r["reordered"] + r["withExtras"]
        bad = r["written"] - r["equal"] - allowed
        unknown = [p for p in r["extraProperties"] if vanilla or p not in knownExtras]
        extras = ", ".join(f"{p} {n}" for p, n in sorted(r["extraProperties"].items()))
        summary = (f"{r['equal']} of {r['written']} byte-equal"
                   + ("" if vanilla else f", {r['reordered']} the same by value")
                   + (f", {r['withExtras']} the same without properties the schema lacks"
                      f" ({extras})" if r["withExtras"] else "")
                   + (f"; {r['unread']} unread" if r["unread"] else ""))
        if bad or unknown or not r["ok"]:
            failed += 1
            print(f"FAIL  {label}: {summary}")
            for line in failures(r):
                print("        " + line)
        else:
            print(f"ok    {label}: {summary}")

    builderClasses = set()
    for case in cases["replays"]:
        source, built = expand(case["source"]), expand(case["built"])
        label = os.path.basename(source) + " with " + os.path.relpath(built, build)
        r = reserialise(args.melevel, source, args.game, built)
        if "error" in r:
            failed += 1
            print(f"FAIL  {label}: {r['error']['message']}")
            continue
        builderClasses.update(r["builderClasses"])
        counts = []
        for name in r["builderClasses"]:
            c = r["classes"].get(name, {"exports": 0, "equal": 0})
            counts.append(f"{name} {c['equal']}/{c['exports']}")
        if not r["builderClassesEqual"]:
            failed += 1
            print(f"FAIL  {label}: the builder's classes: {', '.join(counts)}")
            for line in failures(r):
                print("        " + line)
        else:
            print(f"ok    {label}: the builder's classes, all byte-equal: {', '.join(counts)}")

    counts, untested = [], []
    for name in sorted(builderClasses):
        equal, exports = vanillaClasses.get(name, [0, 0])
        counts.append(f"{name} {equal}/{exports}")
        if exports == 0 or equal != exports:
            untested.append(name)
    if untested:
        failed += 1
        print(f"FAIL  the builder's classes over every vanilla package: {', '.join(counts)}")
    else:
        print(f"ok    the builder's classes over every vanilla package: {', '.join(counts)}")

    total = len(cases["packages"]) + len(cases["replays"]) + 1
    print(f"{total - failed} of {total} checks pass")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
