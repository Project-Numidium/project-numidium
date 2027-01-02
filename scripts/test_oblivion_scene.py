'''Exercise real prepared sessions and first-person rendering against an installed Oblivion Data directory.'''

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from test_oblivion_title import ARCHIVES

STARTUP = '''
local Services = Numidium.Services
local Game = require('scripts.numidium-v2.game')
local Run = Services.RunService

Run.EngineReady:Connect(function()
    Game.Initialize()
    local title = Game.StartTitle()
    local PauseMenu = require('scripts.numidium-v2.oblivion.ui.pause_menu')
    local pause = PauseMenu.new()
    pause:Mount()
    local network = Services.NetworkService
    local controls = Services.PlayerControlService
    local entered, left, prepared = 0, 0, 0
    local elapsed = 0
    local leaving = false
    local cancelled = false
    local queued = false
    local timeout = 35
    local sawAutosave = false

    assert(title.Network == network and title.Actions.ByName.New.Root.Enabled)
    assert(Services.CameraService and not Services.CameraService.CurrentCamera)
    network.ConnectionFailed:Connect(function(reason)
        print('SCENE_FAILED', reason)
        Services.MenuService.Quit()
    end)
    network.Disconnected:Connect(function()
        if entered == 0 then
            print('PREPARATION_CANCELLED')
        end
    end)
    network.WorldPrepared:Connect(function()
        if not cancelled then
            cancelled = true
            network:Disconnect()
            return
        end

        prepared += 1
        assert(prepared == entered + 1 and left == entered)
        assert(title.NewGameIntro.Playing)
    end)
    Run.WorldEntered:Connect(function()
        entered += 1
        assert(entered == prepared and not title.Root.Visible)
        sawAutosave = false
        elapsed = 0
    end)
    Run.WorldLeft:Connect(function()
        left += 1
        assert(leaving and left == entered and title.Root.Visible)
        leaving = false
    end)
    controls.InputStep:Connect(function(state)
        assert(entered > left and state.CharacterReady and not pause.Capture)
        if elapsed < 1.5 then
            assert(math.abs(state.Yaw - 1.329) < 0.01)
            return
        end
        -- Turn in increments smaller than a HUD pixel before approaching the gate.
        local turning = elapsed < 1.8
        controls:RequestMovement({
            Forward = if turning then 0 else 1, Right = 0, Run = true, Sneak = false, Jump = false,
            Yaw = if turning then state.Yaw + 0.002 else -math.pi / 2, Pitch = 0,
        })
    end)

    Run.PreRender:Connect(function(dt)
        timeout -= dt
        if timeout < 0 then
            Services.MenuService.Quit()
        end
    end)
    Run.PreRender:Connect(function(dt)
        if title.Intro.Playing then
            title.Intro:Advance()
        elseif prepared > entered and title.NewGameIntro.Playing and title.Video.PlaybackState == 'Playing' then
            title.NewGameIntro:OnInput(if entered == 0 then 'Escape' else 'start')
        elseif entered > left and not leaving then
            local previous = elapsed
            elapsed += dt
            if Services.SaveService:IsAutosaving() then
                assert(pause.AutosaveNotice.Visible and pause.AutosaveNotice.Text == 'Autosaving...')
                sawAutosave = true
            end

            if previous < 0.5 and elapsed >= 0.5 then
                print('SCENE_MARKER', entered)
            elseif previous < 0.7 and elapsed >= 0.7 then
                pause:OnInput(if entered == 1 then 'Escape' else 'start')
                assert(pause.Capture and Services.UIService:IsInputCaptured())
            elseif previous < 1.2 and elapsed >= 1.2 then
                assert(Services.UIService:IsPaused())
                assert(#pause.VisibleButtons == 5 and pause.Heading.Text == 'Paused')
                assert(pause.VisibleButtons[4] == pause.Buttons.Options and pause.VisibleButtons[5] == pause.Buttons.Quit)
                pause.Buttons.Options:FireActivated()
                assert(pause.Menu.Capture and #pause.Menu.Rows > 1)
                local input = Services.SettingsService.Input
                local previousAxis = input.InvertYAxis
                pause.Menu.Buttons[2]:FireActivated()
                assert(input.InvertYAxis ~= previousAxis)
                pause.Menu.Buttons[2]:FireActivated()
                assert(input.InvertYAxis == previousAxis)
                pause:OnInput('Escape')
                assert(not pause.Menu.Capture and pause.Capture)
                pause:OnInput(if entered == 1 then 'Escape' else 'b')
                assert(not pause.Capture)
                print('SCENE_RESUMED')
            elseif previous < 3.5 and elapsed >= 3.5 then
                print('SCENE_GATE', entered)
            elseif previous < 4 and elapsed >= 4 then
                pause:Open()
                pause.Buttons.Save:FireActivated()
                local browser = pause.Menu.SaveBrowser
                assert(browser.Capture and browser.Saving)
                browser.Rows[1]:FireActivated()
                pause.Menu.Form.Entry.Text = 'Before the ambush ' .. entered
                pause.Menu.Form.Confirm:FireActivated()
            elseif previous < 5 and elapsed >= 5 then
                assert(sawAutosave and not pause.AutosaveNotice.Visible)
                pause.Menu.Alert.Confirm:FireActivated()
                pause.Buttons.Load:FireActivated()
                local browser = pause.Menu.SaveBrowser
                assert(browser.Capture and not browser.Saving and browser.Image.Visible)
                assert(browser.Slots[1].Description == 'Before the ambush ' .. entered)
                assert(browser.Details[1].Text == 'Prisoner' and browser.Details[3].Text == 'Imperial Prison')
                browser.Rows[1]:FireActivated({Shift = true})
                assert(pause.Menu.Alert.Root.Visible)
                pause:OnInput('Escape')
                assert(browser.Capture and browser.Image.Visible)
            elseif previous < 5.5 and elapsed >= 5.5 then
                pause:OnInput('Escape')
                pause.Buttons.Quit:FireActivated()
                pause.Menu.Buttons[1]:FireActivated()
                assert(pause.Dialog.Root.Visible)
            elseif elapsed >= 6 then
                leaving = true
                pause.Dialog.Confirm:FireActivated()
            end
        elseif not title.StartingGame and title.Overlay.Visible and title.Video.PlaybackState == 'Playing' then
            assert(Services.UIService:IsInputCaptured())
            if not queued then
                queued = true
                title:PrepareGame('Cancelled before loading')
                title:OnInput('Escape')
            elseif left == 2 then
                assert(Run.GetGameState() == 'NoGame')
                title.Actions.ByName.Load:FireActivated()
                local browser = title.Menu.SaveBrowser
                assert(#browser.Worlds == 2)
                browser.Picker:FireActivated()
                assert(browser.Picking)
                browser.Rows[2]:FireActivated()
                assert(not browser.Picking and browser.World == browser.Worlds[2])
                local count = #browser.Slots
                assert(browser.Slots[2].WorldId == browser.World.Id and browser.Slots[2].Kind == 'Manual')
                browser.Rows[2]:FireActivated({Shift = true})
                title.Menu.Alert.Confirm:FireActivated()
                assert(#browser.Slots == count - 1 and browser.Slots[1].Kind == 'Current')
                browser:Close()
                print('OBLIVION_SCENE_PASSED')
                Services.MenuService.Quit()
            else
                title.Actions.ByName.New:FireActivated()
                local dialog = title.NameDialog
                assert(dialog and dialog.Root.Visible)
                dialog.Entry.Text = 'Scene test ' .. tostring(left + 1)
                dialog.Confirm:FireActivated()
                assert(not dialog.Root.Visible and title.StartingGame == 'Preparing')
            end
        end
    end)
end)
'''


