"""Audit Oblivion CTDA/CTDT, SCDA and events against the TES4 registry and server handlers."""

import argparse
from collections import Counter
from pathlib import Path
import re
import struct
import zlib


def records(stream):
    while header := stream.read(20):
        kind, size, flags, form = struct.unpack_from("<4sIII", header)
        if kind == b"GRUP":
            continue
        data = stream.read(size)
        if len(data) != size:
            raise ValueError(f"Truncated {kind!r} {form:08X}")
        if flags & 0x40000:
            data = zlib.decompress(data[4:])
        if b"CTD" not in data and b"SCDA" not in data:
            continue
        scope = kind.decode("ascii")
        program = None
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
            if offset + length > len(data):
                raise ValueError(f"Truncated {tag!r} in {form:08X}")
            if tag in (b"SCHR", b"SCDA") and program is not None:
                yield "program", form, (program, None)
                program = None
            if tag == b"SCDA":
                program = data[offset:offset + length]
            if tag == b"SCTX" and program is not None:
                yield "program", form, (program, data[offset:offset + length].decode("cp1252", "replace"))
                program = None
            if tag == b"QSTA":
                scope = "QUST.target"
            if tag == b"QSDT":
                scope = "QUST.stage"
            if tag in (b"CTDA", b"CTDT"):
                if length not in (20, 24):
                    raise ValueError(f"Unexpected {tag!r} size {length} in {form:08X}")
                yield scope, tag, struct.unpack_from("<I", data, offset + 8)[0]
            offset += length
        if program is not None:
            yield "program", form, (program, None)
        if offset != len(data):
            raise ValueError(f"Invalid subrecord size in {form:08X}")


def registry():
    root = Path(__file__).resolve().parents[1]
    directory = root / "files/data/scripts/numidium-v2/oblivion/obscript"
    text = (root / "components/obscript/tes4registry.hpp").read_text(encoding="utf8")
    tables = []
    for section in text.split("struct Event"):
        rows = re.findall(r'{ (\d+), "(\w+)", "(\w*)", "[^"]*", \w+, (-?\w+) }', section)
        tables.append({int(i): (name, alias, flag) for i, name, alias, flag in rows})
    functions, events = tables
    names = {s.lower(): i for i, row in functions.items() for s in row[:2] if s}
    queries = (directory / "queries.lua").read_text(encoding="utf8")
    registered = set()
    for code, name in re.findall(r"^Register\((\d+), '(\w+)'", queries, re.M):
        if names[name.lower()] != int(code):
            raise ValueError(f"Stale query mapping {code}: {name}")
        registered.add(int(code))
    for aliases in re.findall(r"for id, source in {(.*?)} do", queries):
        registered.update(map(int, re.findall(r"\[(\d+)\]", aliases)))
    commands = registered.copy()
    for path in directory.glob("*commands.lua"):
        for name in re.findall(r"^    (?:Register|Placement|Quest|SetFlag)\('(\w+)'", path.read_text(), re.M):
            commands.add(names[name.lower()])
    if set(functions) != set(range(369)) or set(events) != set(range(31)):
        raise ValueError("Incomplete TES4 registry or unsupported table format")
    return functions, events, {
        "condition": {i for i in registered if functions[i][2] != "-1"},
        "command": commands, "expression": commands,
        "event": {i for i, row in events.items() if row[2] == "true"},
    }


def instruction(data, pos):
    op, length = struct.unpack_from("<HH", data, pos)
    pos += 4
    if op == 0x1c:  # receiver prefix, length is the SCRO slot
        op, length = struct.unpack_from("<HH", data, pos)
        pos += 4
    if pos + length > len(data):
        raise ValueError("truncated SCDA instruction")
    return op, data[pos:pos + length], pos + length


def branch_issues(code):
    """Check SCDA byte offsets independently of the path taken at runtime."""
    branches = []
    event = None
    pos = 0
    while pos < len(code):
        offset = pos
        op, body, pos = instruction(code, pos)
        if op in (0x10, 0x11):
            for start, _ in branches:
                yield start, "unclosed if at event boundary"
            branches.clear()
            if op == 0x10:
                if event is not None:
                    yield event, "event missing end before next event"
                event = offset
            else:
                if event is None:
                    yield offset, "end without event"
                event = None
        elif op == 0x16:
            branches.append((offset, False))
        elif op == 0x19:
            if pos - offset != 4:
                yield offset, "malformed endif"
            elif not branches:
                yield offset, "surplus endif (recoverable)"
            if branches:
                branches.pop()
        elif op in (0x17, 0x18):
            name = "else" if op == 0x17 else "elseif"
            if not branches:
                yield offset, f"{name} without if"
            elif branches[-1][1]:
                yield offset, f"{name} after else"
            elif op == 0x17:
                branches[-1] = (branches[-1][0], True)
    for start, _ in branches:
        yield start, "unclosed if"
    if event is not None:
        yield event, "unclosed event"


