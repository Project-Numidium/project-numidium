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
local phase = 0
local changed = false
local Actions = {
    RegisterAction = function(_, id, key, button)
        local input = Services.InputActionService
        input:RegisterAction(id, key, button)
        assert(input:GetActionBinding(id, 'Controller') == button)
        input:SetActionBinding(id, 'KeyboardMouse', 'Key:F10')
        assert(input:GetActionBinding(id, 'KeyboardMouse') == 'Key:F10')
        input:SetActionBinding(id, 'KeyboardMouse', nil)
        assert(input:GetActionBinding(id, 'KeyboardMouse') == key)
    end,
    GetValue = function() return 0 end,
    IsPressed = function(_, action) return action == 'Oblivion.Block' and (phase == 2 or phase == 6) end,
    WasPressed = function(_, action)
        if action == 'Oblivion.View' then return changed and (phase == 4 or phase == 7) end
        return action == 'Oblivion.Ready' and toggle
    end,
}
local function step(dt)
    elapsed += dt
    phase = math.floor(elapsed / 1.1)
    changed = previous ~= phase
    toggle = false
    if phase == previous then
        return
    end
    print('POSE_STEP', phase)
    previous = phase
    toggle = phase == 1 or phase == 4 or phase == 5
end
"""


def check(binary, data, profile):
    prepare(binary, data, profile, skip_menu=True, travel=True)
    finish_creation(profile)
    bindings = profile / "userdata/action-bindings.txt"
    bindings.parent.mkdir(exist_ok=True)
    sentinel = '"OtherGame.Action" "Key:H" "Button:east"'
    bindings.write_text(sentinel + "\n", encoding="utf-8")
    controls = profile / "resources/vfs/scripts/numidium-v2/oblivion/player_controls.lua"
    script = controls.read_text(encoding="utf-8")
    script = script.replace("local Actions = Services.InputActionService", EVENTS)
    script = script.replace("    local ready =", "    step(state.DeltaTime)\n    local ready =")
    controls.write_text(script, encoding="utf-8")

    frames = ",".join(str(i) for i in range(10, 1250, 10))
    env = {**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE", "NUMIDIUM_VSG_CAPTURE_FRAMES": frames,
           "NUMIDIUM_VSG_CAPTURE_WORLD_ONLY": "1"}
    log = profile / "client.log"
    with log.open("w", encoding="utf-8") as output:
        result = subprocess.run([binary, "--replace=config", "--config", profile, "--skip-menu"],
                                env=env, cwd=profile, stdout=output, stderr=subprocess.STDOUT, timeout=90)
    text = log.read_text(encoding="utf-8", errors="replace")
    saved = bindings.read_text(encoding="utf-8")
    if sentinel not in saved or '"Oblivion.Ready" "Key:F" "Button:west"' not in saved:
        raise SystemExit(f"Failed to persist independent game bindings. See {log}")
    sections = re.split(r"POSE_STEP\s+\d+", text)[1:]
    if result.returncode or len(sections) < 7 or " E] " in text or "Missing actor attachment" in text:
        raise SystemExit(f"Failed to run stance sequence. See {log}")

    def pixels(section):
        captures = re.findall(r"VSG captured UI frame (\d+)", section)
        if not captures:
            raise SystemExit(f"Missing pose capture. See {log}")
        frame = captures[3 * len(captures) // 4]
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
