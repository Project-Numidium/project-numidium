'''Exercise the Oblivion application menus across fresh processes using an isolated profile.'''
import argparse
import os
import re
from pathlib import Path
import socket
import sqlite3
import subprocess
import tempfile

from test_oblivion_scene import finish_creation, prepare


STARTUP = '''
local Services = Numidium.Services
local Game = require('scripts.numidium-v2.game')
local Run = Services.RunService

Run.EngineReady:Connect(function()
    Game.Initialize()
    local title = Game.StartTitle()
    local PauseMenu = require('scripts.numidium-v2.oblivion.ui.pause_menu')
    -- Mount the production bindings while the test below drives movement.
    local controls = require('scripts.numidium-v2.oblivion.player_controls').new()
    controls.OnInputStep = function() end
    controls:Mount()
    local pause = PauseMenu.new()
    pause:Mount()
    local network = Services.NetworkService
    local saves = Services.SaveService
    assert(Services.ContentService.GetGameId() == 'oblivion')
    local first = #saves:GetWorlds() == 0
    if not first then
        local world = saves:GetWorlds()[1]
        local profile = saves:GetWorldCharacters(world.Id)[1]
        assert(world.GameId == 'oblivion' and network:GetWorlds()[1].GameId == world.GameId)
        assert(profile.Current.GameId == world.GameId and saves:GetSnapshots(world.Id, profile.Id)[1].GameId == world.GameId)
        assert(network:GetSinglePlayerWorlds()[1] == world.Id)
    end
    local step = if first then 'New' else 'Continue'
    local elapsed = 0
    local timeout = 100
    local original, current
    local playableFrames = 0

    local function Next(value)
        print('SESSION_STEP', value)
        step = value
        elapsed = 0
    end

    local function Choose(owner, index)
        assert(owner.Menu.Root.Visible and owner.Menu.Rows[index])
        owner.Menu.Buttons[index]:FireActivated()
    end

    local function Submit(owner, text)
        assert(owner.Modal.Entry and owner.Modal.Root.Visible)
        owner.Modal.Entry.Text = text
        owner.Modal.Confirm:FireActivated()
    end

    network.ConnectionFailed:Connect(function(reason)
        print('SESSION_FAILED', reason)
        Services.MenuService.Quit()
    end)

    Services.PlayerControlService.InputStep:Connect(function(state)
        if not state.Enabled or Services.UIService:IsInputCaptured() then
            return
        end
        playableFrames += 1
        if first and step == 'Playing' then
            Services.PlayerControlService:RequestMovement({
                Forward = 1, Right = 0, Run = false, Sneak = false, Jump = false,
                Yaw = -math.pi / 2, Pitch = 0.1,
            })
        elseif not first and step == 'Playing' then
            assert(math.abs(state.Yaw + math.pi / 2) < 0.01, 'Lost saved orientation')
        end
    end)

    Run.WorldEntered:Connect(function()
        playableFrames = 0
        assert(not title.Root.Visible and not title.NewGameIntro.Playing)
        if step == 'Host' then
            assert(network:GetSessionInfo().IsHost and network:GetWorldId() ~= original)
            Next('Hosted')
        else
            current = network:GetWorldId()
            original = original or current
            assert(original == current and not network:GetSessionInfo())
            if step == 'Reload' then
                Next('Loaded')
            else
                Next('Playing')
            end
        end
    end)

    Run.PreRender:Connect(function(dt)
        elapsed += dt
        timeout -= dt
        if timeout < 0 then
            print('SESSION_TIMEOUT', step)
            Services.MenuService.Quit()
            return
        end

        if title.Intro.Playing then
            title.Intro:Advance()
        elseif step == 'Saving' then
            if pause.Menu.Alert and pause.Menu.Alert.Root.Visible then
                print('SESSION_SAVE', pause.Menu.Alert.Message.Text)
                assert(#saves:GetSnapshots(original, network:GetCharacterId()) == 1)
                pause.Menu.Alert.Confirm:FireActivated()
                print('SESSION_SAVED')
                Services.MenuService.Quit()
                Next('Done')
            end
        -- Character creation and the tutorial notice can outlast the initial loading frames.
        elseif elapsed > 0.5 and step == 'Playing' and playableFrames >= 2 and not Services.UIService:IsInputCaptured() then
            pause:Open()
            assert(pause.Capture and saves:CanSnapshot())
            local input = Services.InputActionService
            if first then
                pause.Buttons.Options:FireActivated()
                Choose(pause, 5)
                Choose(pause, 1)
                pause:Bind('KeyboardMouse', 'Key:F10')
                assert(input:GetActionBinding('Oblivion.Ready', 'KeyboardMouse') == 'Key:F10')
                pause:OnInput('Escape')
                pause:OnInput('Escape')
                pause.Buttons.Save:FireActivated()
                Choose(pause, 1)
                Submit(pause, 'Prison snapshot')
                Next('Saving')
            else
                assert(input:GetActionBinding('Oblivion.Ready', 'KeyboardMouse') == 'Key:F10')
                input:SetActionBinding('Oblivion.Ready', 'KeyboardMouse', nil)
                pause.Buttons.Load:FireActivated()
                Choose(pause, 1)
                Choose(pause, 1)
                pause.Modal.Confirm:FireActivated()
                Next('Reload')
            end
        elseif elapsed > 0.5 and (step == 'Loaded' or step == 'Hosted') then
            pause:Open()
            if step == 'Hosted' then
                assert(not saves:CanSnapshot() and not pause.Buttons.Save.Root.Visible)
                pause.Buttons.MPSession:FireActivated()
                pause:OnInput('Escape')
            end
            pause.Buttons.Quit:FireActivated()
            pause.Menu.Buttons[1]:FireActivated()
            pause.Dialog.Confirm:FireActivated()
            Next(if step == 'Hosted' then 'Finish' else 'Copy')
        elseif step == 'Host' and title.Menu.Root.Visible and #title.Menu.Rows > 1 then
            Choose(title, 1)
        elseif title.Root.Visible and title.Overlay.Visible and not title.StartingGame and elapsed > 0.3 then
            if step == 'New' then
                assert(not title.Actions.ByName.Continue.Root.Enabled)
                title.SkipIntro = true
                title:PrepareGame('Prison')
                Next('Waiting')
            elseif step == 'Continue' then
                assert(title.Actions.ByName.Continue.Root.Enabled and title.Actions.ByName.Load.Root.Enabled)
                title.Actions.ByName.Continue:FireActivated()
                Next('Waiting')
            elseif step == 'Copy' then
                title.Actions.ByName.Multiplayer:FireActivated()
                Choose(title, 1)
                Choose(title, 2)
                Submit(title, 'Hosted prison')
                Choose(title, 1)
                Submit(title, 'PORT_NUMBER')
                Next('Host')
            elseif step == 'Finish' then
                assert(#network:GetWorlds() == 2 and #saves:GetWorlds() == 1 and saves:GetWorlds()[1].Id == original)
                title.Actions.ByName.Load:FireActivated()
                Choose(title, 1)
                assert(#title.Menu.Rows == 3)
                print('SESSION_RESTORED')
                Services.MenuService.Quit()
                Next('Done')
            end
        end
    end)
end)
'''


