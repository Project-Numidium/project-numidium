'''Exercise renderer selection in disposable profiles on a Vulkan-capable desktop.'''

import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def run(binary):
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    root = Path(tempfile.mkdtemp(prefix="vsg-window-", dir=scratch))
    print(root, flush=True)

    def check(name, args, expected, *markers, config="", **environment):
        profile = root / name
        profile.mkdir()
        (profile / "numidium.cfg").write_text(
            f'user-data="{profile.as_posix()}/userdata"\nresources="{(binary.parent / "resources").as_posix()}"\n'
            + config, encoding="utf-8")
        log = profile / "client.log"
        with log.open("w", encoding="utf-8") as output:
            result = subprocess.run([binary, "--replace=config", "--config", profile, *args], cwd=profile,
                                    env={**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE", **environment},
                                    stdout=output, stderr=subprocess.STDOUT, timeout=40)
        text = log.read_text(encoding="utf-8", errors="replace")
        if result.returncode != expected or any(marker not in text for marker in markers):
            raise SystemExit(f"{name} failed ({result.returncode}). See {log}")
        print(name, "passed", flush=True)

    check("unknown", ["--renderer=unknown"], 1, "Expected --renderer")
    check("default", ["--vsg-smoke-test"], 1, "requires the Vulkan renderer")
    smoke = ["--renderer=vulkan", "--vsg-smoke-test"]
    check("camera-without-scene", [*smoke, "--vsg-camera=0,0,0,0,0,60"], 1, "--vsg-camera requires --start")
    check("missing-content", [*smoke, "--start=Interior"], 1, "requires game content")
    # A game start cell with --skip-menu must follow the normal content checks.
    check("skip-start", ["--renderer=vulkan", "--skip-menu", "--start=Interior"], 0, "No content file given")
    check("unavailable", smoke, 1, "Creating the SDL Vulkan window", "--renderer=opengl", SDL_VIDEO_DRIVER="dummy")
    markers = ("VSG device:", "VSG resize:", "VSG smoke test passed", "Quitting peacefully")
    check("command", smoke, 0, *markers, config="renderer=opengl\n")
    check("config", ["--vsg-smoke-test"], 0, *markers, config="renderer=vulkan\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    run(parser.parse_args().numidium.resolve())
