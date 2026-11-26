"""Checks that melevel writes LE3 packages back unchanged.

For each package in tests/le3_packages.json, runs `melevel resave` into the scratch folder;
melevel reads the file it wrote and compares it with the source (header fields, the four
tables byte for byte, and every export's data). Then:

- each `resaveMatches` entry compares a resaved file with another file byte for byte (LEC's
  uncompressed save of the same package, without the tag LEC appends);
- melevel must refuse to write over its input, or into a game install (a fake one here).

Exits 1 on any failure.

    python tools/check_resave.py --melevel <exe> --game <LE3 dir> --scratch <dir>
"""

import argparse
import json
import os
import shutil
import subprocess
import sys


def resave(melevel, game, package, out):
    run = subprocess.run([melevel, "resave", package, out, "--game", game],
                         capture_output=True, text=True)
    try:
        result = json.loads(run.stdout)
    except json.JSONDecodeError:
        result = {"error": {"message": run.stdout.strip() + run.stderr.strip()}}
    return run.returncode, result


def failed_checks(result):
    return [name for name, c in result.get("checks", {}).items() if not c.get("equal")]


def check_refusals(melevel, game, source, scratch):
    """melevel refuses to overwrite its input or write into a game install."""
    problems = []
    copy = os.path.join(scratch, "refuse-input.pcc")
    shutil.copyfile(source, copy)
    before = os.path.getsize(copy)
    code, result = resave(melevel, game, copy, copy)
    if code == 0 or "is the input" not in result.get("error", {}).get("message", ""):
        problems.append(f"writing over the input wasn't refused: {result}")
    if os.path.getsize(copy) != before:
        problems.append("the input was changed")

    fake = os.path.join(scratch, "fake-install")
    for d in ("BioGame/CookedPCConsole", "Binaries"):
        os.makedirs(os.path.join(fake, d), exist_ok=True)
    target = os.path.join(fake, "BioGame", "CookedPCConsole", "out.pcc")
    if os.path.exists(target):
        os.remove(target)
    code, result = resave(melevel, game, copy, target)
    if code == 0 or "inside a game install" not in result.get("error", {}).get("message", ""):
        problems.append(f"writing into a game install wasn't refused: {result}")
    if os.path.exists(target):
        problems.append(f"{target} was written")
    os.remove(copy)
    return problems


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--melevel", required=True)
    ap.add_argument("--game", required=True)
    ap.add_argument("--build", default=os.path.join(os.path.dirname(__file__), "..", "build"),
                    help="this repo's build/ folder, for {build} in the package list")
    ap.add_argument("--cases", default=os.path.join(os.path.dirname(__file__), "..", "tests",
                                                    "le3_packages.json"))
    ap.add_argument("--scratch", required=True)
    ap.add_argument("--keep", action="store_true", help="keep the resaved packages")
    args = ap.parse_args()
    args.melevel = os.path.abspath(args.melevel)
    build = os.path.abspath(args.build)
    os.makedirs(args.scratch, exist_ok=True)
    with open(args.cases, encoding="utf-8") as f:
        listing = json.load(f)
    expand = lambda p: p.replace("{game}", args.game).replace("{build}", build)
    matches = {m["resaveOf"]: m for m in listing.get("resaveMatches", [])}

    failed = 0
    uncompressed = None
    for case in listing["packages"]:
        name = case["dump"]
        package = expand(case["package"])
        if not os.path.exists(package):
            print(f"FAIL  {name}: {package} is missing")
            failed += 1
            continue
        out = os.path.join(args.scratch, os.path.basename(name).replace(".json", ".pcc"))
        code, result = resave(args.melevel, args.game, package, out)
        problems = []
        if "error" in result:
            problems.append(result["error"]["message"])
        elif code != 0 or not result.get("ok"):
            problems.append(f"checks failed: {failed_checks(result)}; {result['checks']}")
        if not problems and name in matches:
            m = matches[name]
            with open(out, "rb") as f:
                ours = f.read()
            with open(expand(m["file"]), "rb") as f:
                theirs = f.read()
            trim = m.get("withoutTrailing", 0)
            if trim:
                theirs = theirs[:-trim]
            if ours != theirs:
                problems.append(f"not byte-equal to {m['file']} without its last {trim} bytes")
        if problems:
            failed += 1
            print(f"FAIL  {name}:")
            for p in problems:
                print(f"        {p}")
        else:
            data = result["checks"]["exportData"]
            extra = " and equal to " + matches[name]["file"] if name in matches else ""
            dropped = result["droppedTrailingBytes"]
            print(f"ok    {name}: {data['exports']} exports, {result['output']['size']} bytes"
                  + (f", {dropped} trailing bytes dropped" if dropped else "") + extra)
            if not result["source"]["compressed"]:
                uncompressed = package
        if not args.keep and os.path.exists(out):
            os.remove(out)

    if uncompressed:
        problems = check_refusals(args.melevel, args.game, uncompressed, args.scratch)
        for p in problems:
            print(f"FAIL  refusals: {p}")
        failed += 1 if problems else 0
        if not problems:
            print("ok    refusals: the input and a game install")
    else:
        print("FAIL  refusals: no uncompressed package to test them with")
        failed += 1

    total = len(listing["packages"]) + 1
    print(f"{total - failed} of {total} checks pass")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