WORLD = '''
local Services = Numidium.Services
local Vector3 = Numidium.Vector3
local actor = Services.PlayerService.LocalPlayer.Actor
local checked, rejected = false, false
Services.ActivationService.Resolved:Connect(function(result)
    assert(result.Result == 'Rejected' and result.Reason == 'Locked')
    rejected = true
    print('LOCKED_GATE')
end)
local floor = Services.PhysicsService:Raycast(Vector3.new(568, -54, -80), Vector3.new(568, -54, -140))

assert(floor and floor.Normal.Z > 0.7 and math.abs(floor.Position.Z + 105.33) < 0.5)
print('FLOOR_CONTACT', floor.Position.Z, actor.Position.Z)
Services.RunService.PreRender:Connect(function()
    if checked or actor.Position.X > 365 then
        return
    end

    local eyes = actor.Position + Vector3.new(0, 0, 112)
    local gate = Services.PhysicsService:Raycast(eyes, eyes - Vector3.new(64, 0, 0))

    assert(gate and gate.Object and gate.Object.Name ~= '')
    assert(math.abs(eyes.X - gate.Position.X - actor.CollisionRadius) < 4)
    assert(Services.ActivationService:Request(gate.Object.Id, gate.Position))
    print('GATE_CONTACT', eyes.X, gate.Position.X)
    checked = true
end)
Services.RunService.Stopping:Connect(function()
    assert(checked and rejected)
    print('SCENE_STOPPED')
end)
'''


