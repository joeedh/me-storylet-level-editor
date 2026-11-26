"""Checks that melevel's undoable edits rebuild each test case's level, and undo exactly.

For each `replays` entry in tests/le3_packages.json (a host level, and the level
me-gamedata-export's add-conversation built from it), runs `melevel replay`, which finds
the edits between the two, runs each as a coredcc command, and checks that:

- the edited package is written exactly as melevel writes the built one;
- with every command undone, exactly as melevel writes the host;
- with every command redone, as the built one again.

Exits 1 on any failure.

    python tools/check_replay.py --melevel <exe> --game <LE3 dir> --scratch <dir>
"""

import argparse
import json
import os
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
    ap.add_argument("--keep", action="store_true", help="keep the rebuilt packages")
    args = ap.parse_args()
    build = os.path.abspath(args.build)
    os.makedirs(args.scratch, exist_ok=True)
    with open(args.cases, encoding="utf-8") as f:
        replays = json.load(f)["replays"]
    expand = lambda p: p.replace("{game}", args.game).replace("{build}", build)

    failed = 0
    for i, case in enumerate(replays):
        source, built = expand(case["source"]), expand(case["built"])
        label = os.path.relpath(built, build) if built.startswith(build) else built
        out = os.path.join(args.scratch, f"replay-{i}.pcc")
        run = subprocess.run([os.path.abspath(args.melevel), "replay", source, built, out,
                              "--game", args.game], capture_output=True, text=True)
        try:
            result = json.loads(run.stdout)
        except json.JSONDecodeError:
            result = {"error": {"message": run.stdout.strip() + run.stderr.strip()}}
        if "error" in result or run.returncode != 0 or not result.get("ok"):
            failed += 1
            print(f"FAIL  {label}: {result.get('error') or result.get('checks')}"
                  f" {result.get('history', '')}")
        else:
            e, h = result["edits"], result["history"]
            print(f"ok    {label}: {e['names']} names, {e['imports']} imports, "
                  f"{e['exports']} exports, {len(e['replacedData'])} exports' data replaced; "
                  f"{h['steps']} commands, {h['memoryUsed']} bytes of undo, undone and redone")
        if not args.keep and os.path.exists(out):
            os.remove(out)
    print(f"{len(replays) - failed} of {len(replays)} replays pass")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