def run(binary, data, profile, renderer="vulkan"):
    prepare(binary, data, profile, renderer=renderer)
    finish_creation(profile)
    startup = profile / 'resources/vfs/scripts/numidium-v2/oblivion/startup.lua'
    check = '''
        local inventory = hud.Inventory
        inventory:ShowBag(false)
        assert(inventory.Menu.Capture and #inventory.Menu.Rows > 1)
        inventory.Menu.Buttons[1]:FireActivated()
        assert(inventory.Menu.Description.Visible)
        inventory.Menu:OnInput('Escape')
        inventory.Menu:OnInput('Escape')
        assert(not inventory.Root.Visible and not inventory.Pause)
        print('INVENTORY_PASSED')
    '''
    mount = '    hud:Mount()'
    startup.write_text(startup.read_text(encoding="utf-8").replace(mount, mount + check), encoding="utf-8")
    scripts = profile / "resources/vfs/scripts/numidium-v2"
    (scripts / "world_ui.v2.lua").write_bytes((binary.parent / "resources/vfs/scripts/numidium-v2/world_ui.v2.lua").read_bytes())
    with socket.socket(type=socket.SOCK_DGRAM) as listener:
        listener.bind(("127.0.0.1", 0))
        port = listener.getsockname()[1]
    (scripts / "startup.v2.lua").write_text(STARTUP.replace("PORT_NUMBER", str(port)), encoding="utf-8")
    for marker in ("SESSION_SAVED", "SESSION_RESTORED"):
        path = profile / (marker + ".log")
        with path.open("w", encoding="utf-8") as log:
            result = subprocess.run([binary, "--replace=config", "--config", profile], cwd=profile,
                                    env={**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE"},
                                    stdout=log, stderr=subprocess.STDOUT, timeout=135)
        text = path.read_text(encoding="utf-8", errors="replace")
        if renderer == "vulkan" and "VSG client scene: live interior" not in text:
            raise SystemExit(f"Vulkan scene missing from {path}")
        if result.returncode or marker not in text or " E] " in text or "SESSION_FAILED" in text:
            raise SystemExit(f"Session test failed ({result.returncode}). See {path}")
        if marker == "SESSION_SAVED":
            assert "INVENTORY_PASSED" in text, path
            # Exercise an actual pre-identity private world and snapshot on the next startup.
            files = list((profile / "userdata/multiplayer/worlds").glob("*/world.sqlite3"))
            assert len(files) == 1
            slots = list((files[0].parent / "snapshots").glob("*.sqlite3"))
            assert len(slots) == 1
            for database in files + slots:
                connection = sqlite3.connect(database)
                try:
                    with connection:
                        assert connection.execute("SELECT game_id FROM world").fetchone() == ("oblivion",)
                        connection.execute("ALTER TABLE world DROP COLUMN game_id")
                        connection.execute("UPDATE world SET version=6")
                finally:
                    connection.close()
        print(marker, flush=True)


SHARED = """
local Services = Numidium.Services
local Run = Services.RunService
local Game = require('scripts.numidium-v2.game')

Run.EngineReady:Connect(function()
    Game.Initialize()
    local title = Game.StartTitle()
    local PauseMenu = require('scripts.numidium-v2.oblivion.ui.pause_menu')
    local pause = PauseMenu.new()
    pause:Mount()
    local network = Services.NetworkService
    local guest = IS_GUEST
    local stage = 'Start'
    local joins, leaves, elapsed = 0, 0, 0
    local launched, airborne, landed = false, false, false
    local character
    local frames = 0

    local function Pick(index)
        assert(title.Menu.Root.Visible and title.Menu.Rows[index])
        title.Menu.Buttons[index]:FireActivated()
    end

    local function Submit(value)
        assert(title.Modal.Entry and title.Modal.Root.Visible)
        title.Modal.Entry.Text = value
        title.Modal.Confirm:FireActivated()
    end

    local function Leave()
        pause.Buttons.Quit:FireActivated()
        pause.Menu.Buttons[1]:FireActivated()
        pause.Dialog.Confirm:FireActivated()
        stage = 'Leaving'
    end

    network.ConnectionFailed:Connect(function(reason)
        print('SESSION_FAILED', reason)
        Services.MenuService.Quit()
    end)
    Run.WorldEntered:Connect(function()
        assert(not network:GetSessionInfo().IsHost == guest)
        assert(not Services.SaveService:CanSnapshot())
        character = character or network:GetCharacterId()
        assert(character == network:GetCharacterId())
        stage = 'Play'
        elapsed = 0
        joins += 1
    end)
    Run.WorldLeft:Connect(function()
        assert(stage == 'Leaving')
        if guest and joins == 1 then
            stage = 'Start'
        else
            print('SHARED_PASSED')
            Services.MenuService.Quit()
            stage = 'Done'
        end
    end)

    Services.PlayerControlService.InputStep:Connect(function(state)
        if guest and stage == 'Play' then
            if joins == 1 then
                local jump = not launched and elapsed > 0.3 and state.Enabled and state.Grounded
                launched = launched or jump
                airborne = airborne or (launched and not state.Grounded)
                landed = landed or (airborne and state.Grounded)
                Services.PlayerControlService:RequestMovement({
                    Forward = if landed then 1 else 0, Right = 0, Run = false, Sneak = false,
                    Jump = jump, Yaw = 0.25, Pitch = 0,
                })
            else
                assert(math.abs(state.Yaw - 0.25) < 0.01, 'Lost guest pose')
            end
            frames += 1
        end
    end)

    Run.PreRender:Connect(function(dt)
        elapsed += dt
        if stage == 'Start' and title.Intro.Playing then
            title.Intro:Advance()
        elseif stage == 'Start' and Run.GetGameState() == 'NoGame' and title.Root.Visible
            and title.Overlay.Visible and not title.StartingGame then
            title.Actions.ByName.Multiplayer:FireActivated()
            if guest then
                Pick(2)
                Submit('127.0.0.1')
                Submit('PORT_NUMBER')
                Submit('')
            else
                Pick(1)
                Pick(1)
                Submit('Shared prison')
                Pick(1)
                Submit('PORT_NUMBER')
            end
            stage = 'Roster'
        elseif stage == 'Roster' and title.Menu.Root.Visible and #title.Menu.Rows > 1 then
            Pick(1)
            if joins == 0 then
                Submit(if guest then 'Traveler' else 'Keeper')
            end
            stage = 'Entering'
        -- Allow MQ01Script's tutorial delay to elapse before opening the host menu.
        elseif stage == 'Play' and elapsed > (if not guest then 4 elseif joins == 1 then 2.5 else 1) then
            assert(#network:GetSessionInfo().Players == (if guest then 2 else 1))
            pause:Open()
            assert(pause.Capture and not pause.Buttons.Save.Root.Visible)
            assert(pause.Heading.Text == 'Menu' and pause.Buttons.MPSession.Root.Visible)
            assert(not Services.UIService:IsPaused())
            if guest then
                assert(frames > 0)
                assert(landed, 'Guest never completed a predicted jump')
                frames = 0
                Leave()
            else
                print('HOST_WAITING')
                stage = 'Waiting'
            end
        elseif stage == 'Waiting' and #network:GetSessionInfo().Players == 2 then
            assert(pause.Capture)
            stage = 'Together'
        elseif stage == 'Together' and #network:GetSessionInfo().Players == 1 then
            leaves += 1
            if leaves == 2 then
                Leave()
            else
                stage = 'Waiting'
            end
        end
    end)
end)
"""


def shared(binary, data, profile, renderer="vulkan", guest_renderer=None, second_binary=None):
    import time

    with socket.socket(type=socket.SOCK_DGRAM) as listener:
        listener.bind(("127.0.0.1", 0))
        port = listener.getsockname()[1]
    host, guest = profile / "host", profile / "guest"
    backends = {host: renderer, guest: guest_renderer or renderer}
    for folder, backend in backends.items():
        folder.mkdir()
        prepare(binary, data, folder, renderer=backend)
        scripts = folder / "resources/vfs/scripts/numidium-v2"
        (scripts / "world_ui.v2.lua").write_bytes((binary.parent / "resources/vfs/scripts/numidium-v2/world_ui.v2.lua").read_bytes())
        finish_creation(folder, shared=True)
        startup = SHARED.replace("PORT_NUMBER", str(port)).replace("IS_GUEST", str(folder == guest).lower())
        (scripts / "startup.v2.lua").write_text(startup, encoding="utf-8")

    def launch(folder):
        with (folder / "client.log").open("w", encoding="utf-8") as output:
            client = second_binary if folder == guest and second_binary else binary
            return subprocess.Popen([client, "--replace=config", "--config", folder], cwd=folder,
                                    env={**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE"},
                                    stdout=output, stderr=subprocess.STDOUT)

    def log(folder):
        return (folder / "client.log").read_text(encoding="utf-8", errors="replace")

    processes = {host: launch(host)}
    try:
        deadline = time.monotonic() + 120
        while time.monotonic() < deadline:
            if guest not in processes and "HOST_WAITING" in log(host):
                processes[guest] = launch(guest)
            for folder, process in processes.items():
                output = log(folder)
                if (" E] " in output or "SESSION_FAILED" in output or "World could not start" in output or
                        (process.poll() is not None and (process.returncode or "SHARED_PASSED" not in output))):
                    raise SystemExit(f"Multiplayer test failed. See {folder / 'client.log'}")
            if len(processes) == 2 and all(process.poll() == 0 for process in processes.values()):
                for folder, backend in backends.items():
                    text = log(folder)
                    if text.count("DIALOGUE_UNPAUSED") != 1:
                        raise SystemExit(f"Expected one unpaused dialogue per character in {folder}")
                    if text.count("QUEST_UNPAUSED") != 1:
                        raise SystemExit(f"Expected one unpaused tutorial per character in {folder}")
                    if backend == "vulkan":
                        if ("VSG client scene: live interior" not in text or "VSG actor parts:" not in text
                                or "VSG legacy depth" in text):
                            raise SystemExit(f"Missing native Vulkan actors in {folder}")
                    elif "VSG client UI ready" in text:
                        raise SystemExit(f"Expected an OpenGL client in {folder}")
                if renderer == "vulkan":
                    # The transient creation model leaves before the host accepts guests.
                    before, _, after = log(host).partition("HOST_WAITING")
                    pattern = r"VSG actor parts: (\d+) skins, (\d+) rigid"
                    baseline = re.findall(pattern, before)[-1:]
                    parts = [(int(s), int(r)) for s, r in baseline + re.findall(pattern, after)]
                    if not baseline:
                        raise SystemExit(f"Missing host actor baseline. See {host}")
                    # Require two complete join/leave cycles, allowing extra updates while assembling a peer.
                    joined = False
                    cycles = 0
                    for skins, rigid in parts[1:]:
                        if skins > parts[0][0] and rigid > parts[0][1]:
                            joined = True
                        elif joined and (skins, rigid) == parts[0]:
                            cycles += 1
                            joined = False
                    if cycles != 2 or parts[-1] != parts[0]:
                        raise SystemExit(f"Missing join or leave transitions {parts}. See {host}")
                print("SHARED_PASSED", flush=True)
                return
            time.sleep(0.25)
        raise SystemExit(f"Multiplayer timed out. See {profile}")
    finally:
        for process in processes.values():
            if process.poll() is None:
                process.kill()
                process.wait()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--renderer", choices=("opengl", "vulkan"), default="vulkan")
    args = parser.parse_args()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="oblivion-sessions-", dir=scratch))
    print(folder, flush=True)
    run(args.numidium.resolve(), args.data.resolve(), folder, args.renderer)
    shared(args.numidium.resolve(), args.data.resolve(), folder, args.renderer)