SKIP_CHECK = '''
local Services = Numidium.Services
local Run = Services.RunService
local entered, sampled, leaving, left = false, false, false, false
local remaining = 30
-- Count the same playable time as the pose controller. Loading and creation only consume the watchdog.
local inputTime = 0

Run.WorldEntered:Connect(function()
    assert(Services.LoadingService.SkipMenu)
    entered = true
end)
Run.WorldLeft:Connect(function()
    assert(leaving)
    left = true
end)
Run.EngineReady:Connect(function()
    Services.PlayerControlService.InputStep:Connect(function(state)
        assert(entered)
        if not state.Enabled then
            return
        end
        assert(not Services.UIService:IsInputCaptured())
        sampled = true
        inputTime += state.DeltaTime
    end)
end)
Run.PreRender:Connect(function(dt)
    -- WorldLeft releases the scope. StateManager completes the return on its next update.
    if left and Run.GetGameState() == 'NoGame' then
        assert(Services.UIService:IsInputCaptured())
        print('SKIP_MENU_PASSED')
        Services.MenuService.Quit()
    elseif sampled and not leaving and inputTime >= minimumTime then
        leaving = true
        Services.NetworkService:Disconnect()
    end
    remaining -= dt
    if remaining < 0 then
        Services.MenuService.Quit()
    end
end)
'''


