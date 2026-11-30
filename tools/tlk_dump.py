"""Reads an LE2 or LE3 talk file (.tlk) on its own, sharing no code with melevel's reader.

The format (docs/plans/2026-11-29-tlk-writer.md): a 28-byte header of little-endian int32
(magic "Tlk\\0", version 3, minimum version, male count, female count, node count,
stream length), the male and female tables of (id, bit offset), the Huffman tree's
(left, right) nodes, then the bit stream, least significant bit first. A child >= 0 is a
node; a child < 0 is a leaf for character -1 - child, so -1 ends a string.

`read(path)` returns the content and `structure(path)` the problems with the file's
structure, as tools/check_tlk.py uses them. Run alone, it prints a file as JSON:

    python tools/tlk_dump.py <file.tlk>
"""

import json
import struct
import sys


def _parse(data):
    if len(data) < 28:
        raise ValueError("shorter than a header")
    magic, version, min_version, males, females, nodes, length = struct.unpack_from(
        "<7i", data, 0)
    if magic != 0x006B6C54 or version != 3:
        raise ValueError("not a version 3 talk file")
    at = 28
    tables = []
    for count in (males, females):
        tables.append([struct.unpack_from("<2i", data, at + 8 * i) for i in range(count)])
        at += 8 * count
    tree = [struct.unpack_from("<2i", data, at + 8 * i) for i in range(nodes)]
    at += 8 * nodes
    stream = data[at:at + length]
    return {"minVersion": min_version & 0xFFFFFFFF, "tables": tables, "tree": tree,
            "stream": stream, "end": at + length, "size": len(data)}


def _decode(tree, stream, offset):
    bits = len(stream) * 8
    out = []
    i = offset
    while True:
        node = 0
        while node >= 0:
            if i >= bits:
                raise ValueError(f"the string at bit {offset} runs past the stream")
            bit = (stream[i >> 3] >> (i & 7)) & 1
            node = tree[node][bit]
            i += 1
        code = -1 - node
        if code == 0:
            return "".join(out)
        out.append(chr(code))


def read(path):
    """{minVersion, male: [[id, text or None]], female: [[id, text]]}, in table order."""
    with open(path, "rb") as f:
        p = _parse(f.read())
    sections = []
    for table in p["tables"]:
        entries = []
        for sid, offset in table:
            text = None if offset == -1 else _decode(p["tree"], p["stream"], offset)
            entries.append([sid, text])
        sections.append(entries)
    return {"minVersion": p["minVersion"], "male": sections[0], "female": sections[1]}


def structure(path):
    """What is wrong with the file's structure, as a list of problems."""
    with open(path, "rb") as f:
        data = f.read()
    try:
        p = _parse(data)
    except (ValueError, struct.error) as e:
        return [str(e)]
    problems = []
    if p["end"] != p["size"]:
        problems.append(f"{p['size'] - p['end']} bytes don't fit the counts")
    tree = p["tree"]
    leaves = [c for node in tree for c in node if c < 0]
    if tree and len(leaves) != len(tree) + 1:
        problems.append(f"{len(leaves)} leaves for {len(tree)} nodes")
    if len(set(leaves)) != len(leaves):
        problems.append("a character is a leaf twice")
    for i, node in enumerate(tree):
        for c in node:
            if c >= 0 and not i < c < len(tree):
                problems.append(f"node {i}'s child {c} isn't a later node")
    for name, table in zip(("male", "female"), p["tables"]):
        keys = [sid & 0x7FFFFFFF for sid, _ in table]
        if any(a >= b for a, b in zip(keys, keys[1:])):
            problems.append(f"the {name} table isn't strictly ascending by id & 0x7FFFFFFF")
        for sid, offset in table:
            if offset == -1:
                if sid >= 0 or name == "female":
                    problems.append(f"{name} entry {sid} has no offset")
                continue
            try:
                _decode(tree, p["stream"], offset)
            except (ValueError, IndexError) as e:
                problems.append(f"{name} entry {sid}: {e}")
    male_ids = {sid for sid, _ in p["tables"][0]}
    for sid, _ in p["tables"][1]:
        if sid not in male_ids:
            problems.append(f"female entry {sid} has no male entry")
    return problems


if __name__ == "__main__":
    json.dump(read(sys.argv[1]), sys.stdout, ensure_ascii=False, indent=1)
    print()
