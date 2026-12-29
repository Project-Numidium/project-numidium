'''Run the real Luau menus and world UI on the Vulkan client in disposable profiles.'''

import argparse
import os
import re
from pathlib import Path
import tempfile

from test_inventory_ui import run_game
from test_oblivion_scene import run as run_scene
from test_oblivion_title import run_title
from test_vsg_interiors import read_frame


# Capture at intervals because the number of frames during loading depends on the machine.
FRAMES = {
    "title": "55,220,650,1100,1650,2200",
    "scene": "85,135,205,280,350,460",
    "singleplayer": "65,290,580,700,900,1100",
    "pause": "95,135,180,245",
    "preview": "150,240,330,420",
    "equipment": "135,200,245,330,410",
}


def check_frames(profile, case):
    log = (profile / "numidium.log").read_text(encoding="utf-8", errors="replace")
    expected = ["VSG client UI ready", "VSG UI:", "Quitting peacefully"]
    if case != "title":
        expected.append("VSG client scene: live interior")
    if case == "scene":
        expected.append("VSG placement 547397 bound 28 shapes to 28 rigid poses")
        travel = (profile / "travel/client.log").read_text(encoding="utf-8", errors="replace")
        if travel.count("VSG client scene: live interior") != 3 or "VSG interior: ImperialDungeon02," not in travel:
            raise SystemExit(f"Vulkan did not follow both cell changes in {profile}")
    if case in ("title", "scene", "singleplayer"):
        expected.append("VSG UI dynamic image:")
    if case in ("preview", "equipment"):
        expected.append("VSG actor preview:")
        preview = log.partition("VSG actor preview:")[2]
        if not re.search(r"VSG actor parts: [1-9]\d* skins, [1-9]\d* rigid, [1-9]\d* morphs", preview):
            raise SystemExit(f"Missing skin, rigid equipment or face morph in {profile}")
        if "RigGeometry did not find bone" in log:
            raise SystemExit(f"Unbound stock animation joint in {profile}")
    for marker in expected:
        if marker not in log:
            raise SystemExit(f"Missing {marker} in {profile}")

    samples = set()
    clipped = False
    actor_visible = False
    for file in (profile / "userdata/screenshots").glob("vsg-ui-*.bmp"):
        w, h, rgb = read_frame(file)
        sample = tuple(rgb(x, y) for y in range(0, h, 12) for x in range(0, w, 12))
        if len(set(sample)) > 32:
            samples.add(sample)
        if case == "preview":
            # Check the figure inside the inventory box, away from text and borders.
            actor_visible |= sum(max(rgb(x, y)) > 65 for x in range(55, 86)
                                 for y in range(422, 509)) > 150
            # 24x16 logical pixels at (8, 8), clipped before the 1.25 scale.
            magenta = bytes((255, 0, 255))
            inside = ((10, 10), (39, 29), (25, 20))
            outside = ((9, 10), (10, 9), (40, 20), (25, 30))
            clipped |= (all(rgb(x, y) == magenta for x, y in inside)
                        and all(rgb(x, y) != magenta for x, y in outside))

    if case == "preview" and not actor_visible:
        raise SystemExit(f"Blank inventory actor in {profile}")
    if case == "preview" and not clipped:
        raise SystemExit(f"Clipping or scale mismatch in {profile}")
    if len(samples) < (2 if case in ("title", "scene", "singleplayer") else 1):
        raise SystemExit(f"Missing, blank or frozen frames in {profile}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--oblivion", type=Path, required=True, help="Oblivion Data directory")
    parser.add_argument("--morrowind", type=Path, required=True, help="Morrowind Data Files directory")
    parser.add_argument("--case", choices=FRAMES, action="append")
    args = parser.parse_args()
    binary = args.numidium.resolve()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="vsg-ui-", dir=scratch))
    print(output, flush=True)
    os.environ["NUMIDIUM_DEBUG_LEVEL"] = "VERBOSE"
    for case in args.case or FRAMES:
        profile = output / case
        profile.mkdir()
        os.environ["NUMIDIUM_VSG_CAPTURE_FRAMES"] = FRAMES[case]
        if case == "title":
            run_title(binary, args.oblivion.resolve(), profile, renderer="vulkan")
        elif case == "scene":
            run_scene(binary, args.oblivion.resolve(), profile, renderer="vulkan", scale=1.25)
        else:
            run_game(binary, args.morrowind.resolve(), profile, case, renderer="vulkan",
                     scale=1.25 if case == "preview" else 1.0)
        check_frames(profile, case)
        print(f"Vulkan {case} passed", flush=True)
