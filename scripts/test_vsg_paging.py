"""Compare direct and batched exterior rendering at fixed camera angles with stock assets."""

import argparse
import os
from pathlib import Path
import re
import statistics
import subprocess
import tempfile

from test_render_baseline import prepare, SCENES
from test_vsg_interiors import read_frame


# Use the same seeded world and weather as test_render_baseline. Hold each
# angle for readback before the continuous sweep so captures do not skew it.
CLIENT = """
        local camera = Services.CameraService.CurrentCamera
        -- Exercise hidden water and a steep view before settling at the reference angle.
        camera.Pitch = if frame <= 10 then -1.45 elseif frame <= 20 then 1.45 else 0.18
        if frame <= 180 then
            camera.Yaw = math.floor((frame - 1) / 45) * math.pi / 2
        else
            camera.Yaw = (frame - 181) * math.pi / 60
        end
"""
CAPTURES = (40, 85, 130, 175)


def run(binary, data, profile, direct=False, occlusion=True, bound=False, require_indexed=False):
    profile.mkdir()
    entry = prepare(binary, data, profile, "seyda", SCENES["seyda"], "vulkan")
    source = entry.read_text(encoding="utf-8")
    marker = "        frame += 1\n"
    assert source.count(marker) == 1
    entry.write_text(source.replace(marker, marker + CLIENT), encoding="utf-8")
    with (profile / "settings.cfg").open("a", encoding="utf-8") as settings:
        settings.write("[Camera]\nviewing distance = 30484\n[Terrain]\ndistant terrain = true\n"
                       "object paging = true\nobject paging active grid = true\n"
                       "[Water]\nshader = true\nrefraction = true\nreflection detail = 2\n"
                       "[Shadows]\nenable shadows = true\nobject shadows = true\nterrain shadows = true\n")

    env = dict(os.environ, NUMIDIUM_DEBUG_LEVEL="VERBOSE", NUMIDIUM_VSG_PROFILE="1",
               NUMIDIUM_VSG_CAPTURE_WORLD_ONLY="1", NUMIDIUM_VSG_CAPTURE_FRAMES=",".join(map(str, CAPTURES)))
    env.pop("NUMIDIUM_VSG_DIRECT_PAGES", None)
    env.pop("NUMIDIUM_VSG_NO_OCCLUSION", None)
    env["NUMIDIUM_VSG_OCCLUSION_STATS"] = "1"
    if not occlusion:
        env["NUMIDIUM_VSG_NO_OCCLUSION"] = "1"
    for key in ("NUMIDIUM_VSG_UNCACHED_SHADOWS", "NUMIDIUM_VSG_FULL_REFLECTION", "NUMIDIUM_VSG_BOUND_MATERIALS"):
        env.pop(key, None)
    if bound:
        env["NUMIDIUM_VSG_BOUND_MATERIALS"] = "1"
    if direct:
        env["NUMIDIUM_VSG_UNCACHED_SHADOWS"] = "1"
        env["NUMIDIUM_VSG_FULL_REFLECTION"] = "1"
        env["NUMIDIUM_VSG_DIRECT_PAGES"] = "1"
    log = profile / "client.log"
    with log.open("w", encoding="utf-8") as out:
        subprocess.run([binary, "--replace=config", "--config", profile], cwd=profile, env=env,
                       stdout=out, stderr=subprocess.STDOUT, timeout=120, check=True)
    text = log.read_text(encoding="utf-8", errors="replace")
    if " E] " in text or "Quitting peacefully" not in text or "VSG paged parts:" not in text:
        raise SystemExit(f"Exterior run failed in {log}")
    batches = re.findall(r"(\d+) indirect batches, \d+ occluder triangles, ([1-9]\d*) page bounds, (\d+) draw groups", text)
    if (direct and batches) or (not direct and not any(int(n) > int(g) for n, _, g in batches)):
        raise SystemExit(f"Unexpected page grouping in {log}. "
                         "The comparison requires multiDrawIndirect and drawIndirectFirstInstance")
    terrain = re.findall(r"(\d+) new terrain layers in (\d+) passes", text)
    if not any(int(layers) > int(passes) > 0 for layers, passes in terrain):
        raise SystemExit(f"Missing terrain layer batching in {log}")
    indexed = re.findall(r"VSG indexed materials: (\d+) in (\d+) tables", text)
    compact = "VSG compact indirect groups:" in text
    if (direct or bound) and (indexed or compact):
        raise SystemExit(f"Unexpected indexed or compact draws in {log}")
    if require_indexed and not (compact and any(int(n) > int(t) for n, t in indexed)):
        raise SystemExit(f"Missing material tables or compact draws in {log}")
    if not direct:
        if not re.search(r"VSG cached cascades: [1-9]\d* of", text):
            raise SystemExit(f"No cached shadows in {log}")
        mirrors = re.findall(r"VSG mirror: skipped=(\d+) coverage=([\d.]+)", text)
        if not any(int(skipped) and 0 < float(coverage) < 1 for skipped, coverage in mirrors):
            raise SystemExit(f"Missing cropped and skipped reflections in {log}")
    merged = re.findall(r"VSG transparent bin: view=([01]) entries=\d+ ordered=[1-9]\d* drawsMerged=[1-9]\d*", text)
    if (direct and merged) or (not direct and set(merged) != {"0", "1"}):
        raise SystemExit(f"Unexpected transparent batching in {log}")
    rejected = sum(map(int, re.findall(r"VSG paged Hi-Z: rejected=(\d+)", text)))
    if (rejected > 0) != (occlusion and not direct):
        raise SystemExit(f"Unexpected paged Hi-Z rejection count {rejected} in {log}")
    print(profile.name, "paged bounds rejected", rejected)
    intervals = [float(x) for values in re.findall(r"FRAME_INTERVALS ([\d.,]+)", text) for x in values.split(",")]
    if len(intervals) != 300:
        raise SystemExit(f"Missing rotation timing in {log}")
    print(profile.name, "median ms", round(statistics.median(intervals), 2),
          "p95 ms", round(sorted(intervals)[284], 2), flush=True)
    return [read_frame(profile / f"userdata/screenshots/vsg-ui-{i}.bmp") for i in CAPTURES]


