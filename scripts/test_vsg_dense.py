"""Profile dense city and foliage sweeps with stock Morrowind assets in disposable profiles."""

import argparse
import json
import os
from pathlib import Path
import re
import statistics
import subprocess
import tempfile

from test_render_baseline import prepare, SCENES


CELLS = {"balmora": "Esm3ExteriorCell:-3:-2", "seyda": SCENES["seyda"]}
SWEEP = """
        frame += 1
        local camera = Services.CameraService.CurrentCamera
        camera.Pitch = 0.08
        camera.Yaw = (frame % 120) * math.pi / 60

        if frame == 240 then
            print('START_SWEEP', camera.Position)
        elseif frame > 240 and frame <= 720 then
            table.insert(samples, string.format('%.4f', dt * 1000))
        elseif frame == 721 then
            for start = 1, #samples, 30 do
                print('FRAME_INTERVALS ' .. table.concat(samples, ',', start, start + 29))
            end
            Services.MenuService.Quit()
        end
    end)
end)
"""
SETTINGS = """[Camera]
viewing distance = 30484
[Terrain]
distant terrain = true
object paging = true
object paging active grid = true
object paging min size = 0.016
[Water]
shader = true
refraction = true
reflection detail = 2
rtt size = 512
[Shadows]
enable shadows = true
actor shadows = true
player shadows = true
terrain shadows = true
object shadows = true
number of shadow maps = 3
shadow map resolution = 1024
maximum shadow map distance = 8195
"""
VARIANTS = {
    "normal": (),
    "direct": ("NUMIDIUM_VSG_DIRECT_PAGES",),
    "frustum": ("NUMIDIUM_VSG_NO_OCCLUSION",),
    "bound": ("NUMIDIUM_VSG_BOUND_MATERIALS",),
    "reference": ("NUMIDIUM_VSG_UNCACHED_SHADOWS", "NUMIDIUM_VSG_FULL_REFLECTION", "NUMIDIUM_VSG_BOUND_MATERIALS"),
}


def summarize(text):
    _, marker, sweep = text.partition("START_SWEEP")
    intervals = [float(v) for row in re.findall(r"FRAME_INTERVALS ([\d.,]+)", sweep) for v in row.split(",")]
    blocks = [dict(field.split("=") for field in line.split())
              for line in re.findall(r"VSG mean ms \(120 frames\) (.*)", sweep)]
    if not marker or len(intervals) != 480 or len(blocks) < 3 or "Quitting peacefully" not in sweep or " E] " in text:
        raise ValueError("Incomplete sweep")
    # The profiler's window can straddle warm-up. Use only complete blocks in the rotation.
    metrics = {"median": statistics.median(intervals), "p95": sorted(intervals)[455], "peak": max(intervals)}
    stages = ("gpuPrepare", "gpuShadows", "gpuReflection", "gpuMain")
    for key in ("scene", "record+submit", "gpu", *stages):
        metrics[key] = statistics.mean(float(block[key]) for block in blocks[-3:])
    if metrics["gpu"] < 0 or abs(sum(metrics[key] for key in stages) - metrics["gpu"]) > 0.01:
        raise ValueError("Missing or inconsistent Vulkan timestamps")
    return {key: round(value, 4) for key, value in metrics.items()}


def run(binary, data, profile, scene, variant):
    profile.mkdir()
    # The exterior fixture pins the weather and seed for all exterior cells.
    entry = prepare(binary, data, profile, "seyda", CELLS[scene], "vulkan")
    source = entry.read_text(encoding="utf-8")
    entry.write_text(source[:source.index("        frame += 1")] + SWEEP, encoding="utf-8")
    settings = profile / "settings.cfg"
    video = settings.read_text(encoding="utf-8").replace("1280", "1920").replace("720", "1009")
    settings.write_text(video + SETTINGS, encoding="utf-8")
    env = dict(os.environ, NUMIDIUM_DEBUG_LEVEL="VERBOSE", NUMIDIUM_VSG_PROFILE="1",
               TEMP=str(profile), TMP=str(profile))
    for keys in VARIANTS.values():
        for key in keys:
            env.pop(key, None)
    for key in VARIANTS[variant]:
        env[key] = "1"
    log = profile / "client.log"
    with log.open("w", encoding="utf-8") as output:
        subprocess.run([binary, "--replace=config", "--config", profile], cwd=profile, env=env,
                       stdout=output, stderr=subprocess.STDOUT, timeout=120, check=True)
    return summarize(log.read_text(encoding="utf-8", errors="replace"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--scene", choices=CELLS, nargs="+", default=list(CELLS))
    parser.add_argument("--variant", choices=VARIANTS, nargs="+", default=["normal"])
    args = parser.parse_args()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="vsg-dense-", dir=scratch))
    print(folder, flush=True)
    results = {}
    for name in args.scene:
        for mode in args.variant:
            label = f"{name}-{mode}"
            results[label] = run(args.numidium.resolve(), args.data.resolve(), folder / label, name, mode)
            print(label, results[label], flush=True)
            (folder / "metrics.json").write_text(json.dumps(results, indent=2), encoding="utf-8")
