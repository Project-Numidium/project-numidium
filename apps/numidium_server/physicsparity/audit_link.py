"""Audit an MSVC link map, tracked build inputs and staged PE imports for one physics runtime."""

import argparse
from collections import Counter
from pathlib import Path
import re
import subprocess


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
            kind = log.name.lower().split(".")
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
    args = parser.parse_args()
    audit(args.binary.resolve(strict=True), args.link_map, args.dumpbin, args.isolated)
