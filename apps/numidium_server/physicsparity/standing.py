"""Compare passive standing flags separately from movement and pre-move support casts."""

import argparse
import csv
import io
import math
from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from baseline import BUILD, NATIVE, REFERENCE, ROOT, SCRATCH, invoke


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--jolt", action="store_true", help="also require the opt-in Jolt traces")
    parser.add_argument("--worker", type=Path, help="also check the isolated graphical solver against both controls")
    args = parser.parse_args()
    if args.worker and not args.jolt:
        parser.error("--worker requires --jolt")
    directory = Path(tempfile.mkdtemp(prefix="standing-", dir=SCRATCH))
    print("Artifacts in", directory)
    module = ROOT / "files/data/scripts/numidium-v2/morrowind/mwscript/functions/queries.lua"

    def capture(name, executable, *params):
        runs = []
        for index in (1, 2):
            result = invoke(directory, executable, *params)
            if result.returncode:
                raise RuntimeError(f"{name} exited {result.returncode}: {result.stderr}")
            prefixes = ("Jolt worker-probe oriented sweep candidates=", "Jolt solver-fixture oriented sweep candidates=")
            rows = [row for row in csv.reader(io.StringIO(result.stdout))
                    if not (len(row) == 1 and row[0].startswith(prefixes))]
            with (directory / f"{name}-{index}.csv").open("w", newline="", encoding="utf-8") as output:
                csv.writer(output).writerows(rows)
            runs.append(rows)
        if not runs[0] or runs[0] != runs[1]:
            raise RuntimeError(f"Missing or unstable {name} trace")
        return runs[0]

    workers = capture("openmw-worker", REFERENCE, "--worker")
    if len(workers) != 6 or workers != capture("native-worker", NATIVE, "--worker"):
        raise RuntimeError("Native worker control diverged from OpenMW")
    traces = {
        "openmw": capture("openmw", REFERENCE, "--standing"),
        "native": capture("native", NATIVE, "--standing"),
        "v2": capture("v2", NATIVE, "--standing-v2", module),
    }
    if args.jolt:
        traces["jolt"] = capture("jolt", BUILD / "numidium-physics-jolt.exe", "--standing")
        traces["worker"] = capture("worker", BUILD / "numidium-physics-jolt.exe", "--standing-worker")
        solver = BUILD / "numidium-physics-worker.exe"
        traces["solver"] = capture("solver", solver, "--worker-solver")
        if args.worker:
            traces["isolated"] = capture("isolated", args.worker.resolve(strict=True), "--worker-solver")
    expected = []
    for offset in ("-32", "-0.125", "0", "0.125", "32"):
        # Frozen independently on 1643e55d60 and Numidium/Bullet before worker dispatch changed.
        flags = ["1", "0"] if offset == "-32" else ["0", "1"]
        for tick in range(3):
            expected.append([offset, str(tick), "0", offset, "1", "1", *flags])
    failed = False
    for name, rows in traces.items():
        columns = 10 if name == "v2" else 8
        if any(len(row) != columns for row in rows) or [row[:8] for row in rows[1:]] != expected:
            print("FAIL", name, "standing identity or pose")
            for row, reference in zip(rows[1:], expected):
                if row[:8] != reference:
                    print("first difference", row, "expected", reference)
                    break
            failed = True
        else:
            print(name, "15 stable standing flags and poses")
    script = traces["v2"][1:]
    changes = [row for row in script if row[6:8] != row[8:]]
    if changes:
        print("FAIL v2 GetStandingPC vs exact native identity", len(changes), "of", len(script))
        for row in changes[::3]:
            print("Y", row[0], "native", row[6:8], "v2", row[8:])
        failed = True

    def moving(name, executable):
        runs = []
        for index in (1, 2):
            result = invoke(directory, executable)
            if result.returncode:
                raise RuntimeError(f"{name} replay failed: {result.stderr}")
            rows = []
            for row in csv.DictReader(io.StringIO(result.stdout)):
                if row["scenario"] == "seam":
                    rows.append(["0", row["tick"], row["x"], row["y"], row["z"], row["ground"],
                                 str(int(row["standing"] == "1")), str(int(row["standing"] == "2"))])
            with (directory / f"{name}-moving-{index}.csv").open("w", newline="", encoding="utf-8") as output:
                writer = csv.writer(output)
                writer.writerow(traces["native"][0])
                writer.writerows(rows)
            runs.append(rows)
        if len(runs[0]) != 120 or runs[0] != runs[1]:
            raise RuntimeError(f"Missing or unstable moving seam trace for {name}")
        return runs[0]

    # Compare the post-move standing object independently of the pre-move support probe.
    upstream = moving("openmw", REFERENCE)
    native = moving("native", NATIVE)
    for name, baseline in (("openmw", upstream), ("native", native)):
        for tick, row in enumerate(baseline):
            on_a = tick < 27 or tick in (30, 34, 36, 38, 39, 40)
            if row[1] != str(tick) or row[5:] != ["1", str(int(on_a)), str(int(not on_a))]:
                raise RuntimeError(f"Frozen {name} crossing changed on tick {tick}: {row}")
    if args.jolt:
        candidates = {
            "jolt": moving("jolt", BUILD / "numidium-physics-jolt.exe"),
            "solver": capture("solver-moving", solver, "--crossing")[1:],
        }
        if args.worker:
            candidates["isolated"] = capture("isolated-moving", args.worker.resolve(strict=True), "--crossing")[1:]
        for label, candidate in candidates.items():
            for reference, baseline in (("openmw", upstream), ("native", native)):
                if len(candidate) != len(baseline):
                    raise RuntimeError(f"Incomplete {label} crossing")
                poses, flags = [], []
                for row, control in zip(candidate, baseline):
                    if row[1] != control[1] or not math.dist(list(map(float, row[2:5])),
                                                           list(map(float, control[2:5]))) <= 0.1:
                        poses.append(control[1])
                    if row[5:] != control[5:]:
                        flags.append(control[1])
                print(label, "vs", reference, "pose differences", poses, "ground/identity differences", flags)
                failed |= bool(poses or flags)
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
