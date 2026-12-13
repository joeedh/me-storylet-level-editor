"""Checks melevel's build-conversations on the graphs in tests/le3_packages.json.

For each `graphs` entry, runs `melevel build-conversations`, which writes each level,
checks each conversation against its graph, reads the level back, compares it with the
host, and undoes and redoes every command. Every check must pass. An entry with
`sameAsSpec` is a fit test: the graph holds what a version 1 spec does, and its level must
be byte-equal to the one `melevel add-conversation` builds from that spec. An entry with
`probe` is built with `--probe`, and the output must list every probed node's settings.

Exits 1 on any failure.

    python tools/check_graphs.py --melevel <exe> --game <LE3 dir> --scratch <dir>
"""

import argparse
import json
import os
import shutil
import subprocess
import sys


def run(args, *command):
    p = subprocess.run([os.path.abspath(args.melevel), *command, "--game", args.game],
                       capture_output=True, text=True)
    try:
        return json.loads(p.stdout)
    except json.JSONDecodeError:
        return {"error": {"message": p.stdout.strip() + p.stderr.strip()}}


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
    repo = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
    expand = lambda p: p.replace("{build}", build).replace("{repo}", repo)
    with open(args.cases, encoding="utf-8") as f:
        cases = json.load(f)["graphs"]

    failed = 0
    for i, case in enumerate(cases):
        graph = expand(case["graph"])
        label = os.path.relpath(graph, repo)
        out = os.path.join(args.scratch, f"graph-{i}")
        shutil.rmtree(out, ignore_errors=True)
        probe = expand(case["probe"]) if "probe" in case else None
        r = run(args, "build-conversations", graph, out, *(["--probe", probe] if probe else []))
        problems = []
        if "error" in r:
            problems.append(r["error"]["message"])
        else:
            for level in r["levels"]:
                name = os.path.basename(level["output"]["path"])
                checks = level["checks"]
                for c in level["conversations"]:
                    problems += [f"{name}: {c['name']}: {p}" for p in c["problems"]]
                problems += [f"{name}: {p}"
                             for p in checks["readBack"] + checks["host"] + checks["priority"]]
                if not checks["undoGivesHost"]:
                    problems.append(f"{name}: undoing every command doesn't give the host")
                if not checks["redoGivesLevel"]:
                    problems.append(f"{name}: redoing every command doesn't give the level")
            if not problems and not r["ok"]:
                problems.append("not ok, with no problem named")
            if probe:
                with open(probe, encoding="utf-8") as f:
                    want = json.load(f)["conversations"]
                got = {c["name"]: c.get("probed", [])
                       for l in r["levels"] for c in l["conversations"]}
                for name, conv in want.items():
                    listed = {p.split(":")[0] for p in got.get(name, [])}
                    if listed != ({f"node {n}" for n, s in conv.get("nodes", {}).items() if s} |
                                  {f"speaker {t}" for t in conv.get("faceSetsFrom", {})} |
                                  {f"string {i}" for i in conv.get("externalText", [])} |
                                  ({"reverseSoundObjects"}
                                   if conv.get("reverseSoundObjects") else set())):
                        problems.append(f"{name}: the output doesn't list the probe's "
                                        "settings")
        if not problems and "sameAsSpec" in case:
            spec = run(args, "add-conversation", expand(case["sameAsSpec"]), out + "-spec")
            if "error" in spec:
                problems.append("the spec: " + spec["error"]["message"])
            elif [l["output"]["sha256"] for l in r["levels"]] != [spec["output"]["sha256"]]:
                problems.append("the level differs from the one its version 1 spec builds")

        if problems:
            failed += 1
            print(f"FAIL  {label}:")
            for p in problems[:20]:
                print("        " + p)
        else:
            convs = sum(len(l["conversations"]) for l in r["levels"])
            plural = lambda n, word: f"{n} {word}" + ("" if n == 1 else "s")
            fit = "; byte-equal to its spec's level" if "sameAsSpec" in case else ""
            fit += "; probed" if probe else ""
            print(f"ok    {label}: {plural(convs, 'conversation')} in "
                  f"{plural(len(r['levels']), 'level')}, every check passed{fit}")
        if not args.keep:
            shutil.rmtree(out, ignore_errors=True)
            shutil.rmtree(out + "-spec", ignore_errors=True)
    print(f"{len(cases) - failed} of {len(cases)} graphs pass")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