def compare(reference, actual):
    views = set()
    for frame, (w, h, before), (width, height, after) in zip(CAPTURES, reference, actual):
        if (width, height) != (w, h):
            raise SystemExit("Viewport changed across runs")
        pixels = [(x, y) for y in range(h // 8, 7 * h // 8, 4) for x in range(w // 8, 7 * w // 8, 4)]
        colors = tuple(after(x, y) for x, y in pixels)
        if len(set(colors)) < 128:
            raise SystemExit(f"Blank frame {frame}")
        views.add(colors)
        # Water animation, moving actors and subpixel edge coverage vary with frame time.
        error = statistics.mean(abs(a - b) for (x, y), c in zip(pixels, colors) for a, b in zip(before(x, y), c))
        print(frame, "mean absolute RGB difference", round(error, 2))
        if error > 6:
            raise SystemExit(f"Page rendering differs from the direct reference in frame {frame}")
    if len(views) != len(CAPTURES):
        raise SystemExit("Repeated camera frames")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True, help="Morrowind Data Files folder")
    parser.add_argument("--check-occlusion", action="store_true", help="Also compare against frustum-only batching")
    parser.add_argument("--check-indexed", action="store_true", help="Require and compare compact draws against bound materials")
    args = parser.parse_args()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="vsg-paging-", dir=scratch))
    print(folder, flush=True)
    binary, data = args.numidium.resolve(), args.data.resolve()
    direct = run(binary, data, folder / "direct", direct=True)
    batched = run(binary, data, folder / "batched", require_indexed=args.check_indexed)
    compare(direct, batched)
    if args.check_indexed:
        compare(run(binary, data, folder / "bound", bound=True), batched)
    if args.check_occlusion:
        compare(run(binary, data, folder / "frustum", occlusion=False), batched)