def prepare(binary, data, profile, skip_menu=False, travel=False, *, renderer="vulkan", scale=1.0):
    resources = profile / "resources"
    shutil.copytree(binary.parent / "resources", resources)
    scripts = resources / "vfs/scripts/numidium-v2"
    if skip_menu:
        # Exercise all production entry points, including the real movement controller.
        with (scripts / "startup.v2.lua").open("a", encoding="utf-8") as startup:
            startup.write(f"\nlocal minimumTime = {10 if travel else 0}\n" + SKIP_CHECK)
    else:
        (scripts / "startup.v2.lua").write_text(STARTUP, encoding="utf-8")
        # The fixed gate approach above owns the single movement request for this test.
        (scripts / "controls.v2.lua").write_text("", encoding="utf-8")
        # The same application scope above drives the real pause controller for both entries.
        (scripts / "pause.v2.lua").write_text("", encoding="utf-8")
        world = scripts / "world_ui.v2.lua"
        world.write_text(world.read_text(encoding="utf-8") + WORLD, encoding="utf-8")
        # Keep the real loading layer but omit the four startup movies covered by the title test.
        loading = scripts / "oblivion/startup.lua"
        check_hud = '''
    -- Drive the real HUD with fixed deltas, including reversal halfway through.
    local original = hud.Root.Opacity
    hud.Root.Opacity = 0.75
    hud:UpdateControlFade(true, 0.125)
    assert(hud.Root.Opacity == 0.375 and hud.Reticle.Opacity == 0.5)
    hud:UpdateControlFade(false, 0.125)
    assert(hud.Root.Opacity == 0.75)
    hud:UpdateControlFade(true, 0.25)
    assert(hud.Root.Opacity == 0)
    hud:UpdateControlFade(false, 0.125)
    assert(hud.Root.Opacity == 0.375)
    hud:UpdateControlFade(false, 0.125)
    assert(hud.Root.Opacity == 0.75 and hud.Interaction.Root.Opacity == 1)
    hud.Root.Opacity = original

    local initialOffset, previousOffset
    local fractional = false
    local checked = false
    Services.RunService.PreRender:Connect(function()
        if checked or not hud.Root.Visible or not hud.Status.Root then
            return
        end

        local status = hud.Status
        local yaw = assert(Services.CameraService:GetSceneYaw())
        local offset = status.Face.UVOffset.X * 2048
        assert(math.abs(offset - (668 + yaw % (2 * math.pi) * 768 / (2 * math.pi))) < 0.001)
        assert(status.Face.UVSize.X == 200 / 2048)
        if previousOffset and math.abs(offset - previousOffset) > 0.01 and math.abs(offset - previousOffset) < 0.5 then
            fractional = true
        end
        previousOffset = offset
        initialOffset = initialOffset or status.Offset
        if hud.Prompt.Text ~= 'Gate' then
            return
        end

        assert(hud.Detail.Text == 'Needs a key' and hud.Lock.Visible)
        assert(hud.Action.Visible and not hud.Reticle.Visible and hud.Crime)
        assert(fractional and status.Offset ~= initialOffset)
        for _, stat in {'Health', 'Magicka', 'Fatigue'} do
            assert(status.Bars[stat].Ratio == 1)
        end
        assert(status.WeaponId == '' and status.SpellId == 'oblivion.esm:0x136')
        assert(string.find(string.lower(status.Magic.Source), 'restore_restoration', 1, true))
        checked = true
        print('GATE_HUD')
    end)
    '''
        loading.write_text(loading.read_text(encoding="utf-8").replace("    hud:Mount()", "    hud:Mount()\n" + check_hud),
                           encoding="utf-8")
        loading.write_text(loading.read_text(encoding="utf-8").replace("if Loading.SkipMenu then", "if true then"),
                           encoding="utf-8")
    (profile / "data").mkdir()
    (profile / "numidium.cfg").write_text(
        f'renderer={renderer}\nno-grab=1\nuser-data="{profile.as_posix()}/userdata"\n'
        f'data-local="{profile.as_posix()}/data"\ndata="{data.as_posix()}"\n'
        f'resources="{resources.as_posix()}"\ncontent=Oblivion.esm\n'
        + "".join(f"fallback-archive=Oblivion - {name}.bsa\n" for name in ARCHIVES), encoding="utf-8")
    (profile / "settings.cfg").write_text(
        "[Video]\nresolution x = 960\nresolution y = 720\nwindow maximized = false\nframerate limit = 60\n"
        f"[GUI]\nscaling factor = {scale}\n",
        encoding="utf-8")


TRAVEL_SERVER = '''
local Services = Numidium.Services
local ready = false

Services.RunService.Heartbeat:Connect(function()
    local player = Services.PlayerService:GetPlayers()[1]

    if ready or not player or not player.Actor:GetAttribute('CharacterName') then
        return
    end

    ready = true
    local door = Services.WorldService:GetObjectById(tostring(0x26c11))
    door:SetAttribute('Locked', false, true)
    assert(Services.SimulationService:TeleportPlayer(player, 'ImperialDungeon01', Numidium.Vector3.new(3, 3741, -826), 0))
end)
'''

