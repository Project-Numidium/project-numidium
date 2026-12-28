'''Check replicated visibility and Jolt wireframes in the live Vulkan prison.'''

import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

from test_oblivion_scene import prepare
from test_vsg_interiors import read_frame


SERVER = '''
local Services = Numidium.Services
local elapsed = 0
local hidden = false

Services.RunService.Heartbeat:Connect(function(dt)
    if not Services.PlayerService:GetPlayers()[1] then
        return
    end

    elapsed += dt
    local disable = elapsed >= 1.5 and elapsed < 3.5

    if hidden ~= disable then
        hidden = disable
        for id = 0x1fc0f, 0x1fc12 do
            local bone = assert(Services.WorldService:GetObjectById(tostring(id)))
            bone:SetAttribute('Disabled', disable, true)
        end
        print(if disable then 'HIDE_BONES' else 'SHOW_BONES')
    end
end)
'''


def check(binary, data, profile):
    prepare(binary, data, profile, skip_menu=True, travel=True, renderer="vulkan")
    (profile / "data/visibility.nscripts").write_text("SERVER: visibility.v2.lua\n", encoding="utf-8")
    (profile / "data/visibility.v2.lua").write_text(SERVER, encoding="utf-8")
    with (profile / "numidium.cfg").open("a", encoding="utf-8") as config:
        config.write("content=visibility.nscripts\n")
    frames = ",".join(str(i) for i in range(30, 840, 24))
    env = {**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE", "NUMIDIUM_DEBUG_COLLISION": "1",
           "NUMIDIUM_VSG_CAPTURE_WORLD_ONLY": "1", "NUMIDIUM_VSG_CAPTURE_FRAMES": frames}
    log = profile / "client.log"
    with log.open("w", encoding="utf-8") as output:
        result = subprocess.run([binary, "--replace=config", "--config", profile, "--skip-menu"],
                                env=env, cwd=profile, stdout=output, stderr=subprocess.STDOUT, timeout=90)
    text = log.read_text(encoding="utf-8", errors="replace")
    markers = ("VSG client scene: live interior", "VSG collision edges:", "HIDE_BONES", "SHOW_BONES",
               "VSG placement 547397 bound 28 shapes to 28 rigid poses", "SKIP_MENU_PASSED")
    if result.returncode or " E] " in text or any(marker not in text for marker in markers):
        raise SystemExit(f"Live interior test failed. See {log}")

    def sample(section):
        captures = re.findall(r"VSG captured UI frame (\d+)", section)
        if not captures:
            raise SystemExit(f"No gameplay frames. See {log}")
        path = profile / "userdata/screenshots" / f"vsg-ui-{captures[len(captures) // 2]}.bmp"
        w, h, rgb = read_frame(path)
        # The fixed opening camera looks down at the skull and bones below the window.
        return [rgb(x, y) for y in range(h * 68 // 100, h * 89 // 100)
                for x in range(w // 4, w * 3 // 5)]

    def wire(pixel):
        return pixel[0] > 245 and pixel[1] > 190 and pixel[2] < 150

    def difference(a, b):
        return max(abs(x - y) for x, y in zip(a, b))

    initial, rest = text.split("VSG collision edges:", 1)[1].split("HIDE_BONES", 1)
    hidden, restored = rest.split("SHOW_BONES", 1)
    samples = [sample(section) for section in (initial, hidden, restored)]
    counts = [sum(map(wire, pixels)) for pixels in samples]
    if min(counts[0], counts[2]) <= counts[1] + 50:
        raise SystemExit(f"Collision coverage did not follow visibility changes {counts}. See {log}")
    # Check the model separately. A disappearing debug outline alone cannot pass this test.
    changed = sum(1 for a, b, c in zip(*samples) if not any(map(wire, (a, b, c)))
                  and difference(a, b) > 8 and difference(a, c) < 4)
    if changed < 100:
        raise SystemExit(f"Only {changed} model pixels changed and returned. See {log}")
    print("Vulkan collision overlay passed", counts, changed, "restored model pixels")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--oblivion", type=Path, required=True)
    args = parser.parse_args()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="vsg-dynamic-", dir=scratch))
    print(folder, flush=True)
    check(args.numidium.resolve(), args.oblivion.resolve(), folder)
