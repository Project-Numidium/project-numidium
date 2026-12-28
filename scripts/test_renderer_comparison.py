'''Compare the two client renderers on the same machine. Requires Pillow and psutil.'''

import argparse
import json
import math
from pathlib import Path
import platform
import re
import statistics
import subprocess
import tempfile
import time

from PIL import Image, ImageChops, ImageStat
import psutil

from test_render_baseline import SCENES, capture


def monitor(command, profile, env, renderer):
    # Never profile the GL compatibility camera as the Vulkan device.
    if renderer == "opengl":
        env["NUMIDIUM_OSG_STATS_LIST"] += ";gpu"
    env.pop("NUMIDIUM_VSG_SERIAL_VIEWS", None)
    path = profile / "client.log"
    start = time.monotonic()
    samples = []
    with path.open("wb") as output, path.open("rb") as reader:
        with subprocess.Popen(command, cwd=profile, env=env, stdout=output, stderr=subprocess.STDOUT) as process:
            try:
                client = psutil.Process(process.pid)
                pending = b""
                markers = {}
                while process.poll() is None:
                    elapsed = time.monotonic() - start
                    if elapsed > 150:
                        raise subprocess.TimeoutExpired(command, 150)
                    try:
                        with client.oneshot():
                            cpu = client.cpu_times()
                            rss = client.memory_info().rss
                    except psutil.NoSuchProcess:
                        break
                    samples.append((elapsed, cpu.user + cpu.system, rss))
                    pending += reader.read()
                    lines = pending.split(b"\n")
                    pending = lines.pop()
                    for line in lines:
                        for tag in (b"ENTERED", b"SAMPLE_BEGIN", b"SAMPLE_END"):
                            if b"BASELINE_" + tag in line:
                                markers[tag] = len(samples) - 1
                    time.sleep(0.01)
                process.wait(timeout=5)
            finally:
                if process.poll() is None:
                    process.kill()
                    process.wait()
    text = path.read_text(encoding="utf-8", errors="replace")
    result = subprocess.CompletedProcess(command, process.returncode, text)
    result.check_returncode()
    if len(markers) != 3 or not markers[b"ENTERED"] < markers[b"SAMPLE_BEGIN"] < markers[b"SAMPLE_END"]:
        raise SystemExit(f"Could not time the gameplay window in {path}")
    start_index, end_index = markers[b"SAMPLE_BEGIN"], markers[b"SAMPLE_END"]
    # Includes all client and embedded server threads. Process CPU time can exceed elapsed time.
    metrics = {
        "world_entered_s": samples[markers[b"ENTERED"]][0],
        "peak_resident_mib": max(row[2] for row in samples) / 1048576,
        "steady_resident_mib": statistics.median(row[2] for row in samples[start_index:end_index]) / 1048576,
        "process_cpu_ms_per_frame": (samples[end_index][1] - samples[start_index][1]) * 1000 / 300,
    }
    (profile / "process.json").write_text(json.dumps(metrics, indent=2), encoding="utf-8")
    return result


def measure(binary, data, folder, name, renderer, effects):
    profile = folder / renderer / name
    metrics = capture(binary, data, profile, name, SCENES[name], renderer=renderer,
                      visibility="hierarchical" if renderer == "vulkan" else None,
                      effects=effects, capture_frame=False, monitor=monitor)
    metrics.update(json.loads((profile / "process.json").read_text(encoding="utf-8")))
    log = (profile / "client.log").read_text(encoding="utf-8")
    if renderer == "vulkan":
        device = re.search(r"VSG device: (.*)", log)
        metrics["device"] = device[1] if device else None
        metrics["gpu_ms"] = metrics["last_window_ms"]["gpu"]
    else:
        if "VSG client UI ready" in log:
            raise SystemExit(f"Wrong renderer in {profile}")
        stats = (profile / "stats.txt").read_text(encoding="utf-8")
        # Exclude the snapshot and shutdown tail. Keep the last warm 120 samples.
        values = re.findall(r"GPU draw time taken\s+([0-9.eE+-]+)", stats)
        window = [float(v) * 1000 for v in values[-150:-30]]
        metrics["gpu_ms"] = statistics.mean(window) if len(window) == 120 else None
    return metrics


def compare_images(folder, name):
    images = []
    for renderer in ("opengl", "vulkan"):
        with Image.open(folder / renderer / f"{name}.jpg") as preview:
            image = preview.convert("RGB")
        if max(ImageStat.Stat(image).stddev) < 1:
            raise SystemExit(f"Blank {renderer} preview in {folder}")
        images.append(image)
    reference, candidate = images
    if reference.size != candidate.size:
        raise SystemExit(f"Preview size mismatch in {folder}")
    difference = ImageChops.difference(reference, candidate)
    w, h = reference.size
    comparison = Image.new("RGB", (3 * w, h))
    for i, image in enumerate((reference, candidate, difference)):
        comparison.paste(image, (i * w, 0))
    comparison.save(folder / f"{name}-comparison.png")
    return {"preview_dimensions": [w, h], "rgb_mean_absolute_error": statistics.mean(ImageStat.Stat(difference).mean),
            "mean_luma": [ImageStat.Stat(image.convert("L")).mean[0] for image in images]}


def compare(binary, data, output, names, repeats, reference):
    result = {"platform": platform.platform(), "client": str(binary), "reference": str(reference), "runs": []}
    for repeat in range(repeats):
        for effects in (False, True):
            folder = output / f"{repeat + 1}-{'effects' if effects else 'default'}"
            for index, name in enumerate(names):
                print(folder, name, flush=True)
                order = ["opengl", "vulkan"]
                if (repeat + index + effects) % 2:
                    order.reverse()
                runs = {api: measure(reference if api == "opengl" else binary, data, folder, name, api, effects)
                        for api in order}
                gl, vk = runs["opengl"], runs["vulkan"]
                if not all(math.isclose(a, b, abs_tol=0.001, rel_tol=0)
                           for a, b in zip(gl["camera"], vk["camera"])):
                    raise SystemExit(f"Camera mismatch in {folder} for {name}")
                images = compare_images(folder, name)
                record = {"scene": name, "repeat": repeat + 1, "effects": effects, **runs, **images}
                result["runs"].append(record)
                (output / "comparison.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
                print(name, images, flush=True)
                for api in order:
                    if runs[api]["gpu_ms"] is None or runs[api]["gpu_ms"] < 0:
                        print(f"GPU timestamps unavailable for {api}", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--reference", type=Path, required=True, help="Preserved OpenGL client executable")
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--scene", choices=SCENES)
    parser.add_argument("--repeats", type=int, default=1)
    args = parser.parse_args()
    if args.repeats < 1:
        parser.error("--repeats must be positive")
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="renderer-comparison-", dir=scratch))
    print(output, flush=True)
    compare(args.numidium.resolve(), args.data.resolve(), output,
            [args.scene] if args.scene else list(SCENES), args.repeats, args.reference.resolve())
