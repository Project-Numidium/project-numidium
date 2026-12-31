'''Exercise native actor rendering with an isolated close-up of the prison escort.'''

import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from test_oblivion_scene import finish_creation, prepare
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
        local records = Services.RecordService
        local horse = records:GetRecord('oblivion.esm:0x1f11a')
        assert(horse.ClassName == 'TES4CreatureRecord' and horse:IsA('ActorRecord'))
        assert(horse.Model ~= '' and horse.BaseScale > 0 and #horse.Parts > 1)
        local cell = records:GetRecord('oblivion.esm:0x5fc6')
        assert(cell.ClassName == 'TES4ExteriorCellRecord' and #cell.RegionIds > 1)
        assert(cell.WorldspaceId == 'oblivion.esm:0x3c' and cell.WeatherRegionId)
        local region = records:GetRecord(cell.SoundRegionId)
        assert(#region.Sounds > 0 and records:GetRecord(region.Sounds[1].SoundId).ClassName == 'TES4SoundRecord')
        assert(records:GetRecord(cell.MapRegionId).Name ~= '')
        local npc = records:GetRecord('oblivion.esm:0x23f2e')
        assert(npc.ClassName == 'TES4NPCRecord' and npc:IsA('ActorRecord'))
        local race = records:GetRecord(npc.RaceId)
        assert(race.ClassName == 'TES4RaceRecord' and #race.HeadParts >= 9)
        assert(#race.SymmetricShapeWeights == #npc.SymmetricShapeWeights and #npc.SymmetricShapeWeights > 0)
        assert(records:GetRecord(npc.HairId).ClassName == 'TES4HairRecord')
        assert(records:GetRecord(npc.EyesId).ClassName == 'TES4EyesRecord')
        local wearable = false
        for _, entry in npc.Contents do
            local item = records:GetRecord(entry.RecordId)
            if item and item:IsA('TES4WearableRecord') and item.MaleModel ~= '' and item.Slots > 0 then
                wearable = true
            end
        end
        assert(wearable)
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


def check(binary, data, profile, portrait=None):
    prepare(binary, data, profile, skip_menu=True, travel=True, renderer="vulkan")
    (profile / "data/actor.nscripts").write_text("SERVER: actor.v2.lua\n", encoding="utf-8")
    server = SERVER
    if portrait:
        # The trusted session policy is read relative to the executable. Isolate
        # the narrower lens and actor placement from the shared installation.
        root = profile / "bin"
        root.mkdir()
        for name in [binary.name, "numidium.cfg", "defaults.bin", "gamecontrollerdb.txt"]:
            shutil.copy2(binary.parent / name, root / name)
        shutil.copytree(profile / "resources", root / "resources")
        policy = root / "resources/vfs/scripts/numidium-v2/oblivion/session.lua"
        policy.write_text(policy.read_text(encoding="utf-8").replace(
            "VerticalFieldOfView = 65", "VerticalFieldOfView = 11").replace(
            "return character.EyeHeight, yaw, pitch", "return character.EyeHeight, yaw + 0.09, pitch"), encoding="utf-8")
        server = server.replace("0x32a18", portrait)
    finish_creation(profile)
    (profile / "data/actor.v2.lua").write_text(server, encoding="utf-8")
    with (profile / "numidium.cfg").open("a", encoding="utf-8") as config:
        config.write("content=actor.nscripts\n")
    frames = ",".join(str(i) for i in range(30, 840, 24))
    env = {**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE", "NUMIDIUM_MORPH_PROFILE": "1",
           "NUMIDIUM_VSG_CAPTURE_WORLD_ONLY": "1", "NUMIDIUM_VSG_CAPTURE_FRAMES": frames}
    if portrait:
        env["PATH"] = str(binary.parent) + os.pathsep + env["PATH"]
        binary = root / binary.name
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
    loops = re.findall(r"Scene loop (\d+) (\S+) started=([01])", text)
    if len({source for source, _, _ in loops}) < 11 or not any("fire_torchmounted_lp/" in path
            and not path.endswith("/") for _, path, _ in loops) or (any(status == "1" for _, _, status in loops)
            and any(status == "0" for _, _, status in loops)):
        raise SystemExit(f"Incomplete prison ambience {loops}. See {log}")
    # The initial actor count includes the character creation preview.
    visible, hidden, restored = [tuple(map(int, pair)) for pair in counts[-3:]]
    if (visible != restored or any(a <= b for a, b in zip(visible, hidden))
            or text.count("headhuman.egm vertices") < 6 or "earsdarkelf.egm vertices" not in text
            or "headhuman.egt age=" not in text or "detail=1" not in text or "Actor detail HairMorph" not in text
            or "darkelfmane.egm vertices" not in text or "eyelefthuman.egm vertices" not in text
            or not re.search(r"Actor outfit \d+ record=oblivion.esm:0x25200 parts=\d+ scale=0.95,1", text)):
        raise SystemExit(f"Skin, morph or attachment lifetime mismatch {counts}. See {log}")

    if portrait:
        if not re.search(r"headhuman.egt age=70\.2\d* detail=1 layers=m60/m60 cache=1", text):
            raise SystemExit(f"Missing Emperor age detail or complexion cache. See {log}")
        if not re.search(r"headhuman.egt age=23\.\d+ detail=1 layers=f20/f30", text):
            raise SystemExit(f"Missing blended young adult complexion. See {log}")

    def pixels(section, save=False):
        captures = re.findall(r"VSG captured UI frame (\d+)", section)
        if len(captures) < 2:
            raise SystemExit(f"Insufficient captures. See {log}")
        frame = captures[len(captures) // 2]
        path = profile / "userdata/screenshots" / f"vsg-ui-{frame}.bmp"
        if portrait and save:
            shutil.copyfile(path, profile / "portrait.bmp")
        w, h, rgb = read_frame(path)
        return [rgb(x, y) for y in range(h * 44 // 100, h * 79 // 100)
                for x in range(w * 46 // 100, w * 65 // 100)]

    before, remaining = text.split("ACTOR_READY", 1)[1].split("HIDE_ACTOR", 1)
    during, after = remaining.split("SHOW_ACTOR", 1)
    a, b, c = pixels(before), pixels(during), pixels(after, save=True)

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
    parser.add_argument("--portraits", action="store_true", help="Capture the escort at a fixed narrow field of view")
    args = parser.parse_args()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="vsg-actors-", dir=scratch))
    print(folder, flush=True)
    if args.portraits:
        for name, ref in [("renault", "0x32a15"), ("glenroy", "0x32a16"), ("uriel", "0x32a18")]:
            target = folder / name
            target.mkdir()
            check(args.numidium.resolve(), args.oblivion.resolve(), target, ref)
    else:
        check(args.numidium.resolve(), args.oblivion.resolve(), folder)
