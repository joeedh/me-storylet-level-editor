"""Checks melevel's talk file writer on the files in tests/le3_packages.json's `tlks`.

Each `tlks` case runs `melevel resave-tlk`, which reads a talk file, writes it with
melevel's own tree and checks its own read-back. Then this script reads both files with
tools/tlk_dump.py, which shares no code with melevel, and requires:

- the same content: each section's (id, text) list in order, placeholders included, and
  the minimum version;
- a sound structure in melevel's file: the size formula, leaves = nodes + 1, children
  after parents, both tables strictly ascending by id & 0x7FFFFFFF, female ids a subset
  of male ids, and every offset decoding to a terminator.

The bytes aren't compared: vanilla shares strings, and LEC's tree depends on .NET's sort.

Each `modStrings` case runs `melevel write-strings` on a mod's TLKs (copied into
build/baselines/tlk/, never read from the library), and requires of every language: each
graph string with its text, and its female text exactly when it has one; every other entry
as it was; no conversation's silent id; and a sound structure.

Exits 1 on any failure.

    python tools/check_tlk.py --melevel <exe> --game <LE3 dir> --scratch <dir>
"""

import argparse
import json
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tlk_dump  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--melevel", required=True)
    ap.add_argument("--game", required=True)
    ap.add_argument("--build", default=os.path.join(os.path.dirname(__file__), "..", "build"),
                    help="this repo's build/ folder, for {build} in the package list")
    ap.add_argument("--cases", default=os.path.join(os.path.dirname(__file__), "..", "tests",
                                                    "le3_packages.json"))
    ap.add_argument("--scratch", required=True)
    args = ap.parse_args()
    build = os.path.abspath(args.build)
    expand = lambda p: p.replace("{build}", build).replace("{game}", args.game)
    with open(args.cases, encoding="utf-8") as f:
        listed = json.load(f)
    cases = listed["tlks"]

    os.makedirs(args.scratch, exist_ok=True)
    failed = 0
    for i, case in enumerate(cases):
        source = expand(case["tlk"])
        label = os.path.basename(source)
        out = os.path.join(args.scratch, f"tlk-{i}.tlk")
        p = subprocess.run([os.path.abspath(args.melevel), "resave-tlk", source, out],
                           capture_output=True, text=True)
        problems = []
        try:
            r = json.loads(p.stdout)
        except json.JSONDecodeError:
            r = {"error": {"message": p.stdout.strip() + p.stderr.strip()}}
        if "error" in r:
            problems.append(r["error"]["message"])
        else:
            if not r["readBackSame"]:
                problems.append("melevel's own read-back differs")
            want, got = tlk_dump.read(source), tlk_dump.read(out)
            for key in ("minVersion", "male", "female"):
                if want[key] != got[key]:
                    problems.append(f"{key} differs from the source")
            problems += tlk_dump.structure(out)
            if "female" in case and len(got["female"]) != case["female"]:
                problems.append(f"{len(got['female'])} female entries, not {case['female']}")
        if problems:
            failed += 1
            print(f"FAIL  {label}:")
            for x in problems[:20]:
                print("        " + x)
        else:
            print(f"ok    {label}: {r['male']} male, {r['placeholders']} placeholders and "
                  f"{r['female']} female entries, minimum version {r['minVersion']:#x}; "
                  f"content-equal, structure sound")
        if os.path.exists(out):
            os.remove(out)
    print(f"{len(cases) - failed} of {len(cases)} talk files pass")
    repo = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
    mods_failed = 0
    for i, case in enumerate(listed.get("modStrings", [])):
        problems = check_mod_strings(args, repo, expand, case,
                                     os.path.join(args.scratch, f"mod-{i}"))
        label = os.path.basename(case["graph"])
        if problems:
            mods_failed += 1
            print(f"FAIL  write-strings {label}:")
            for x in problems[:20]:
                print("        " + x)
        else:
            print(f"ok    write-strings {label}: every language checked")
    return 1 if failed or mods_failed else 0


LANGUAGES = ["INT", "DEU", "ESN", "FRA", "ITA", "JPN", "POL", "RUS"]


def check_mod_strings(args, repo, expand, case, out):
    kit = expand(case["kit"])
    graph_path = os.path.join(repo, case["graph"])
    cmd = [os.path.abspath(args.melevel), "write-strings", graph_path, kit, out]
    if case.get("probe"):
        cmd += ["--probe", os.path.join(repo, case["probe"])]
    if os.path.exists(out):
        shutil.rmtree(out)
    p = subprocess.run(cmd, capture_output=True, text=True)
    try:
        r = json.loads(p.stdout)
    except json.JSONDecodeError:
        return [p.stdout.strip() + p.stderr.strip()]
    if "error" in r:
        return [r["error"]["message"]]
    problems = list(r["problems"])
    with open(graph_path, encoding="utf-8") as f:
        graph = json.load(f)
    strings, silent = {}, set()
    for level in graph["levels"]:
        for conv in level["conversations"]:
            strings.update({s["id"]: s for s in conv["strings"]})
            silent.add(conv["silent"])
    rest = lambda entries: [e for e in entries if e[0] & 0x7FFFFFFF not in strings]
    for lang in LANGUAGES:
        names = [n for n in os.listdir(kit) if n.endswith(f"_{lang}.tlk")]
        if len(names) != 1:
            problems.append(f"{lang}: {len(names)} TLKs in the kit")
            continue
        written = os.path.join(out, names[0])
        if not os.path.exists(written):
            problems.append(f"{lang}: not written")
            continue
        before, after = tlk_dump.read(os.path.join(kit, names[0])), tlk_dump.read(written)
        male, female = dict(after["male"]), dict(after["female"])
        for sid, s in strings.items():
            if male.get(sid) != s["text"]:
                problems.append(f"{lang} string {sid}'s male text is {male.get(sid)!r}")
            if female.get(sid) != s["female"]:
                problems.append(f"{lang} string {sid}'s female text is {female.get(sid)!r}")
        if (rest(before["male"]) != rest(after["male"])
                or rest(before["female"]) != rest(after["female"])):
            problems.append(f"{lang}: entries besides the graph's changed")
        if before["minVersion"] != after["minVersion"]:
            problems.append(f"{lang}: the minimum version changed")
        for sid in silent:
            if sid in male or sid in female:
                problems.append(f"{lang} holds the silent id {sid}")
        problems += [f"{lang}: {x}" for x in tlk_dump.structure(written)]
    return problems


if __name__ == "__main__":
    sys.exit(main())
