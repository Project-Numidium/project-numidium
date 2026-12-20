"""Differential gate for the opt-in Jolt replay. Keep the pinned Bullet gates independent."""

import argparse
import csv
import io
from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
import baseline
import compare


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", type=Path, help="Morrowind Data Files")
    parser.add_argument("--jolt", type=Path, default=baseline.BUILD / "numidium-physics-jolt.exe")
    args = parser.parse_args()
    jolt = args.jolt.resolve()
    directory = Path(tempfile.mkdtemp(prefix="physics-jolt-", dir=baseline.SCRATCH))
    print("Artifacts in", directory, flush=True)
    baseline.capture(directory, "server", baseline.SERVER, ["--physics-parity"], baseline.BULLET)
    baseline.capture(directory, "server-queries", baseline.SERVER, ["--physics-interactions"], baseline.QUERIES)

    def replay(name, *arguments):
        result = baseline.invoke(directory, jolt, *arguments)
        path = directory / name
        path.write_text(result.stdout + result.stderr, encoding="utf-8")
        if result.returncode or result.stderr:
            raise RuntimeError(f"{name} exited {result.returncode}, see {path}")
        return path

    def targets(path):
        return [(row["scenario"], row["target"]) for row in csv.DictReader(io.StringIO(path.read_text()))]

    queries = replay("jolt-queries-1.csv", "--interactions")
    repeated = replay("jolt-queries-2.csv", "--interactions")
    if queries.read_bytes() != repeated.read_bytes():
        raise RuntimeError("Nonrepeatable Jolt queries")
    if targets(queries) != targets(directory / "server-queries-1.csv"):
        raise RuntimeError("Changed interaction targets")
    print(f"{len(targets(queries))} repeatable matching interaction targets")

    original = compare.load(directory / "server-1.csv")
    candidate = compare.load(replay("jolt-1.csv"))
    second = compare.load(replay("jolt-2.csv"))
    if compare.compare(candidate, second, repeat=True):
        raise RuntimeError("Nonrepeatable Jolt motion")
    compare.timing("Bullet", original)
    compare.timing("Jolt", candidate)
    failures = compare.compare(original, candidate)
    print(f"{failures} failing movement scenarios of {len(original)}")

    if args.data:
        for name, cell in (("census", "Seyda Neen, Census and Excise Office"), ("seyda", "Esm3ExteriorCell:-2:-9")):
            config = directory / f"{name}.cfg"
            config.write_text(f'data="{args.data.resolve().as_posix()}"\ncontent=Morrowind.esm\n'
                              f'fallback-archive=Morrowind.bsa\ncell={cell}\n', encoding="utf-8")
            previous = None
            for index in (1, 2):
                result = baseline.invoke(directory, jolt, "--cell", config)
                log = directory / f"{name}-{index}.log"
                log.write_text(result.stdout + result.stderr, encoding="utf-8")
                print(name, index, "exit", result.returncode)
                if index == 1:
                    previous = log.read_bytes()
                    print(result.stdout + result.stderr)
                elif log.read_bytes() != previous:
                    print(f"FAIL nonrepeatable cell probes for {name}")
                    failures += 1
                if result.returncode or result.stdout.count("hitMissDifferences=") != 2:
                    failures += 1
    return int(failures != 0)


if __name__ == "__main__":
    sys.exit(main())
