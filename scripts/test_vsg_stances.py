"""Exercise Oblivion pointer and ready controls, view changes and pose transitions."""

import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

from test_oblivion_scene import finish_creation, prepare
from test_vsg_interiors import read_frame


# Substitute input events in the isolated profile. The production movement request,
# scene, replicated actor, appearance policy and animation sampler stay in use.
EVENTS = """
local elapsed = 0
local previous = -1
local toggle = false
local function signal()
    return {Connect = function(self, callback) self.Fire = callback end}
end
local events = {PointerDown = signal(), PointerUp = signal(), FocusLost = signal()}
local Actions = {
    GetValue = function() return 0 end,
    IsPressed = function() return false end,
    WasPressed = function(_, action) return action == 'ToggleWeapon' and toggle end,
}
local function step(dt)
    elapsed += dt
    local phase = math.floor(elapsed / 1.1)
    toggle = false
    if phase == previous then
        return
    end
    print('POSE_STEP', phase)
    previous = phase
    toggle = phase == 1 or phase == 4 or phase == 5
    if phase == 4 or phase == 7 then
        events.PointerDown.Fire({ButtonName = 'Middle'})
    end
    if phase == 2 or phase == 6 then
        events.PointerDown.Fire({ButtonName = 'Right'})
    elseif phase == 3 or phase == 7 then
        events.PointerUp.Fire({ButtonName = 'Right'})
    end
end
"""


def check(binary, data, profile):
    prepare(binary, data, profile, skip_menu=True, travel=True)
    finish_creation(profile)
    controls = profile / "resources/vfs/scripts/numidium-v2/oblivion/player_controls.lua"
    script = controls.read_text(encoding="utf-8")
    script = script.replace("local Actions = Services.InputActionService", EVENTS)
    script = script.replace("local input = Services.UserInputService", "local input = events")
    script = script.replace("    if self.ToggleView or", "    step(state.DeltaTime)\n    if self.ToggleView or")
    controls.write_text(script, encoding="utf-8")

    frames = ",".join(str(i) for i in range(10, 1250, 10))
    env = {**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE", "NUMIDIUM_VSG_CAPTURE_FRAMES": frames,
           "NUMIDIUM_VSG_CAPTURE_WORLD_ONLY": "1"}
    log = profile / "client.log"
    with log.open("w", encoding="utf-8") as output:
        result = subprocess.run([binary, "--replace=config", "--config", profile, "--skip-menu"],
                                env=env, cwd=profile, stdout=output, stderr=subprocess.STDOUT, timeout=90)
    text = log.read_text(encoding="utf-8", errors="replace")
    sections = re.split(r"POSE_STEP\s+\d+", text)[1:]
    if result.returncode or len(sections) < 7 or " E] " in text or "Missing actor attachment" in text:
        raise SystemExit(f"Failed to run stance sequence. See {log}")

    def pixels(section):
        captures = re.findall(r"VSG captured UI frame (\d+)", section)
        if not captures:
            raise SystemExit(f"Missing pose capture. See {log}")
        frame = captures[len(captures) // 2]
        w, h, rgb = read_frame(profile / "userdata/screenshots" / f"vsg-ui-{frame}.bmp")
        return [rgb(x, y) for y in range(h // 2, h, 3) for x in range(w // 5, 4 * w // 5, 3)]

    def difference(a, b):
        return sum(max(abs(c - d) for c, d in zip(x, y)) > 24 for x, y in zip(a, b)) / len(a)

    empty, ready, block, released, third, raised, guard = map(pixels, sections[:7])
    if (difference(empty, ready) < .05 or difference(ready, block) < .08
            or difference(ready, released) >= difference(block, released)
            or difference(third, empty) < .1 or difference(third, raised) < .005
            or difference(raised, guard) < .005):
        raise SystemExit(f"Missing or stuck first/third person pose. See {log}")
    print("Vulkan first and third person stance transitions passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--oblivion", type=Path, required=True)
    args = parser.parse_args()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="vsg-stances-", dir=scratch))
    print(folder, flush=True)
    check(args.numidium.resolve(), args.oblivion.resolve(), folder)
