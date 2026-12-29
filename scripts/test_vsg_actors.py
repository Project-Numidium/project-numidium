'''Exercise native actor rendering with an isolated close-up of the prison escort.'''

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
local Simulation = Services.SimulationService
local Vector3 = Numidium.Vector3
local elapsed = 0
local moved = false
local hidden = false

Services.RunService.Heartbeat:Connect(function(dt)
    if not Services.PlayerService:GetPlayers()[1] then
        return
    end

    elapsed += dt
    local actor = Services.WorldService:GetObjectById(tostring(0x32a18))
    if not actor then
        return
    end

    if not moved then
        moved = Simulation:RelocateActor(actor, Vector3.new(675, -28, -98))
        if moved then
            print('ACTOR_READY', actor.Position)
        end
    end
    Simulation:TurnTowards(actor, Vector3.new(568, -54, 11), dt, 90)
    local disable = elapsed >= 2.5 and elapsed < 4.5
    if hidden ~= disable then
        hidden = disable
        actor:SetAttribute('Disabled', disable, true)
        print(if disable then 'HIDE_ACTOR' else 'SHOW_ACTOR')
    end
end)
'''


def check(binary, data, profile):
    prepare(binary, data, profile, skip_menu=True, travel=True, renderer="vulkan")
    (profile / "data/actor.nscripts").write_text("SERVER: actor.v2.lua\n", encoding="utf-8")
    (profile / "data/actor.v2.lua").write_text(SERVER, encoding="utf-8")
    with (profile / "numidium.cfg").open("a", encoding="utf-8") as config:
        config.write("content=actor.nscripts\n")
    frames = ",".join(str(i) for i in range(30, 840, 24))
    env = {**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE",
           "NUMIDIUM_VSG_CAPTURE_WORLD_ONLY": "1", "NUMIDIUM_VSG_CAPTURE_FRAMES": frames}
    log = profile / "client.log"
    with log.open("w", encoding="utf-8") as output:
        result = subprocess.run([binary, "--replace=config", "--config", profile, "--skip-menu"],
                                env=env, cwd=profile, stdout=output, stderr=subprocess.STDOUT, timeout=90)
    text = log.read_text(encoding="utf-8", errors="replace")
    markers = ("ACTOR_READY", "HIDE_ACTOR", "SHOW_ACTOR", "SKIP_MENU_PASSED", "VSG incremental compile:")
    counts = re.findall(r"VSG actor parts: (\d+) skins, (\d+) rigid", text)
    if (result.returncode or " E] " in text or "VSG legacy depth" in text or len(counts) < 3
            or any(marker not in text for marker in markers)):
        raise SystemExit(f"Missing native actor updates. See {log}")
    visible, hidden, restored = [tuple(map(int, pair)) for pair in counts[:3]]
    if (visible != restored or any(a <= b for a, b in zip(visible, hidden))
            or text.count("headhuman.egm vertices") < 6 or text.count("earshuman.egm vertices") < 6):
        raise SystemExit(f"Skin, morph or attachment lifetime mismatch {counts}. See {log}")

    def pixels(section):
        captures = re.findall(r"VSG captured UI frame (\d+)", section)
        if len(captures) < 2:
            raise SystemExit(f"Insufficient captures. See {log}")
        frame = captures[len(captures) // 2]
        w, h, rgb = read_frame(profile / "userdata/screenshots" / f"vsg-ui-{frame}.bmp")
        return [rgb(x, y) for y in range(h * 44 // 100, h * 79 // 100)
                for x in range(w * 46 // 100, w * 65 // 100)]

    before, remaining = text.split("ACTOR_READY", 1)[1].split("HIDE_ACTOR", 1)
    during, after = remaining.split("SHOW_ACTOR", 1)
    a, b, c = (pixels(section) for section in (before, during, after))

    def difference(x, y):
        return max(abs(i - j) for i, j in zip(x, y))

    changed = sum(difference(i, j) > 15 and difference(k, j) > 15 for i, j, k in zip(a, b, c))
    if changed < len(a) // 10:
        raise SystemExit(f"Actor missing from captured images. See {log}")
    print("Vulkan actor passed", counts, changed, "actor pixels")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--oblivion", type=Path, required=True)
    args = parser.parse_args()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="vsg-actors-", dir=scratch))
    print(folder, flush=True)
    check(args.numidium.resolve(), args.oblivion.resolve(), folder)