def calls(code):
    pos = 0
    while pos < len(code):
        op, body, pos = instruction(code, pos)
        if op == 0x10:
            yield "event", struct.unpack_from("<H", body)[0]
        elif op >= 0x1000:
            yield "command", op - 0x1000
        elif op in (0x15, 0x16, 0x18):
            start = (6 if body.startswith(b"r") else 3) if op == 0x15 else 2
            size = struct.unpack_from("<H", body, start)[0]
            expr = body[start + 2:]
            if len(expr) != size:
                raise ValueError("invalid expression size")
            # Binary operands can contain 'X'. Skip them and nested argument
            # payloads rather than searching for byte patterns in strings.
            i = 0
            while i < len(expr):
                token = expr[i:i + 1]
                i += 1
                if token == b"X":
                    nested, _, i = instruction(expr, i)
                    if nested < 0x1000:
                        raise ValueError("invalid function opcode")
                    yield "expression", nested - 0x1000
                elif token in (b"r", b"s", b"f", b"G", b"Z"):
                    i += 2
                elif token != b" ":
                    end = expr.find(b" ", i)
                    i = len(expr) if end < 0 else end
                if i > len(expr):
                    raise ValueError("truncated expression")


def compare(source, decoded, functions, events, audit):
    # Offline corroboration only. Never use source as an executable fallback.
    lines = [re.sub(r'"[^"]*"', "", line).partition(";")[0].strip().lower()
             for line in source.splitlines()]
    blocks, commands = [], []
    for line in lines:
        match = re.match(r"^(?:\w+\s*\.\s*)?([a-z_]\w*)\b", line)
        if not match:
            continue
        word = match[1]
        if word == "begin":
            blocks.append((line.split() + [""])[1])
        elif word not in {"end", "if", "elseif", "else", "endif", "set", "return", "scn",
                          "scriptname", "short", "long", "float", "ref", "reference", "int"}:
            commands.append(word)
    for kind, tokens, table in (("command", commands, functions), ("event", blocks, events)):
        ids = [n for k, n in decoded if k == kind]
        if len(ids) != len(tokens):
            audit["unaligned " + kind + " lists"] += 1
            continue
        for n, token in zip(ids, tokens):
            if token and n in table and token in (s.lower() for s in table[n][:2]):
                audit["matched " + kind] += 1
            else:
                audit[f"candidate {kind} {n} = {token}"] += 1
    words = set(re.findall(r"\w+", " ".join(lines)))
    for kind, n in decoded:
        if kind == "expression":
            found = n in functions and any(s.lower() in words for s in functions[n][:2])
            audit["expression name present" if found else f"unconfirmed expression {n}"] += 1


def report(plugin, compare_source=False):
    functions, events, registered = registry()
    counts = {kind: Counter() for kind in registered}
    tags, scopes, handled_scopes, audit = Counter(), Counter(), Counter(), Counter()
    examples = {}
    programs = Counter()
    issues = []
    with plugin.open("rb") as stream:
        for scope, key, value in records(stream):
            if scope != "program":
                tags[key] += 1
                counts["condition"][value] += 1
                scopes[scope] += 1
                if value in registered["condition"]:
                    handled_scopes[scope] += 1
                continue
            code, source = value
            programs[key] += 1
            try:
                for offset, problem in branch_issues(code):
                    issues.append(f"{key:08X} program {programs[key]} byte {offset}: {problem}")
                decoded = list(calls(code))
            except (struct.error, ValueError) as error:
                audit[f"undecoded program {key:08X} ({error})"] += 1
                continue
            for kind, n in decoded:
                counts[kind][n] += 1
                examples.setdefault((kind, n), f" example={key:08X}")
            if compare_source and source:
                compare(source, decoded, functions, events, audit)
            elif not source:
                audit["programs without SCTX"] += 1
    print(f"\n{plugin.name} - static handler coverage, not execution success")
    print(f"SCDA programs {sum(programs.values())}, structural issues {len(issues)}")
    for issue in issues:
        print(f"  SCDA {issue}")
    print(f"CTDA {tags[b'CTDA']}, CTDT {tags[b'CTDT']}")
    for scope, count in sorted(scopes.items()):
        print(f"  {scope:14} {handled_scopes[scope]:6}/{count}")
    for kind, usage in counts.items():
        table = events if kind == "event" else functions
        handled = usage.keys() & registered[kind]
        print(f"{kind}: {sum(usage[n] for n in handled)}/{sum(usage.values())} occurrences, "
              f"{len(handled)}/{len(usage)} IDs registered, {len(usage.keys() - table.keys())} unknown")
        for n, count in usage.most_common():
            if n in handled:
                continue
            op = "" if kind == "event" else f" 0x{4096 + n:04X}"
            label = table[n][0] if n in table else "<unknown>"
            print(f"  Missing {kind} {n:4}{op} {label:32} {count:6}{examples.get((kind, n), '')}")
    for description, count in audit.most_common():
        print(f"  {description}: {count}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plugins", nargs="+", type=Path, help="TES4 plugin files or Data directories")
    parser.add_argument("--compare-source", action="store_true", help="check paired SCDA/SCTX where available")
    args = parser.parse_args()
    for path in args.plugins:
        files = sorted(p for p in path.iterdir() if p.suffix.lower() in {".esm", ".esp"}) if path.is_dir() else [path]
        for plugin in files:
            report(plugin, args.compare_source)
