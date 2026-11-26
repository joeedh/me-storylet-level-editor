"""Checks melevel's conversation writer against the levels add-conversation built.

For each `conversations` entry in tests/le3_packages.json, runs `melevel add-conversation`
on the spec, which writes the level, reads it back against the spec, compares it with the
host (nothing removed, only the splice changed), and undoes and redoes every command. Then
the level must match the one add-conversation built from the same spec, export by export
by value (`--like`), apart from the entry's `expected` differences, each of which must
occur.

Exits 1 on any failure.

    python tools/check_conversation.py --melevel <exe> --game <LE3 dir> --scratch <dir>
"""

import argparse
import json
import os
import shutil
import subprocess
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--melevel", required=True)
    ap.add_argument("--game", required=True)
    ap.add_argument("--build", default=os.path.join(os.path.dirname(__file__), "..", "build"),
                    help="this repo's build/ folder, for {build} in the package list")
    ap.add_argument("--cases", default=os.path.join(os.path.dirname(__file__), "..", "tests",
                                                    "le3_packages.json"))
    ap.add_argument("--scratch", required=True)
    ap.add_argument("--keep", action="store_true", help="keep the written levels")
    args = ap.parse_args()
    build = os.path.abspath(args.build)
    with open(args.cases, encoding="utf-8") as f:
        cases = json.load(f)["conversations"]
    repo = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
    expand = lambda p: (p.replace("{game}", args.game).replace("{build}", build)
                        .replace("{repo}", repo))

    failed = 0
    for i, case in enumerate(cases):
        spec, like = expand(case["spec"]), expand(case["like"])
        label = os.path.relpath(spec, repo)
        out = os.path.join(args.scratch, f"conversation-{i}")
        os.makedirs(out, exist_ok=True)
        run = subprocess.run([os.path.abspath(args.melevel), "add-conversation", spec, out,
                              "--like", like, "--game", args.game],
                             capture_output=True, text=True)
        try:
            r = json.loads(run.stdout)
        except json.JSONDecodeError:
            r = {"error": {"message": run.stdout.strip() + run.stderr.strip()}}
        if "error" in r:
            failed += 1
            print(f"FAIL  {label}: {r['error']['message']}")
            continue

        problems = []
        checks = r["checks"]
        problems += [f"spec: {p}" for p in checks["spec"]]
        problems += [f"host: {p}" for p in checks["host"]]
        if not checks["undoGivesHost"]:
            problems.append("undoing every command doesn't give back the host")
        if not checks["redoGivesLevel"]:
            problems.append("redoing every command doesn't give back the level")
        l = r["againstLike"]
        for key in ("onlyInLike", "onlyInOurs", "importsOnlyInLike", "importsOnlyInOurs"):
            problems += [f"{key}: {x}" for x in l[key]]
        expected = {(e["export"], e["what"]) for e in case.get("expected", [])}
        seen = set()
        for d in l["differ"]:
            for what in d["what"]:
                if (d["key"], what) in expected:
                    seen.add((d["key"], what))
                else:
                    problems.append(f"differs from the built level: {d['key']}: {what}")
        problems += [f"an expected difference didn't occur: {k}: {w}" for k, w in expected - seen]

        if problems:
            failed += 1
            print(f"FAIL  {label}:")
            for p in problems[:20]:
                print("        " + p)
        else:
            e = r["edits"]
            print(f"ok    {label}: {e['exports']} exports, {e['imports']} imports and "
                  f"{e['names']} names added, {e['replacedData']} host exports changed; "
                  f"{l['equal']} of {l['paired']} exports equal to the built level, the rest "
                  f"as expected; undone and redone")
        if not args.keep:
            shutil.rmtree(out, ignore_errors=True)
    print(f"{len(cases) - failed} of {len(cases)} conversations pass")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
