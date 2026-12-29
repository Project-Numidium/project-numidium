"""Exercise application diagnostics and time hidden/visible frames in private game profiles."""

import argparse
import os
from pathlib import Path
import re
import shutil
import statistics
import subprocess
import tempfile

import test_oblivion_scene
import test_render_baseline
from test_vsg_interiors import read_frame


# Use the same handler as the application's ReservedKeyDown subscription. Keep the
# diagnostic script in its own application scope, separate from the game and HUD.
CHECK = """
local Services = Numidium.Services
local Run = Services.RunService
local frame = 0
local entered = false
local samples = {}
local function Key(name)
    overlay:OnKeyDown({ScanCodeName = name})
end

Run.WorldEntered:Connect(function()
    entered = true
end)

Run.PreRender:Connect(function(dt)
    if not entered then
        return
    end

    frame += 1
    if frame > 692 then
        Services.MenuService.Quit()
    elseif frame == 1 then
        assert(Services.UserInputService.ReservedKeyDown)
        assert(table.isfrozen(Services.PerformanceService))
        Key('F10')
        assert(overlay.Mode == 0 and not overlay.Resources)
    elseif frame == 181 then
        Key('F3')
    elseif frame == 241 then
        assert(overlay.Mode == 1 and string.find(overlay.Fps.Text, '%d'))
        assert(not Services.PerformanceService:GetSnapshot().GPU)
        Key('F3')
    elseif frame == 301 then
        assert(overlay.Mode == 2 and overlay.Bars[60].Visible)
        Key('F3')
        Key('F4')
    elseif frame == 480 then
        local s = Services.PerformanceService:GetSnapshot()
        assert(table.isfrozen(s) and table.isfrozen(s.Resources) and table.isfrozen(s.FrameTimes))
        assert(#s.FrameTimes == 120 and s.Width > 0 and #s.Device > 0)
        assert(s.ClientPreRender and s.Scene and s.RecordSubmit)
        local sum = 0
        for _, interval in ipairs(s.FrameTimes) do
            assert(interval > 0 and interval < math.huge)
            sum += interval
        end
        overlay:ShowFrames(s)
        assert(overlay.Fps.Text == string.format('%.1f FPS', 120000 / sum))
        assert(overlay.Interval.Text == string.format('%.2f ms', sum / 120))
        assert(s.Resources.Queued and s.Resources.Workers and s.Resources['Image Count'])
        assert(overlay.Mode == 3 and overlay.Resources)
        if s.GPU then
            local sum = s.GPUPrepare + s.GPUShadows + s.GPUReflection + s.GPUMain
            assert(s.GPU > 0 and math.abs(sum - s.GPU) < 0.001)
        end
        if Services.ContentService.GetGameId() == 'morrowind' then
            assert(s.Cascades > 0 and s.Pages > 0 and s.TerrainChunks > 0)
        end
        assert(s.Visible > 0 and s.Culled > 0 and s.Visible + s.Culled <= s.Placements + s.ModelPlacements)
        assert(s.Triangles > 0 and s.Draws > 0 and s.Draws <= s.Runs)
        print('STATS_OK', s.Device, s.GPU, s.LocalSimulation, s.RigidBodyPhysics, s.Visible, s.Triangles)
        Key('F3')
        assert(overlay.Mode == 0 and overlay.Resources)
    elseif frame == 510 then
        Key('F4')
        local s = Services.PerformanceService:GetSnapshot()
        assert(not overlay.UpdateConnection and not s.Resources and not s.GPU and #s.FrameTimes == 0)
    elseif frame == 691 then
        for start = 1, #samples, 30 do
            print('DIAGNOSTIC_INTERVALS ' .. table.concat(samples, ',', start, start + 29))
        end
        print('DIAGNOSTICS_PASSED')
        Services.MenuService.Quit()
    end
    if (frame > 60 and frame <= 180) or (frame > 360 and frame <= 480) or (frame > 570 and frame <= 690) then
        table.insert(samples, string.format('%.4f', dt * 1000))
    end
end)
"""


# Mount a second application screen *after* the panels. A large widget ZIndex
# cannot protect one MyGUI root when another root takes the foreground.
TITLE = """
local Game = require('scripts.numidium-v2.game')
local Services = Numidium.Services
Services.RunService.EngineReady:Connect(function()
    Game.Initialize()
    local frame = 0
    local title

    Services.RunService.PreRender:Connect(function()
        frame += 1
        if frame == 10 then
            title = Game.StartTitle()
            title.Intro:Advance()
        elseif frame == 25 then
            title.Actions.ByName.Exit:FireActivated()
        elseif frame == 100 then
            assert(title.ExitDialog.Root.Visible)
            assert(Services.UIService:GetFocusedWidget() == title.ExitDialog.Cancel.Root)
            print('TITLE_OVERLAY_OK')
            Services.MenuService.Quit()
        end
    end)
end)
"""


def check_panels(profile, frame, left, right):
    width, _, pixel = read_frame(profile / f"userdata/screenshots/vsg-ui-{frame}.bmp")

    def matches(x, y, color):
        return all(abs(value - expected) < 5 for value, expected in zip(pixel(x, y), color))

    active = sum(matches(9, y, (103, 229, 190)) for y in (20, 145, 350))
    resources = matches(width - 307, 48, (131, 200, 255))
    if active != left or resources != right:
        raise SystemExit(f"Unexpected panels in {profile} frame {frame}: {active}, {resources}")


