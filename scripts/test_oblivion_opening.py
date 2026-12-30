'''Exercise the prison opening through production Luau UI and authenticated client requests.'''

import argparse
import os
import re
from pathlib import Path
import subprocess
import tempfile

from test_oblivion_scene import prepare

STARTUP = '''
local Services = Numidium.Services
local Run = Services.RunService
local Game = require('scripts.numidium-v2.game')
Run.EngineReady:Connect(function()
    Game.Initialize()
    local title = Game.StartTitle()
    local saves = Services.SaveService
    local world = saves:GetWorlds()[1]
    local started = false
    local elapsed, playing = 0, nil
    Run.WorldEntered:Connect(function() playing = 0 end)
    Run.PreRender:Connect(function(dt)
        elapsed += dt
        if elapsed > 145 then
            Services.MenuService.Quit()
        elseif playing then
            playing += dt
            if world and playing > 3 then
                Services.MenuService.Quit()
            elseif not world and playing > 112 then
                playing = nil
                local request = assert(saves:SaveSnapshot('Audience', 'Manual'))
                request.Completed:Connect(function(status)
                    print('OPENING_SAVE', status)
                    Services.MenuService.Quit()
                end)
            end
        elseif title.Intro.Playing then
            title.Intro:Advance()
        elseif title.Root.Visible and title.Overlay.Visible and not started then
            started = true
            if world then
                local character = saves:GetWorldCharacters(world.Id)[1]
                assert(character.PlayerName == 'Aelia')
                local snapshot = saves:GetSnapshots(world.Id, character.Id)[1]
                assert(saves:PlayWorld(world.Id, character.Id, snapshot.Id))
            else
                title.SkipIntro = true
                title:PrepareGame('Prison')
            end
        end
    end)
end)
'''

# Observe the actual HUD instance only in the isolated test resources.
CHECK = '''
local Run = Services.RunService
local elapsed = 0
local nextAction = 0
local sample = 0
local previous
local step = 0
local lastPosition
local walked = 0
Run.PreRender:Connect(function(dt)
    elapsed += dt
    local actor = Services.PlayerService.LocalPlayer.Actor
    local clock = Services.WorldService:GetObjectById('simulation')
    local stage = clock and clock:GetAttribute('Charactergen') or 5
    local emperor = Services.WorldService:GetObjectById(tostring(0x32a18))
    if emperor then
        if lastPosition then
            local distance = (emperor.Position - lastPosition).Magnitude
            if distance < 24 then
                walked += distance
            end
        end
        lastPosition = emperor.Position
    end
    if previous ~= stage then
        print('OPENING_STAGE', stage, elapsed, walked, emperor and emperor.Position)
        print('SCENE_GATE', stage)
        previous = stage
    end
    if elapsed < nextAction then
        return
    end
    nextAction = elapsed + 0.6
    local opening = hud.Opening
    local menu = opening.Menu
    if step == 0 and stage == 20 and elapsed > 1 then
        assert(actor:GetAttribute('CharacterName') == 'Aelia' and actor:GetAttribute('Audience') == 1)
        assert(Services.WorldService:GetObjectById(tostring(0x1fc41)).IsOpen and emperor.Position.Y > 2000)
        assert(actor:GetAttribute('Age') == 32 and actor:GetAttribute('Shade') == 1)
        assert(actor:GetAttribute('HairId') ~= '' and actor:GetAttribute('EyesId') ~= '')
        print('OPENING_RESTORED')
        step = 7
    elseif step == 0 and opening.Action == 'Create' then
        opening.Request:FireServer('Create', 'Rejected', 'Imperial', 'Female', '1,1,2,5,999,0,0,0,0,0')
        assert(opening:Activate())
        step = 1
    elseif step == 1 then
        assert(stage == 5 and not actor:GetAttribute('CharacterName'))
        menu.Form.Entry.Text = 'Aelia'
        menu.Form.Confirm:FireActivated()
        step = 2
    elseif step == 2 then
        menu.Buttons[2]:FireActivated()
        step = 3
    elseif step == 3 then
        -- Exercise both pages of races and give the renderer a frame for each preview.
        if sample < 20 then
            local sex = if sample < 10 then 'Female' else 'Male'
            opening:ChooseRace('Aelia', sex)
            local choice = 1 + sample % 10
            if choice > 6 then
                menu.Buttons[7]:FireActivated()
                choice -= 6
            end
            menu.Buttons[choice]:FireActivated()
            assert(menu.Title.Text == 'Appearance')
            print('PREVIEW', sample)
            sample += 1
            nextAction = elapsed + 0.32
            return
        end
        opening:ChooseRace('Aelia', 'Female')
        menu.Buttons[5]:FireActivated()
        step = 4
    elseif step == 4 then
        assert(menu.Title.Text == 'Appearance')
        menu.Buttons[2]:FireActivated()
        menu.Buttons[1]:FireActivated()
        menu.Buttons[2]:FireActivated()
        step = 4.5
    elseif step == 4.5 then
        menu.Buttons[7]:FireActivated()
        menu.Buttons[1]:FireActivated()
        menu.Alert.Confirm:FireActivated()
        step = 5
    elseif step == 5 and stage == 17 and opening.Action == 'Talk' then
        assert(actor:GetAttribute('Race') == 'Imperial' and actor:GetAttribute('Sex') == 'Female')
        assert(actor:GetAttribute('CharacterName') == 'Aelia')
        assert(opening:Activate())
        step = 6
    elseif step == 6 and menu.Root.Visible then
        print('SCENE_MARKER', opening.Answer)
        assert(#menu.Description.Text > 0)
        menu.Buttons[if opening.Answer == 0x53261 then 2 else 1]:FireActivated()
    elseif stage == 20 and step == 6 then
        local wall = Services.WorldService:GetObjectById(tostring(0x1fc41))
        assert(wall.IsOpen and not wall.IsMoving)
        assert(emperor.Position.Y > 2000 and walked > 5000)
        print('OPENING_COMPLETE', walked)
        step = 7
    end
end)
'''


