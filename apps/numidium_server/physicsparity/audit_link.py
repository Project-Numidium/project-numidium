"""Audit an MSVC link map, tracked build inputs and staged PE imports for one physics runtime."""

import argparse
from collections import Counter
from pathlib import Path
import re
import struct
import subprocess


def externals(path):
    """Read undefined externals from MSVC COFF objects, including /bigobj."""
    data = path.read_bytes()
    big = data[:4] == b"\0\0\xff\xff"
    size = 20 if big else 18
    start, count = struct.unpack_from("<II", data, 48 if big else 8)
    if not start or not count:
        raise ValueError(f"Missing COFF symbols in {path}")
    strings = start + count * size
    pos = start
    while pos < strings:
        storage, aux = struct.unpack_from("BB", data, pos + size - 2)
        section, = struct.unpack_from("<i" if big else "<h", data, pos + 12)
        if storage == 2 and section == 0:
            inline, offset = struct.unpack_from("<II", data, pos)
            if inline:
                yield data[pos:pos + 8].rstrip(b"\0")
            else:
                begin = strings + offset
                yield data[begin:data.index(b"\0", begin)]
        pos += (1 + aux) * size


def report_consumers(root, link_map):
    """Attribute potential direct references, including code the linker can discard."""
    paths = {}
    for library, directory in (("components", "components"), ("numidium-network", "components/network"),
                               ("numidium-lib", "apps/numidium")):
        objects = root.parent / directory / (library + ".dir") / root.name
        for obj in objects.rglob("*.obj"):
            key = library + ":" + obj.name.lower()
            paths.setdefault(key, []).append(obj)
    modules, symbols = set(), set()
    with link_map.open("rb") as stream:
        for line in stream:
            row = line.split()
            if len(row) < 4:
                continue
            member = row[-1].decode(errors="replace").lower()
            if member.startswith(("bulletcollision:", "linearmath:")):
                symbols.add(row[1])
            if member in paths:
                modules.add(member)
    if not modules:
        raise ValueError("No matching engine objects in this build")
    print(len(modules), "mapped engine member names,", sum(len(paths[m]) for m in modules), "object candidates")
    for member in sorted(modules):
        # MSVC maps omit the directory. Inspect every candidate with that basename.
        for path in sorted(paths[member]):
            references = symbols.intersection(externals(path))
            if references:
                label = member if len(paths[member]) == 1 else str(path.relative_to(root.parent))
                print(label, len(references), "references to mapped Bullet symbols")


def audit(binary, link_map, dumpbin, isolated):
    libraries = Counter()
    members = set()
    with link_map.open(errors="replace") as stream:
        if stream.readline().strip().lower() != binary.stem.lower():
            raise ValueError("Link map target differs from executable")
        for line in stream:
            fields = line.rsplit(None, 1)
            if len(fields) != 2:
                continue
            member = fields[1].lower()
            library, _, name = member.partition(":")
            if library in ("bulletcollision", "linearmath", "jolt") and name.endswith(".obj"):
                libraries[library] += 1
                members.add(member)
    if not libraries["jolt"]:
        raise ValueError("Link map has no Jolt objects")
    for library in ("bulletcollision", "linearmath", "jolt"):
        objects = sorted(member.split(":")[1] for member in members if member.startswith(library + ":"))
        print(library, len(objects), "objects,", libraries[library], "map entries")
        if library != "jolt" and objects:
            print(" ".join(objects))

    root = binary.parent
    pending = [binary]
    seen = set()
    imports = set()
    while pending:
        image = pending.pop()
        if image in seen:
            continue
        seen.add(image)
        output = subprocess.check_output([dumpbin, "/nologo", "/dependents", image], text=True, errors="replace")
        names = re.findall(r"(?im)^[ \t]+([\w.+-]+\.dll)[ \t]*$", output)
        if image == binary and not names:
            raise ValueError("Could not read executable imports")
        imports.update(name for name in names if re.search(r"bullet|linearmath", name, re.I))
        pending.extend(root / name for name in names if (root / name).is_file())
    print(len(seen), "staged images checked, Bullet imports", sorted(imports))

    if isolated:
        # The entire tree must be a fresh, single-purpose build. Include static archive and header reads.
        counts = Counter()
        paths = set()
        for log in root.parent.rglob("*.tlog"):
            # VS MultiToolTask writes Microsoft.Build.CPPTasks.CL.read.* in place of CL.read.*.
            kind = log.name.lower().removeprefix("microsoft.build.cpptasks.").split(".")
            if kind[0] == "lib-link":
                kind[0] = "lib"
            if len(kind) < 3 or kind[0] not in ("cl", "link", "lib") or kind[1] != "read":
                continue
            if root.name.lower() not in (p.lower() for p in log.parts):
                continue
            counts[kind[0]] += 1
            for line in log.read_text(encoding="utf-16", errors="replace").splitlines():
                if re.search(r"[/\\](?:bullet[^/\\]*|linearmath[^/\\]*|nifbullet)(?:[/\\]|\.lib$)", line, re.I):
                    paths.add(line)
        print("Read logs", dict(counts), "Bullet inputs", sorted(paths))
        if not all(counts[kind] for kind in ("cl", "link", "lib")):
            raise ValueError("Incomplete build tracking logs")
        if paths or imports or libraries["bulletcollision"] or libraries["linearmath"]:
            raise ValueError("Bullet dependency in isolated runtime")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("link_map", type=Path)
    parser.add_argument("--dumpbin", default="dumpbin")
    parser.add_argument("--isolated", action="store_true", help="Require a clean build with no Bullet inputs")
    parser.add_argument("--consumers", action="store_true", help="Inspect mapped MSVC engine objects for Bullet references")
    args = parser.parse_args()
    audit(args.binary.resolve(strict=True), args.link_map, args.dumpbin, args.isolated)
    if args.consumers:
        report_consumers(args.binary.resolve().parent, args.link_map)
