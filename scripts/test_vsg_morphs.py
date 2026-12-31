"""Measure live edits on the stock Imperial and verify the preview with and without compute."""

import argparse
import os
from pathlib import Path
import re
import statistics
import subprocess
import tempfile

from test_oblivion_scene import finish_creation, prepare
from test_vsg_interiors import read_frame


EDIT = """
        frame += 1
        if frame > 1 then
            table.insert(samples, math.floor(dt * 1000000))
        end
        if frame <= 440 then
            local phase = math.floor((frame - 1) / 40)
            local step = (frame - 1) % 40
            if step == 0 then
                print('EDIT_STEP', phase)
            end
            -- Hold the final value during captures, independent of the GPU readback cadence.
            local slider = if captureFrames then math.min(step, 15) else step
            if phase == 1 or phase == 3 then
                creation:Adjust('Age', 20 + (if captureFrames then math.min(39, slider * 3) else slider))
            elseif phase == 4 then
                creation:Adjust('Age', 30)
                creation:Adjust('Length', slider % 11)
            elseif phase == 5 then
                creation:Adjust('Length', 5)
                creation:Adjust('Color', 6)
            elseif phase == 6 and step == 0 then
                creation:Adjust('Color', 2)
                creation:Cycle('Eyes', 1)
            elseif phase == 7 and step == 0 then
                creation:Cycle('Eyes', -1)
            elseif phase == 8 then
                creation:Adjust('Nose', slider % 11 - 5)
            elseif phase == 9 then
                creation:Adjust('Nose', 0)
                creation:Adjust('Shade', slider % 11 - 5)
            elseif phase == 10 then
                creation:Adjust('Shade', 0)
            end
            return
        end
        print('EDIT_US', table.concat(samples, ','))
"""


def check(binary, data, profile, cpu, captures):
    profile.mkdir()
    prepare(binary, data, profile, skip_menu=True)
    finish_creation(profile)
    startup = profile / "resources/vfs/scripts/numidium-v2/oblivion/startup.lua"
    source = startup.read_text(encoding="utf-8")
    source = source.replace("    local submitted = false",
                            f"    local captureFrames = {str(captures).lower()}\n    local samples = {{}}\n    local frame = 0\n    local submitted = false")
    source = source.replace("        submitted = true\n        assert(creation.Capture",
                            EDIT + "        submitted = true\n        assert(creation.Capture")
    startup.write_text(source, encoding="utf-8")
    env = {**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE", "NUMIDIUM_MORPH_PROFILE": "1"}
    if cpu:
        env["NUMIDIUM_CPU_MORPHS"] = "1"
    if captures:
        env["NUMIDIUM_VSG_CAPTURE_FRAMES"] = ",".join(str(i) for i in range(14, 900, 16))
        env["NUMIDIUM_VSG_CAPTURE_WORLD_ONLY"] = "1"
    log = profile / "client.log"
    with log.open("w", encoding="utf-8") as output:
        result = subprocess.run([binary, "--replace=config", "--config", profile, "--skip-menu"],
                                cwd=profile, env=env, stdout=output, stderr=subprocess.STDOUT, timeout=100)
    text = log.read_text(encoding="utf-8", errors="replace")
    times = re.search(r"EDIT_US\s+([\d,]+)", text)
    backend = "worker" if cpu else "compute"
    if (result.returncode or not times or " E] " in text or "SKIP_MENU_PASSED" not in text
            or f"Morph backend {backend}" not in text or "Morph preparation failed" in text):
        raise SystemExit(f"Failed {backend} edit run. See {log}")
    phases = re.split(r"EDIT_STEP\s+\d+", text[:times.start()])[1:]
    if len(phases) != 11 or any("incremental compile" in p or "Actor morph " in p for p in phases[1:]):
        raise SystemExit(f"Unexpected preview rebuild. See {log}")
    samples = [int(value) / 1000 for value in times[1].split(",")]
    if len(samples) != 440:
        raise SystemExit(f"Incomplete frame trace. See {log}")
    idle = samples[8:40]
    age = samples[40:80] + samples[120:160]
    if not captures:
        print(f"{backend} idle {statistics.median(idle):.2f} ms, age median {statistics.median(age):.2f} ms, "
              f"p95 {sorted(age)[75]:.2f} ms, shape {statistics.median(samples[320:360]):.2f} ms, "
              f"tone {statistics.median(samples[360:400]):.2f} ms, no incremental compiles", flush=True)
        if statistics.median(age) > statistics.median(idle) * 1.5:
            raise SystemExit(f"Sustained frame time regression during slider movement. See {log}")
        return

    def pixels(phase):
        frames = re.findall(r"VSG captured UI frame (\d+)", phases[phase])
        if not frames:
            raise SystemExit(f"Missing preview capture. See {log}")
        w, h, rgb = read_frame(profile / "userdata/screenshots" / f"vsg-ui-{frames[-1]}.bmp")
        return [rgb(x, y) for y in range(h // 5, 2 * h // 3, 3) for x in range(w * 3 // 5, w * 4 // 5, 3)]

    def difference(a, b):
        return statistics.mean(abs(x - y) for u, v in zip(a, b) for x, y in zip(u, v))

    original, aged, light, restored = map(pixels, (0, 2, 5, 7))
    changes = [difference(original, other) for other in (aged, light, restored)]
    print(backend, "portrait differences", changes, flush=True)
    if min(changes[:2]) < 1 or changes[2] >= min(changes[:2]):
        raise SystemExit(f"Stale or missing preview. See {log}")
    return [pixels(i) for i in range(11)]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--oblivion", type=Path, required=True)
    parser.add_argument("--compare", action="store_true", help="Capture and compare GPU and worker output")
    args = parser.parse_args()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    root = Path(tempfile.mkdtemp(prefix="vsg-morphs-", dir=scratch))
    print(root, flush=True)
    binary, data = args.numidium.resolve(), args.oblivion.resolve()
    gpu = check(binary, data, root / "gpu", False, args.compare)
    if args.compare:
        cpu = check(binary, data, root / "cpu", True, True)
        for phase, (left, right) in enumerate(zip(gpu, cpu)):
            error = statistics.mean(abs(x - y) for u, v in zip(left, right) for x, y in zip(u, v))
            print(f"Phase {phase} GPU/CPU mean channel difference {error:.2f}", flush=True)
            if error > 5:
                raise SystemExit(f"CPU and GPU preview differ by {error:.2f} levels. See {root}")
