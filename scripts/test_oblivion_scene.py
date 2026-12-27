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
    local network = Services.NetworkService
    local controls = Services.PlayerControlService
    local entered, left, prepared = 0, 0, 0
    local elapsed = 0
    local leaving = false
    local cancelled = false
    local queued = false
    local timeout = 35

    title:BindSession(network)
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
        elapsed = 0
    end)
    Run.WorldLeft:Connect(function()
        left += 1
        assert(leaving and left == entered and title.Root.Visible)
        leaving = false
    end)
    controls.InputStep:Connect(function(state)
        assert(entered > left and state.CharacterReady)
        if elapsed < 1.5 then
            assert(math.abs(state.Yaw - 1.329) < 0.01)
            return
        end
        controls:RequestMovement({
            Forward = 1, Right = 0, Run = true, Sneak = false, Jump = false,
            Yaw = -math.pi / 2, Pitch = 0,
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

            if previous < 0.5 and elapsed >= 0.5 then
                print('SCENE_MARKER', entered)
            elseif previous < 3.5 and elapsed >= 3.5 then
                print('SCENE_GATE', entered)
            elseif elapsed >= 4.5 then
                leaving = true
                network:Disconnect()
            end
        elseif not title.StartingGame and title.Overlay.Visible and title.Video.PlaybackState == 'Playing' then
            assert(Services.UIService:IsInputCaptured())
            if not queued then
                queued = true
                title:PrepareGame('Cancelled before loading')
                network:Disconnect()
            elseif left == 2 then
                assert(Run.GetGameState() == 'NoGame')
                print('OBLIVION_SCENE_PASSED')
                Services.MenuService.Quit()
            else
                title:PrepareGame('Scene test ' .. tostring(left + 1))
            end
        end
    end)
end)
'''


WORLD = '''
local Services = Numidium.Services
local Vector3 = Numidium.Vector3
local actor = Services.PlayerService.LocalPlayer.Actor
local checked = false
local floor = Services.PhysicsService:Raycast(Vector3.new(568, -54, -80), Vector3.new(568, -54, -140))

assert(floor and floor.Normal.Z > 0.7 and math.abs(floor.Position.Z + 105.33) < 0.5)
print('FLOOR_CONTACT', floor.Position.Z, actor.Position.Z)
Services.RunService.PreRender:Connect(function()
    if checked or actor.Position.X > 365 then
        return
    end

    local eyes = actor.Position + Vector3.new(0, 0, 112)
    local gate = Services.PhysicsService:Raycast(eyes, eyes - Vector3.new(64, 0, 0))

    assert(gate and math.abs(eyes.X - gate.Position.X - actor.CollisionRadius) < 4)
    print('GATE_CONTACT', eyes.X, gate.Position.X)
    checked = true
end)
Services.RunService.Stopping:Connect(function()
    assert(checked)
    print('SCENE_STOPPED')
end)
'''


def prepare(binary, data, profile):
    resources = profile / "resources"
    shutil.copytree(binary.parent / "resources", resources)
    scripts = resources / "vfs/scripts/numidium-v2"
    (scripts / "startup.v2.lua").write_text(STARTUP, encoding="utf-8")
    world = scripts / "world_ui.v2.lua"
    world.write_text(world.read_text(encoding="utf-8") + WORLD, encoding="utf-8")
    # Keep the real loading layer but omit the four startup movies covered by the title test.
    loading = scripts / "oblivion/startup.lua"
    loading.write_text(loading.read_text(encoding="utf-8").replace("if Loading.SkipMenu then", "if true then"),
                       encoding="utf-8")
    (profile / "data").mkdir()
    (profile / "numidium.cfg").write_text(
        f'no-grab=1\nuser-data="{profile.as_posix()}/userdata"\n'
        f'data-local="{profile.as_posix()}/data"\ndata="{data.as_posix()}"\n'
        f'resources="{resources.as_posix()}"\ncontent=Oblivion.esm\n'
        + "".join(f"fallback-archive=Oblivion - {name}.bsa\n" for name in ARCHIVES), encoding="utf-8")
    (profile / "settings.cfg").write_text(
        "[Video]\nresolution x = 960\nresolution y = 720\nwindow maximized = false\nframerate limit = 60\n",
        encoding="utf-8")


def run(binary, data, profile):
    prepare(binary, data, profile)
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
                                                     "Detached interior scene", "GATE_CONTACT", "SCENE_STOPPED"))):
        raise SystemExit(f"Scene test failed ({result.returncode}). See {profile / 'client.log'}")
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
