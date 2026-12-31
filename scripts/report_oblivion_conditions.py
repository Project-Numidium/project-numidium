"""Audit TES4 condition use against registered Luau handlers, without loading assets."""

import argparse
from collections import Counter
from pathlib import Path
import re
import struct
import zlib


def conditions(stream):
    while header := stream.read(20):
        kind, size, flags, form = struct.unpack_from("<4sIII", header)
        if kind == b"GRUP":
            continue
        data = stream.read(size)
        if len(data) != size:
            raise ValueError(f"Truncated {kind!r} {form:08X}")
        if flags & 0x40000:
            data = zlib.decompress(data[4:])
        if b"CTD" not in data:
            continue
        scope = kind.decode("ascii")
        offset = 0
        extended = None
        while offset < len(data):
            tag, length = struct.unpack_from("<4sH", data, offset)
            offset += 6
            if tag == b"XXXX":
                extended = struct.unpack_from("<I", data, offset)[0]
                offset += length
                continue
            if extended is not None:
                length, extended = extended, None
            if tag == b"QSTA":
                scope = "QUST.target"
            if tag == b"QSDT":
                scope = "QUST.stage"
            if tag in (b"CTDA", b"CTDT"):
                if length not in (20, 24):
                    raise ValueError(f"Unexpected {tag!r} size {length} in {form:08X}")
                yield scope, tag, struct.unpack_from("<I", data, offset + 8)[0]
            offset += length
        if offset != len(data):
            raise ValueError(f"Invalid subrecord size in {form:08X}")


def report(plugin):
    root = Path(__file__).resolve().parents[1]
    source = (root / "files/data/scripts/numidium-v2/oblivion/obscript/queries.lua").read_text(encoding="utf8")
    registered = set(map(int, re.findall(r"^Register\((\d+),", source, re.M)))
    for aliases in re.findall(r"for id, source in {(.*?)} do", source):
        registered.update(map(int, re.findall(r"\[(\d+)\]", aliases)))
    metadata = (root / "components/esm4/script.hpp").read_text(encoding="utf8")
    names = {int(code): name for name, code in re.findall(r"FUN_(\w+) = (\d+)", metadata)}
    totals, handled, missing, tags = Counter(), Counter(), Counter(), Counter()
    functions = set()
    with plugin.open("rb") as stream:
        for scope, tag, fn in conditions(stream):
            totals[scope] += 1
            functions.add(fn)
            tags[tag] += 1
            if fn in registered:
                handled[scope] += 1
            else:
                missing[fn] += 1
    print("Rows with registered handlers (static coverage only)")
    for scope, count in sorted(totals.items()):
        print(f"{scope:14} {handled[scope]:6}/{count}")
    print(f"Rows {sum(handled.values())}/{sum(totals.values())}, functions {len(functions & registered)}/{len(functions)}")
    print(f"CTDA {tags[b'CTDA']}, CTDT {tags[b'CTDT']}")
    for fn, count in missing.most_common():
        print(f"Missing {fn:4} 0x{4096 + fn:04X} {names.get(fn, 'unknown'):32} {count:6}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plugin", type=Path)
    report(parser.parse_args().plugin)
