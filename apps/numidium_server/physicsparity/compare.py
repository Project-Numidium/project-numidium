"""Compare solver traces from the two physics parity executables. Python 3.10+."""

import argparse
import csv
import math
from pathlib import Path
import statistics
import sys


SCENARIOS = frozenset("""
    walk run strafe diagonal jump moving-jump air-control fall levitate swim stairs descend
    step too-high wall corner ceiling narrow blocked seam ramp steep platform sustained
""".split())
FIELDS = ("scenario,tick,ix,iy,iz,x,y,z,vx,vy,vz,inertia_x,inertia_y,inertia_z,ground,slope,"
          "standing,support,fraction,nx,ny,nz,solver_ns").split(",")


def load(path):
    scenarios = {}
    with path.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        if reader.fieldnames != FIELDS:
            raise ValueError(f"{path}: unexpected trace schema")
        for row in reader:
            name = row.pop("scenario")
            values = {key: float(value) for key, value in row.items()}
            if not all(math.isfinite(x) for x in values.values()):
                raise ValueError(f"{path}: nonfinite sample in {name}")
            ticks = scenarios.setdefault(name, [])
            if values["tick"] != len(ticks):
                raise ValueError(f"{path}: missing or duplicated {name} tick {len(ticks)}")
            ticks.append(values)
    if scenarios.keys() != SCENARIOS:
        raise ValueError(f"{path}: unexpected or missing scenarios {scenarios.keys() ^ SCENARIOS}")
    for name, ticks in scenarios.items():
        expected = 3600 if name == "sustained" else 120
        if len(ticks) != expected:
            raise ValueError(f"{path}: expected {expected} ticks in {name}")
    return scenarios


def timing(label, scenarios):
    samples = sorted(tick["solver_ns"] for ticks in scenarios.values() for tick in ticks)
    high = [samples[math.ceil(p * len(samples)) - 1] for p in (0.95, 0.99)]
    print(f"{label}: {len(samples)} samples, solver ns median/p95/p99 "
          f"{statistics.median(samples):g}/{high[0]:g}/{high[1]:g}")


def position(row):
    return row["x"], row["y"], row["z"]


def jump(ticks):
    apex = max(range(len(ticks)), key=lambda i: ticks[i]["z"])
    landing = next((i for i in range(apex + 1, len(ticks)) if ticks[i]["ground"]), None)
    return apex, ticks[apex]["z"], landing


def compare(reference, candidate, repeat=False):
    failed = 0
    for name in sorted(reference.keys() | candidate.keys()):
        if name not in reference or name not in candidate:
            print(f"FAIL {name}: missing scenario")
            failed += 1
            continue
        left, right = reference[name], candidate[name]
        errors = {}
        maximum = 0.0
        unavailable = 0
        for i, (a, b) in enumerate(zip(left, right, strict=True)):
            distance = math.dist(position(a), position(b))
            maximum = max(maximum, distance)
            if distance > 0.1:
                errors.setdefault("position", f"tick {i}, {position(a)} vs {position(b)}")
            for key in ("ix", "iy", "iz", "ground", "slope", "support"):
                if a[key] != b[key]:
                    errors.setdefault(key, f"tick {i}, {a[key]:g} vs {b[key]:g}")
            if min(a["standing"], b["standing"]) < 0:
                unavailable += 1
            elif a["standing"] != b["standing"]:
                errors.setdefault("standing", f"tick {i}, {a['standing']:g} vs {b['standing']:g}")
            if name == "sustained" and position(a) != position(b):
                errors.setdefault("sustained displacement", f"tick {i}, {distance:g} units")
            if repeat:
                for key in a.keys() | b.keys():
                    if key != "solver_ns" and a.get(key) != b.get(key):
                        errors.setdefault(key, f"tick {i}, {a.get(key)} vs {b.get(key)}")
        detail = ""
        if name in ("jump", "moving-jump", "air-control", "ceiling", "fall"):
            x, y = jump(left), jump(right)
            detail = f" apex tick/height/landing {x} vs {y}"
            if abs(x[0] - y[0]) > 1 or None in (x[2], y[2]) or abs(x[2] - y[2]) > 1:
                errors["timing"] = "missing landing or timing exceeds one tick"
        if unavailable:
            detail += " standing ID unavailable"
        print(f"{'FAIL' if errors else 'OK'} {name}: max position error {maximum:.7g}{detail}")
        for field, message in errors.items():
            print(f"  {field}: {message}")
        failed += bool(errors)
    return failed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--repeat", action="store_true",
                        help="also check every non-timing field for exact repeatability")
    args = parser.parse_args()
    left, right = load(args.reference), load(args.candidate)
    timing(args.reference.name, left)
    timing(args.candidate.name, right)
    failures = compare(left, right, args.repeat)
    print(f"{failures} failing scenarios of {len(left.keys() | right.keys())}")
    return int(failures > 0)


if __name__ == "__main__":
    sys.exit(main())