TRAVEL_WORLD = '''
local Services = Numidium.Services
local activation = Services.ActivationService
local stage = 0
local frames = 0

activation.Resolved:Connect(function(result)
    assert(result.Result == 'Applied', result.Reason)
    stage += 1
    frames = 0
end)
Services.RunService.PreRender:Connect(function()
    local actor = Services.PlayerService.LocalPlayer.Actor

    if stage % 2 == 1 or stage == 6 or actor.Position.Y < 3700 then
        return
    end

    frames += 1

    if frames < 5 then
        return
    end

    local pos = actor.Position
    local floor = Services.PhysicsService:Raycast(pos + Numidium.Vector3.new(0, 0, 24), pos - Numidium.Vector3.new(0, 0, 32))
    assert(floor and floor.Normal.Z > 0.7)

    if stage == 2 then
        assert(actor.Parent.Name == 'ImperialDungeon02' and math.abs(pos.X - 277) < 1)
        assert(activation:Request(tostring(0x225f4)))
    else
        assert(actor.Parent.Name == 'ImperialDungeon01' and math.abs(pos.X - 3) < 1)

        if stage == 4 then
            print('TRAVEL_RETURNED')
            stage = 6
            return
        end

        assert(activation:Request(tostring(0x26c11)))
    end

    stage += 1
end)
'''


def finish_creation(profile, *, shared=False):
    # Follow the production UI through confirmation before testing movement or travel.
    startup = profile / "resources/vfs/scripts/numidium-v2/oblivion/startup.lua"
    confirm = '''
    local creation = hud.Interaction.Creation
    if not creation then
        return
    end
    assert(creation.Capture and Services.UIService:IsInputCaptured())
    local elapsed = 0
    local submitted = false
    local connection
    connection = Services.RunService.PreRender:Connect(function(dt)
        elapsed += dt
        if elapsed < 0.25 then
            return
        end

        if hud.Interaction.Notice.Capture then
            if SHARED_WORLD then
                assert(not hud.Interaction.Notice.Pause)
                print('QUEST_UNPAUSED')
            end
            local button = hud.Interaction.Notice.Continue
            assert(button.Root.Overlay)
            local color = button.Label.TextColor
            button.Focused = false
            button.Hovered = true
            button:UpdateState()
            assert(button.Highlight.Visible and button.Label.TextColor == color)
            button.Hovered = false
            button:UpdateState()
            assert(not button.Highlight.Visible)
            button.Hovered = true
            button:OnPointerDown({ButtonName = 'Left', DeviceId = 1})
            button:OnPointerUp({ButtonName = 'Left', DeviceId = 1})
            button.Hovered = false
            button:UpdateState()
            if SHARED_WORLD then
                local dialog = hud.Interaction.Menu
                local function Close() dialog:Close() end
                local speaker = Services.WorldService:GetObjectById(tostring(0x32a17))
                local topics = {{Text = 'The Blades', Select = Close}, {Text = 'Uriel Septim', Heard = true, Select = Close}}
                dialog:Show(speaker, topics, Close, Close)
                assert(dialog.Capture and not dialog.Pause and not dialog.Scroll.Thumb.Visible)
                assert(dialog.Buttons[1].Label.TextColor ~= dialog.Buttons[2].Label.TextColor)
                assert(dialog.Buttons[1].ClickSound == nil and dialog.Buttons[2].ClickSound == nil)
                for i = 3, 13 do
                    table.insert(topics, {Text = 'Topic ' .. i, Select = Close})
                end
                dialog:Show(speaker, topics, Close, Close)
                assert(dialog.Scroll.Thumb.Visible)
                dialog:ScrollTo(dialog.Scroll.Maximum)
                assert(dialog.Scroll.Value > 0)
                dialog.ExitButton:FireActivated()
                assert(not dialog.Capture and not dialog.Root.Visible)
                print('DIALOGUE_UNPAUSED')
            end
            connection:Disconnect()
            return
        elseif submitted then
            return
        end
        submitted = true
        assert(creation.Capture and creation.Root.Visible and not hud.Root.Visible)
        creation.Entry.Text = 'Prisoner'
        creation.Footer:FireActivated()
        assert(creation.Alert.Prompt == 'Are you sure you want to be an Imperial?')
        creation.Alert.Confirm:FireActivated()
        assert(creation.Capture)
    end)
    '''
    confirm = confirm.replace("SHARED_WORLD", str(shared).lower())
    startup.write_text(startup.read_text(encoding="utf-8").replace("    hud:Mount()", "    hud:Mount()\n" + confirm),
                       encoding="utf-8")


