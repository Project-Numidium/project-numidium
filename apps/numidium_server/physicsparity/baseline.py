"""Run the pinned MSVC x64, double-precision Bullet baseline. Requires Python 3.10+."""

import argparse
from contextlib import redirect_stdout
import hashlib
import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
import compare

ROOT = Path(__file__).resolve().parents[3]
SCRATCH = ROOT / "ai-tests"
BUILD = ROOT / "build/msvc2026-x64/RelWithDebInfo"
SDK = ROOT / "deps/vcpkg-x64-windows-2022-2026-11-05/installed/x64-windows/bin"
REFERENCE = SCRATCH / "openmw-build/RelWithDebInfo/openmw-physics-reference.exe"
NATIVE = BUILD / "numidium-physics-native.exe"
SERVER = BUILD / "numidium-server-test.exe"

# Full non-timing CSV snapshots at 1643e55d60 and 55ff6542b1. A change requires investigation.
OPENMW = "9603a22600bc8680ed1dc8baba03aff2ba1db7d176a8e2314db49845c0925e90"
BULLET = "0d6479c5df8cb8371046808debc74847121527660435dcc8f660997981989cab"
EXTRA = "f35b71b45492ea592833791af8c84fa36c7d445ec391de8d4d3794e028b58f82"
QUERIES = "6f9689233844dcee86bbfc511ba50bd84a0deaf298f8bfe2ff4b272d706d4690"


def invoke(directory, executable, *args):
    env = os.environ.copy()
    if executable == REFERENCE:
        env["PATH"] = os.pathsep.join([str(SDK), str(SDK / "Release"), env["PATH"]])
    return subprocess.run([executable, *args], cwd=directory, env=env, capture_output=True,
                          text=True, encoding="utf-8", timeout=90)


def capture(directory, name, executable, arguments, expected):
    for index in (1, 2):
        result = invoke(directory, executable, *arguments)
        path = directory / f"{name}-{index}.csv"
        path.write_text(result.stdout, encoding="utf-8")
        if result.returncode or result.stderr:
            raise RuntimeError(f"{name} exited {result.returncode}: {result.stderr}")
        lines = result.stdout.splitlines()
        if expected != QUERIES:
            lines = [line.rsplit(",", 1)[0] for line in lines]
        digest = hashlib.sha256("\n".join(lines).encode("ascii")).hexdigest()
        if digest != expected:
            raise RuntimeError(f"Changed {name} run {index}, expected {expected}, got {digest}. See {path}")
    print(f"Repeatable {name} (2 runs)")


def installed(directory, data, cell, name, measure, geometry):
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
    print(f"KNOWN FAILURE {name}: no slowdown in headwind ({measure})")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", type=Path, required=True, help="Morrowind Data Files directory")
    parser.add_argument("--strict", action="store_true", help="exit nonzero for upstream differences too")
    args = parser.parse_args()
    scratch = Path(tempfile.mkdtemp(dir=SCRATCH, prefix="physics-baseline-"))
    print(f"Artifacts in {scratch}", flush=True)
    for job in [
        ("openmw", REFERENCE, [], OPENMW),
        ("native", NATIVE, [], OPENMW),
        ("server", SERVER, ["--physics-parity"], BULLET),
        ("openmw-extra", REFERENCE, ["--extra-motion"], EXTRA),
        ("native-extra", NATIVE, ["--extra-motion"], EXTRA),
        ("openmw-queries", REFERENCE, ["--interactions"], QUERIES),
        ("native-queries", NATIVE, ["--interactions"], QUERIES),
        ("server-queries", SERVER, ["--physics-interactions"], QUERIES),
    ]:
        capture(scratch, *job)

    reference = compare.load(scratch / "openmw-1.csv")
    server = compare.load(scratch / "server-1.csv")
    details = io.StringIO()
    with redirect_stdout(details):
        failures = compare.compare(reference, server)
    (scratch / "upstream.txt").write_text(details.getvalue(), encoding="utf-8")
    for line in details.getvalue().splitlines():
        if line.startswith(("FAIL", "  ")):
            print(line)
    if failures != 2:
        raise RuntimeError("The strict comparison no longer reports the two pinned solver failures")
    installed(scratch, args.data.resolve(), "Esm3ExteriorCell:-2:-9", "seyda",
              "2.33594/4.20312/1.75/2.33594/2.66406", "233 bodies, spawn -12868, -70212, 26")
    installed(scratch, args.data.resolve(), "Seyda Neen, Census and Excise Office", "census",
              "2.33333/4.2/1.75/2.33333/2.66667", "80 bodies, spawn -112, -145, 193")
    print("Baseline repeatable. No new Bullet regression. Upstream parity BLOCKED (stairs, seam, storm).")
    return 1 if args.strict else 0


if __name__ == "__main__":
    sys.exit(main())
