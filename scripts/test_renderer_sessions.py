'''Exercise saves and multiplayer with different renderers using disposable profiles.'''

import argparse
import io
import os
from pathlib import Path
import sqlite3
import tempfile

import test_inventory_ui
import test_oblivion_sessions


def check_morrowind(binary, data, profile, first, second, second_binary=None):
    from PIL import Image

    def check_run(step, text):
        (profile / f"{step}.log").write_text(text, encoding="utf-8")
        backend = second if step == "resume" else first
        if ("VSG client UI ready" in text) != (backend == "vulkan"):
            raise SystemExit(f"Expected {backend} for {step} in {profile}")
        if backend == "vulkan" and "VSG client scene: live" not in text:
            raise SystemExit(f"Missing playable Vulkan scene in {profile}")
        if backend == "vulkan":
            if "Unregistered VSG UI target" in text or "VSG local map tile:" not in text:
                raise SystemExit(f"Missing native map target in {profile}")
            if step == "map" and "VSG atlas tile captured" not in text:
                raise SystemExit(f"Missing explored terrain in {profile}")

    # The map fixture checks exploration data in the actual SQLite snapshot on both launches.
    test_inventory_ui.run_game(binary, data, profile, "map", renderer=first, resume_renderer=second,
                               check_run=check_run, second_binary=second_binary)
    # A valid PNG header can still hide a completely transparent Vulkan readback.
    atlas, = (profile / "userdata/maps").glob("*/*.sqlite3")
    with sqlite3.connect(atlas.resolve().as_uri() + "?mode=ro", uri=True) as db:
        png, = db.execute("SELECT png FROM overlay WHERE id=1").fetchone()
    with Image.open(io.BytesIO(png)) as image:
        rgba = image.convert("RGBA")
        region = rgba.getbbox()
        if not region or region == (0, 0, image.width, image.height):
            raise SystemExit(f"Missing or unmasked explored tile in {atlas}")
        if all(low == high for low, high in rgba.crop(region).getextrema()[:3]):
            raise SystemExit(f"Blank explored tile in {atlas}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--morrowind", type=Path)
    parser.add_argument("--oblivion", type=Path)
    parser.add_argument("--reference", type=Path, help="Separate legacy executable for mixed OpenGL/Vulkan sessions")
    parser.add_argument("--first", choices=("opengl", "vulkan"))
    parser.add_argument("--low-latency", action="store_true",
                        help="Measure SDL update to presentation with one Vulkan submission in flight")
    args = parser.parse_args()
    if args.low_latency:
        os.environ.update(NUMIDIUM_VSG_PROFILE="1", NUMIDIUM_VSG_LOW_LATENCY="1")
    if not (args.morrowind or args.oblivion):
        parser.error("Specify at least one game data directory")
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="renderer-sessions-", dir=scratch))
    print(output, flush=True)
    binaries = {"vulkan": args.numidium.resolve()}
    pairs = [("vulkan", "vulkan")]
    if args.reference:
        binaries["opengl"] = args.reference.resolve()
        pairs = [("opengl", "vulkan"), ("vulkan", "opengl")]
    elif args.first == "opengl":
        parser.error("--first opengl requires --reference")
    for first, second in pairs:
        if args.first and args.first != first:
            continue
        for name, data, check in (("morrowind", args.morrowind, check_morrowind),
                                  ("oblivion", args.oblivion, test_oblivion_sessions.shared)):
            if data:
                profile = output / f"{name}-{first}-{second}"
                profile.mkdir()
                print(profile.name, flush=True)
                check(binaries[first], data.resolve(), profile, first, second, second_binary=binaries[second])
                if args.low_latency:
                    windows = [line for path in profile.rglob("*.log")
                               for line in path.read_text(encoding="utf-8", errors="replace").splitlines()
                               if "VSG input to present mean ms:" in line]
                    if not windows or any("max frames in flight=1" not in line for line in windows):
                        raise SystemExit(f"Missing bounded Vulkan presentation timing in {profile}")
                    print(windows[-1], flush=True)