def run_greeting(binary, data, profile, **settings):
    profile.mkdir()
    prepare(binary, data, profile, skip_menu=True, travel=True, **settings)
    finish_creation(profile)
    server = '''
local services = Numidium.Services
local started
services.RunService.Heartbeat:Connect(function(dt)
    local npc = services.WorldService:GetObjectById(tostring(0x32a17))
    if not npc then
        return
    end
    if not started then
        assert(services.SimulationService:RelocateActor(npc, Numidium.Vector3.new(675, -28, -98)))
        npc:SetAttribute('InCombat', true, true)
        started = 0
    elseif started < 4 then
        started += dt
        if started >= 4 then
            npc:SetAttribute('InCombat', false, true)
        end
    end
end)
'''
    client = '''
    local activation = Services.ActivationService
    local sent, rejected, greeted
    activation.Resolved:Connect(function(result)
        if sent == 1 then
            assert(result.Result == 'Rejected' and result.Reason == 'Rules')
            rejected = true
        else
            assert(result.Result == 'Handled')
        end
    end)
    Services.RunService.PreRender:Connect(function()
        local npc = Services.WorldService:GetObjectById(tostring(0x32a17))
        local actor = Services.PlayerService.LocalPlayer.Actor
        local menu = hud.Interaction.Menu
        if not npc or not actor:GetAttribute('CharacterName') or hud.Interaction.Notice.Capture then
            return
        end
        if not sent or (sent == 1 and rejected and not npc:GetAttribute('InCombat')) then
            local eyes = actor.Position + Numidium.Vector3.new(0, 0, 112)
            local point = npc.Position + Numidium.Vector3.new(0, 0, 100)
            local hit = Services.PhysicsService:Raycast(eyes, point, {IgnoreActors = false, Exclude = {actor}})
            assert(hit and hit.Object == npc)
            assert(not Services.PhysicsService:Raycast(eyes, point))
            local excluded = Services.PhysicsService:Raycast(eyes, point, {IgnoreActors = false, Exclude = {actor, npc}})
            assert(not excluded)
            -- Looking in from outside the locked cell must hit the gate or wall first.
            local outside = Numidium.Vector3.new(250, -54, eyes.Z)
            local blocker = Services.PhysicsService:Raycast(outside, point, {IgnoreActors = false, Exclude = {actor}})
            assert(blocker and blocker.Object ~= npc, 'Picked a speaker through the closed cell')
            sent = (sent or 0) + 1
            assert(activation:Request(npc.Id, hit.Position))
        elseif not greeted and menu.Capture then
            assert(rejected and sent == 2 and menu.Name.Text == npc.Name and menu.AutoClose)
            assert(menu.Line and menu.Line.Speaker == tonumber(npc.Id))
            menu.Skip:FireActivated()
            greeted = true
        elseif greeted and not menu.Capture then
            print('GREETING_COMPLETE')
            greeted = nil
        end
    end)
'''
    (profile / 'data/greeting.nscripts').write_text('SERVER: greeting.v2.lua\n', encoding='utf-8')
    (profile / 'data/greeting.v2.lua').write_text(server, encoding='utf-8')
    with (profile / 'numidium.cfg').open('a', encoding='utf-8') as config:
        config.write('content=greeting.nscripts\n')
    startup = profile / 'resources/vfs/scripts/numidium-v2/oblivion/startup.lua'
    startup.write_text(startup.read_text(encoding='utf-8').replace('    hud:Mount()', '    hud:Mount()\n' + client),
                       encoding='utf-8')
    log = profile / 'client.log'
    with log.open('w', encoding='utf-8') as output:
        result = subprocess.run([binary, '--replace=config', '--config', profile, '--skip-menu'], cwd=profile,
                                env={**os.environ, 'NUMIDIUM_DEBUG_LEVEL': 'VERBOSE'},
                                stdout=output, stderr=subprocess.STDOUT, timeout=90)
    text = log.read_text(encoding='utf-8', errors='replace')
    if result.returncode or 'GREETING_COMPLETE' not in text or ' E] ' in text:
        raise SystemExit(f'NPC greeting failed ({result.returncode}). See {log}')


