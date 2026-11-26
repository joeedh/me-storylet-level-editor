"""Checks that melevel writes LE3 packages back unchanged, and with every offset moved.

For each package in tests/le3_packages.json, runs `melevel resave` into the scratch folder
twice: as it is, and with `--shift`, which adds a name and an empty export so that every
export's data moves. Each time melevel reads the file it wrote and compares it with the
source (header fields, the four tables, every export's data outside its stored offsets,
and the stored offsets found afresh). Then:

- each `resaveMatches` entry compares a resaved file with another file byte for byte (LEC's
  uncompressed save of the same package, without the tag LEC appends), apart from the
  stale offsets melevel corrected;
- in the shifted file, every offset the exporter's dump confirms must hold its export's new
  data offset plus the position LEC's parsers say it points to. This reads the dump's
  positions, not melevel's;
- melevel must refuse to write over its input, or into a game install (a fake one here).

Exits 1 on any failure.

    python tools/check_resave.py --melevel <exe> --game <LE3 dir> --dumps build/dumps
        --scratch <dir>
"""

import argparse
import json
import os
import shutil
import subprocess
import sys


def run_json(args):
    run = subprocess.run(args, capture_output=True, text=True)
    try:
        result = json.loads(run.stdout)
    except json.JSONDecodeError:
        result = {"error": {"message": run.stdout.strip() + run.stderr.strip()}}
    return run.returncode, result


def resave(melevel, game, package, out, *extra):
    return run_json([melevel, "resave", package, out, "--game", game, *extra])


def failed_checks(result):
    return [name for name, c in result.get("checks", {}).items() if not c.get("equal")]


def equal_outside(ours, theirs, masked):
    """Whether two files are equal apart from the four bytes at each masked position."""
    if len(ours) != len(theirs):
        return False
    a, b = bytearray(ours), bytearray(theirs)
    for at in masked:
        a[at:at + 4] = b[at:at + 4]
    return a == b


def check_shifted_offsets(melevel, game, shifted, dump_path):
    """Every offset the dump confirms holds its export's new data offset plus its target."""
    code, found = run_json([melevel, "offsets", shifted, "--game", game])
    if code != 0 or "error" in found:
        return [f"melevel offsets failed on the shifted file: {found}"], 0
    with open(dump_path, encoding="utf-8") as f:
        dump = json.load(f)
    ours = {e["index"]: e for e in found["exports"]}
    problems = []
    checked = 0
    for e in dump["exports"]:
        index, old = e["entry"]["index"], e["entry"]["dataOffset"]
        for o in e.get("offsets", []):
            if "lec-binary" not in o["sources"] and "lec-save" not in o["sources"]:
                continue
            checked += 1
            # Where LEC's parser says it points, from the export's start.
            target = o.get("lecValue", o["value"]) - old
            mine = ours.get(index)
            values = {x["at"]: x["value"] for x in (mine or {}).get("offsets", [])}
            if mine is None or o["at"] not in values:
                problems.append(f"export {index} at {o['at']}: not found in the shifted file")
            elif values[o["at"]] != mine["dataOffset"] + target:
                problems.append(f"export {index} at {o['at']}: holds {values[o['at']]}, "
                                f"should be {mine['dataOffset'] + target}")
    return problems, checked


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


def check_package(args, name, package, out, match, expand):
    """Resaves one package as it is and shifted; returns (problems, summary)."""
    shifted = out.replace(".pcc", "-shifted.pcc")
    problems = []
    code, result = resave(args.melevel, args.game, package, out)
    if "error" in result:
        return [result["error"]["message"]], None, False
    if code != 0 or not result.get("ok"):
        problems.append(f"checks failed: {failed_checks(result)}; {result['checks']}")
    corrected = result["offsets"]["corrected"]
    if not problems and match:
        with open(out, "rb") as f:
            ours = f.read()
        with open(expand(match["file"]), "rb") as f:
            theirs = f.read()
        trim = match.get("withoutTrailing", 0)
        if trim:
            theirs = theirs[:-trim]
        if not equal_outside(ours, theirs, corrected):
            problems.append(f"not byte-equal to {match['file']} without its last {trim} "
                            "bytes, outside the offsets melevel corrected")

    code, moved = resave(args.melevel, args.game, package, shifted, "--shift")
    checked = 0
    if "error" in moved:
        problems.append("shifted: " + moved["error"]["message"])
    elif code != 0 or not moved.get("ok"):
        problems.append(f"shifted: checks failed: {failed_checks(moved)}; {moved['checks']}")
    else:
        wrong, checked = check_shifted_offsets(args.melevel, args.game, shifted,
                                               os.path.join(args.dumps, name))
        problems += [f"shifted: {w}" for w in wrong[:5]]
        if len(wrong) > 5:
            problems.append(f"shifted: ... {len(wrong) - 5} more")
    for f in (out, shifted):
        if not args.keep and os.path.exists(f):
            os.remove(f)
    if problems:
        return problems, None, False

    dropped = result["droppedTrailingBytes"]
    summary = (f"{result['checks']['exportData']['exports']} exports, "
               f"{result['output']['size']} bytes"
               + (f", {dropped} trailing bytes dropped" if dropped else "")
               + (f", {len(corrected)} stale offsets corrected" if corrected else "")
               + (" and equal to " + match["file"] if match else "")
               + f"; shifted by {moved['edit']['moved']} bytes, {checked} offsets checked")
    return [], summary, not result["source"]["compressed"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--melevel", required=True)
    ap.add_argument("--game", required=True)
    ap.add_argument("--dumps", required=True, help="me-gamedata-export's dumps")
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
        problems, summary, plain = check_package(args, name, package, out, matches.get(name),
                                                 expand)
        if problems:
            failed += 1
            print(f"FAIL  {name}:")
            for p in problems:
                print(f"        {p}")
        else:
            print(f"ok    {name}: {summary}")
            if plain:
                uncompressed = package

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
