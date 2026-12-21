"""Validate the frozen reference data and compare the current Jolt runtime. Requires Python 3.10+."""

import argparse
from contextlib import redirect_stdout
import gzip
import hashlib
import io
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
import compare

ROOT = Path(__file__).resolve().parents[3]
SCRATCH = ROOT / "ai-tests"
BUILD = ROOT / "build/msvc2026-x64/RelWithDebInfo"
REFERENCES = Path(__file__).resolve().parent / "references"
SERVER = BUILD / "numidium-server-test.exe"

# Full non-timing CSV snapshots at 1643e55d60 and 55ff6542b1. A change requires investigation.
OPENMW = "9603a22600bc8680ed1dc8baba03aff2ba1db7d176a8e2314db49845c0925e90"
BULLET = "0d6479c5df8cb8371046808debc74847121527660435dcc8f660997981989cab"
EXTRA = "f35b71b45492ea592833791af8c84fa36c7d445ec391de8d4d3794e028b58f82"
JOLT = "959cc0a8cb2f5f3fb094dc1fb467e8735a5e6c8298ebf165c9333526934ad783"
QUERIES = "6f9689233844dcee86bbfc511ba50bd84a0deaf298f8bfe2ff4b272d706d4690"


def invoke(directory, executable, *args):
    return subprocess.run([executable, *args], cwd=directory, capture_output=True,
                          text=True, encoding="utf-8", timeout=90)


def reference(directory, name, expected):
    path = directory / f"{name}-1.csv"
    snapshot = gzip.decompress((REFERENCES / f"{name}.csv.gz").read_bytes())
    lines = snapshot.decode("ascii").splitlines()
    if expected != QUERIES:
        lines = [line.rsplit(",", 1)[0] for line in lines]
    if hashlib.sha256("\n".join(lines).encode("ascii")).hexdigest() != expected:
        raise RuntimeError(f"Changed {name} control")
    path.write_bytes(snapshot)
    return path


def installed(directory, data, cell, name, measure, geometry, control=None):
    config = directory / f"{name}.cfg"
    config.write_text(f'data="{data.as_posix()}"\ncontent=Morrowind.esm\n'
                      f'fallback-archive=Morrowind.bsa\ncell={cell}\n', encoding="utf-8")
    for index in (1, 2):
        result = invoke(directory, SERVER, "--physics", config)
        log = directory / f"{name}-{index}.log"
        log.write_text(result.stdout + result.stderr, encoding="utf-8")
        lines = result.stdout.splitlines()
        if (result.returncode != 1 or result.stderr.splitlines()[-1:] != ["A headwind did not slow the player"]
                or f"Distance per tick, walk/run/sneak/headwind/Speed 60: {measure}" not in lines
                or "Jump and landing against NIF geometry passed." not in lines or geometry not in lines
                or sum("0 corrections in 120 ticks, largest 0 units" in line for line in lines) != 2):
            raise RuntimeError(f"Installed baseline changed. Inspect {log}")
    if control and geometry != control:
        print(f"FAIL {name} original spawn: {control} vs {geometry}")
    print(f"KNOWN FAILURE {name}: no slowdown in headwind ({measure})")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", type=Path, required=True, help="Morrowind Data Files directory")
    parser.add_argument("--strict", action="store_true", help="exit nonzero for upstream differences too")
    args = parser.parse_args()
    scratch = Path(tempfile.mkdtemp(dir=SCRATCH, prefix="physics-baseline-"))
    print(f"Artifacts in {scratch}", flush=True)
    for name in ("openmw", "native", "server"):
        reference(scratch, name, BULLET if name == "server" else OPENMW)
        reference(scratch, name + "-queries", QUERIES)
    reference(scratch, "native-extra", EXTRA)
    for index in (1, 2):
        result = invoke(scratch, SERVER, "--physics-parity")
        if result.returncode:
            raise RuntimeError(result.stderr)
        (scratch / f"current-{index}.csv").write_text(result.stdout, encoding="utf-8")
        motion = "\n".join(row.rsplit(",", 1)[0] for row in result.stdout.splitlines())
        if hashlib.sha256(motion.encode("ascii")).hexdigest() != JOLT:
            raise RuntimeError("Motion changed since the pre-cutover Jolt replay")
    current = compare.load(scratch / "current-1.csv")
    if compare.compare(current, compare.load(scratch / "current-2.csv"), repeat=True):
        raise RuntimeError("Nonrepeatable physics replay")

    upstream = compare.load(scratch / "openmw-1.csv")

    details = io.StringIO()
    with redirect_stdout(details):
        failures = compare.compare(upstream, current)
    (scratch / "upstream.txt").write_text(details.getvalue(), encoding="utf-8")
    for line in details.getvalue().splitlines():
        if line.startswith(("FAIL", "  ")):
            print(line)
    installed(scratch, args.data.resolve(), "Esm3ExteriorCell:-2:-9", "seyda",
              "2.33594/4.20312/1.75/2.33594/2.66406", "233 bodies, spawn -12736, -70144, 26",
              "233 bodies, spawn -12868, -70212, 26")
    installed(scratch, args.data.resolve(), "Seyda Neen, Census and Excise Office", "census",
              "2.33333/4.2/1.75/2.33333/2.66667", "80 bodies, spawn -112, -145, 193")
    print("Upstream differences:", failures, "movement scenarios, exterior spawn and installed headwind checks")
    return 1 if args.strict else 0


if __name__ == "__main__":
    sys.exit(main())