def run_travel(binary, data, profile, **settings):
    profile.mkdir()
    prepare(binary, data, profile, skip_menu=True, travel=True, **settings)
    finish_creation(profile)
    scripts = profile / "resources/vfs/scripts/numidium-v2"
    with (scripts / "world_ui.v2.lua").open("a", encoding="utf-8") as world:
        world.write("\n" + TRAVEL_WORLD)
    (profile / "data/travel.nscripts").write_text("SERVER: travel_server.v2.lua\n", encoding="utf-8")
    (profile / "data/travel_server.v2.lua").write_text(TRAVEL_SERVER, encoding="utf-8")
    with (profile / "numidium.cfg").open("a", encoding="utf-8") as config:
        config.write("content=travel.nscripts\n")
    with (profile / "client.log").open("w", encoding="utf-8") as log:
        result = subprocess.run([binary, "--replace=config", "--config", profile, "--skip-menu"], cwd=profile,
                                env={**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE"},
                                stdout=log, stderr=subprocess.STDOUT, timeout=90)
    text = (profile / "client.log").read_text(encoding="utf-8", errors="replace")
    if (result.returncode or "TRAVEL_RETURNED" not in text or " E] " in text
            or text.count("Prepared interior ImperialDungeon01") != 2
            or text.count("Prepared interior ImperialDungeon02") != 1):
        raise SystemExit(f"Travel test failed ({result.returncode}). See {profile / 'client.log'}")


def run(binary, data, profile, **settings):
    prepare(binary, data, profile, **settings)
    finish_creation(profile)
    with (profile / "client.log").open("w", encoding="utf-8") as log:
        result = subprocess.run([binary, "--replace=config", "--config", profile], cwd=profile,
                                env={**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE"},
                                stdout=log, stderr=subprocess.STDOUT, timeout=120)
    text = (profile / "client.log").read_text(encoding="utf-8", errors="replace")
    if (text.count("Prepared interior ImperialDungeon01 with 389 models and 19 lights") != 3
            or text.count("video/oblivionintro.bik") < 2
            or result.returncode or "OBLIVION_SCENE_PASSED" not in text or " E] " in text
            or any(text.count(key) != 2 for key in ("PREPARATION_CANCELLED", "SCENE_MARKER", "SCENE_GATE",
                                                     "FLOOR_CONTACT", "Attached camera at",
                                                     "Detached interior scene", "GATE_CONTACT", "GATE_HUD", "LOCKED_GATE", "SCENE_RESUMED", "SCENE_STOPPED"))):
        raise SystemExit(f"Scene test failed ({result.returncode}). See {profile / 'client.log'}")
    profile = profile / "skip"
    profile.mkdir()
    prepare(binary, data, profile, skip_menu=True, **settings)
    finish_creation(profile)
    with (profile / "client.log").open("w", encoding="utf-8") as log:
        result = subprocess.run([binary, "--replace=config", "--config", profile, "--skip-menu"], cwd=profile,
                                env={**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE"},
                                stdout=log, stderr=subprocess.STDOUT, timeout=90)
    text = (profile / "client.log").read_text(encoding="utf-8", errors="replace")
    if (result.returncode or "SKIP_MENU_PASSED" not in text or " E] " in text
            or "video/oblivionintro.bik" in text or text.count("Attached camera at") != 1):
        raise SystemExit(f"Skip-menu test failed ({result.returncode}). See {profile / 'client.log'}")
    run_greeting(binary, data, profile.parent / "greeting", **settings)
    run_travel(binary, data, profile.parent / "travel", **settings)
    print("OBLIVION_SCENE_PASSED")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True)
    args = parser.parse_args()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="oblivion-scene-", dir=scratch))
    print(folder, flush=True)
    run(args.numidium.resolve(), args.data.resolve(), folder)