def run(binary, data, renderer="vulkan"):
    root = Path(__file__).resolve().parents[1]
    profile = Path(tempfile.mkdtemp(prefix="opening-", dir=root / "ai-tests"))
    print(profile, flush=True)
    prepare(binary, data, profile, renderer=renderer)
    scripts = profile / "resources/vfs/scripts/numidium-v2"
    (scripts / "startup.v2.lua").write_text(STARTUP, encoding="utf-8")
    (scripts / "world_ui.v2.lua").write_bytes(
        (binary.parent / "resources/vfs/scripts/numidium-v2/world_ui.v2.lua").read_bytes())
    hud = scripts / "oblivion/startup.lua"
    hud.write_text(hud.read_text(encoding="utf-8").replace("    hud:Mount()", "    hud:Mount()\n" + CHECK),
                   encoding="utf-8")
    for name, markers in [('client', ('PREVIEW\t19', 'OPENING_COMPLETE', 'OPENING_SAVE\tSaved')),
                          ('restore', ('OPENING_RESTORED',))]:
        log = profile / f"{name}.log"
        with log.open("w", encoding="utf-8") as output:
            result = subprocess.run([binary, "--replace=config", "--config", profile],
                                    cwd=profile, env={**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE"},
                                    stdout=output, stderr=subprocess.STDOUT, timeout=185)
        text = log.read_text(encoding="utf-8", errors="replace")
        if name == "client" and len(re.findall(r"Actor outfit actor:\d+ ", text)) < 20:
            raise SystemExit(f"Missing character previews. See {log}")
        if renderer == "vulkan":
            markers += ("VSG client scene: live interior", "VSG placement 130113 bound 2 shapes to 2 rigid poses",
                        "VSG actor parts:")
            if "VSG legacy depth" in text or not re.search(r"VSG actor parts: [1-9]\d* skins, [1-9]\d* rigid", text):
                raise SystemExit(f"Missing native actor skins or attachments. See {log}")
        if result.returncode or any(marker not in text for marker in markers) or " E] " in text:
            raise SystemExit(f"Opening failed ({result.returncode}). See {log}")
    print("Opening passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--renderer", choices=("opengl", "vulkan"), default="vulkan")
    args = parser.parse_args()
    run(args.numidium.resolve(), args.data.resolve(), args.renderer)