def run_title(binary, data, profile):
    profile.mkdir()
    test_oblivion_scene.prepare(binary, data, profile)
    scripts = profile / "resources/vfs/scripts/numidium-v2"
    (scripts / "startup.v2.lua").write_text(TITLE, encoding="utf-8")
    entry = scripts / "diagnostics.v2.lua"
    entry.write_text(entry.read_text(encoding="utf-8").replace("    Diagnostics.new()", """
    local overlay = Diagnostics.new()
    overlay:OnKeyDown({ScanCodeName = 'F3'})
    overlay:OnKeyDown({ScanCodeName = 'F4'})
    assert(not pcall(function()
        Numidium.Services.UIService:CaptureInput(Numidium.UI.Root)
    end))
"""), encoding="utf-8")
    env = dict(os.environ, NUMIDIUM_DEBUG_LEVEL="VERBOSE",
               NUMIDIUM_VSG_CAPTURE_FRAMES=",".join(map(str, range(60, 501, 30))))
    env.pop("NUMIDIUM_VSG_CAPTURE_WORLD_ONLY", None)
    log = profile / "client.log"
    with log.open("w", encoding="utf-8") as out:
        subprocess.run([binary, "--replace=config", "--config", profile], cwd=profile, env=env,
                       stdout=out, stderr=subprocess.STDOUT, timeout=35, check=True)
    text = log.read_text(encoding="utf-8", errors="replace")
    frames = re.findall(r"VSG captured UI frame (\d+)", text)
    if " E] " in text or "TITLE_OVERLAY_OK" not in text or not frames:
        raise SystemExit(f"Title overlay or menu focus failed in {log}")
    check_panels(profile, frames[-1], 1, True)
    print("Title and exit dialog overlay passed", flush=True)


def run(binary, data, profile, oblivion):
    profile.mkdir()
    command = [binary, "--replace=config", "--config", profile]
    scripts = profile / "resources/vfs/scripts/numidium-v2"
    if oblivion:
        test_oblivion_scene.prepare(binary, data, profile, skip_menu=True)
        command.append("--skip-menu")
        shutil.copyfile(binary.parent / "resources/vfs/scripts/numidium-v2/startup.v2.lua", scripts / "startup.v2.lua")
    else:
        entry = test_render_baseline.prepare(binary, data, profile, "seyda", test_render_baseline.SCENES["seyda"], "vulkan")
        source = entry.read_text(encoding="utf-8")
        entry.write_text(source[:source.index("        frame += 1")] + "    end)\nend)\n", encoding="utf-8")
        with (profile / "settings.cfg").open("a", encoding="utf-8") as settings:
            settings.write("[Camera]\nviewing distance = 30484\n[Terrain]\ndistant terrain = true\n"
                           "object paging = true\nobject paging active grid = true\n"
                           "[Water]\nshader = true\nreflection detail = 2\n"
                           "[Shadows]\nenable shadows = true\nobject shadows = true\nterrain shadows = true\n")
    with (scripts / "world_ui.v2.lua").open("a", encoding="utf-8") as world_ui:
        world_ui.write("""
local profile = table.clone(Game.LightingProfile)
profile.SunScattering = nil
profile.SkyLight = nil
LightingService:SetProfile(profile)
for _, field in { 'SunScattering', 'SkyLight' } do
    for _, invalid in { -0.1, 1.1, 0 / 0 } do
        profile[field] = invalid
        assert(not pcall(function()
            LightingService:SetProfile(profile)
        end))
    end
    profile[field] = nil
end
LightingService:SetProfile(Game.LightingProfile)
print('LIGHTING_PROFILE_OK')
""")
    entry = scripts / "diagnostics.v2.lua"
    source = entry.read_text(encoding="utf-8")
    entry.write_text(source.replace("    Diagnostics.new()", "    local overlay = Diagnostics.new()\n" + CHECK),
                     encoding="utf-8")
    env = dict(os.environ, NUMIDIUM_DEBUG_LEVEL="VERBOSE", NUMIDIUM_VSG_CAPTURE_WORLD_ONLY="1",
               NUMIDIUM_VSG_CAPTURE_FRAMES="120,220,280,440,500,640", TEMP=str(profile), TMP=str(profile))
    env.pop("NUMIDIUM_VSG_PROFILE", None)
    log = profile / "client.log"
    with log.open("w", encoding="utf-8") as out:
        subprocess.run(command, cwd=profile, env=env, stdout=out, stderr=subprocess.STDOUT, timeout=90, check=True)
    text = log.read_text(encoding="utf-8", errors="replace")
    if " E] " in text or "STATS_OK" not in text or "DIAGNOSTICS_PASSED" not in text or "Quitting peacefully" not in text:
        raise SystemExit(f"Diagnostics failed in {log}")
    if "LIGHTING_PROFILE_OK" not in text or not re.search(r"VSG effects: .* hdr=1", text):
        raise SystemExit(f"World lighting profile was not applied in {log}")
    # Probe both accent rails to verify panel visibility independently of world art.
    for frame, left, right in ((120, 0, False), (220, 1, False), (280, 2, False),
                               (440, 3, True), (500, 0, True), (640, 0, False)):
        check_panels(profile, frame, left, right)
    times = [float(x) for values in re.findall(r"DIAGNOSTIC_INTERVALS ([\d.,]+)", text) for x in values.split(",")]
    if len(times) != 360:
        raise SystemExit(f"Incomplete frame timings in {log}")
    print(profile.name, "median ms before, during, after", [round(statistics.median(times[i:i + 120]), 3)
                                                           for i in range(0, 360, 120)], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--oblivion", type=Path, required=True)
    args = parser.parse_args()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="vsg-diagnostics-", dir=scratch))
    print(folder, flush=True)
    run_title(args.numidium.resolve(), args.oblivion.resolve(), folder / "Title")
    run(args.numidium.resolve(), args.data.resolve(), folder / "Morrowind", False)
    run(args.numidium.resolve(), args.oblivion.resolve(), folder / "Oblivion", True)
