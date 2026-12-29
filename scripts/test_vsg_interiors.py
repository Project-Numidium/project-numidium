'''Render real interiors and verify Vulkan readback and resize in disposable profiles.'''

import argparse
import math
import os
from pathlib import Path
import re
import statistics
import struct
import subprocess
import tempfile

from test_oblivion_title import ARCHIVES


def read_frame(capture):
    bmp = capture.read_bytes()
    offset, = struct.unpack_from("<I", bmp, 10)
    w, h, _, bits = struct.unpack_from("<iiHH", bmp, 18)
    if bmp[:2] != b"BM" or w <= 0 or not h or bits not in (24, 32):
        raise SystemExit(f"Unexpected screenshot header in {capture}")
    stride = (w * bits + 31) // 32 * 4
    if len(bmp) < offset + stride * abs(h):
        raise SystemExit(f"Truncated screenshot in {capture}")
    if bits == 32 and any(a != 255 for a in bmp[offset + 3:offset + stride * abs(h):4]):
        raise SystemExit(f"Unexpected transparency in {capture}")

    def rgb(x, y):
        row = h - 1 - y if h > 0 else y
        i = offset + row * stride + x * (bits // 8)
        return bmp[i:i + 3][::-1]

    return w, abs(h), rgb


def render(root, binary, data, master, archives, cell, width, camera=None, clustered=False):
    profile = root / ((master if camera else master + "-start") + ("-clustered" if clustered else ""))
    profile.mkdir()
    (profile / "numidium.cfg").write_text(
        f'user-data="{profile.as_posix()}/userdata"\nresources="{(binary.parent / "resources").as_posix()}"\n'
        f'data="{data.as_posix()}"\ncontent={master}.esm\n'
        + "".join(f"fallback-archive={name}.bsa\n" for name in archives if (data / f"{name}.bsa").exists()),
        encoding="utf-8")
    (profile / "settings.cfg").write_text(
        f"[Video]\nresolution x = {width}\nresolution y = 720\nwindow maximized = false\n"
        f"[Shaders]\nmax lights = 64\nclustered lighting = {str(clustered).lower()}\n", encoding="utf-8")
    args = [binary, "--replace=config", "--config", profile, "--renderer=vulkan", "--start", cell, "--vsg-smoke-test"]
    if camera:
        args.append(f"--vsg-camera={camera}")
    log = profile / "client.log"
    with log.open("w", encoding="utf-8") as output:
        result = subprocess.run(args, cwd=profile, env={**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE"},
                                stdout=output, stderr=subprocess.STDOUT, timeout=90)
    text = log.read_text(encoding="utf-8", errors="replace")
    markers = ("VSG camera:", "VSG resize:", "VSG smoke test passed", "Quitting peacefully")
    stats = re.search(r"VSG scene: (\d+) instances, (\d+) models, (\d+) unique triangles, (\d+) textures", text)
    if (result.returncode or not stats or min(map(int, stats.groups())) == 0 or " E] " in text
            or not re.search(r"[1-9]\d* active lights", text) or any(marker not in text for marker in markers)):
        raise SystemExit(f"Rendering failed ({result.returncode}). See {log}")

    if clustered and "VSG clustered lighting:" not in text:
        raise SystemExit(f"Clustered shading had fewer than two visible lights in {log}")
    pose = re.search(r"VSG camera: (.+)", text)
    actual = [float(n) for n in pose.group(1).split(",")]
    expected = [float(n) for n in camera.split(",")] if camera else [568, -54, 11, 1.32921, 0, 65]
    # The session marker precedes spawn placement and integer network coordinates.
    if len(actual) != 6 or any(not math.isclose(a, b, abs_tol=1.0 if not camera and i < 3 else 0.001)
                               for i, (a, b) in enumerate(zip(actual, expected))):
        raise SystemExit(f"Unexpected camera {actual} in {log}")

    # A successful present can still contain only the clear color or a black frame.
    capture = profile / "userdata/screenshots/vsg-interior.bmp"
    w, h, rgb = read_frame(capture)
    colors = {rgb(x, y) for y in range(0, h, 5) for x in range(0, w, 5)}
    if len(colors) < 128:
        raise SystemExit(f"Insufficient color variation in {capture}")
    if clustered:
        ref_width, ref_height, reference = read_frame(root / master / "userdata/screenshots/vsg-interior.bmp")
        if (w, h) != (ref_width, ref_height):
            raise SystemExit("Viewport changed between lighting modes")
        error = statistics.mean(abs(a - b) for y in range(0, h, 4) for x in range(0, w, 4)
                                for a, b in zip(reference(x, y), rgb(x, y)))
        print(master, "clustered vs forward mean absolute RGB difference", round(error, 3))
        if error > 3:
            raise SystemExit(f"Clustered lighting differs from the forward reference in {capture}")
    print(master, stats.group(), len(colors), "sampled colors", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--oblivion", type=Path, required=True, help="Oblivion Data folder")
    parser.add_argument("--morrowind", type=Path, required=True, help="Morrowind Data Files folder")
    parser.add_argument("--check-clustered", action="store_true")
    args = parser.parse_args()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="vsg-interiors-", dir=scratch))
    print(output, flush=True)
    # Exercise the Luau start policy, then compare the same two fixed poses.
    binary = args.numidium.resolve()
    archives = [f"Oblivion - {name}" for name in ARCHIVES]
    render(output, binary, args.oblivion.resolve(), "Oblivion", archives, "ImperialDungeon01", 960)
    for clustered in ([False, True] if args.check_clustered else [False]):
        render(output, binary, args.oblivion.resolve(), "Oblivion", archives, "ImperialDungeon01", 960,
               "568,-54,11,1.32921,0,65", clustered=clustered)
        render(output, binary, args.morrowind.resolve(), "Morrowind",
               ["Morrowind", "Tribunal", "Bloodmoon"], "Balmora, Guild of Mages", 1280,
               "-466.951820,-337.685780,-124.004655,0,0,60", clustered=clustered)
