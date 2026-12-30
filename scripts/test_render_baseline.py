'''Capture two Morrowind save previews and steady frame intervals in isolated client profiles.'''

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import sqlite3
import statistics
import subprocess
import tempfile

SCENES = {"guild": "Balmora, Guild of Mages", "seyda": "Esm3ExteriorCell:-2:-9"}

STARTUP = '''
local Services = Numidium.Services

Services.RunService.EngineReady:Connect(function()
    assert(Services.ContentService.GetGameId() == 'morrowind')
    local Network = Services.NetworkService
    local frame = 0
    local samples = {}
    local entered = false

    Services.RunService.WorldEntered:Connect(function()
        entered = true
        frame = 0
        print("BASELINE_ENTERED")
    end)

    Network.ConnectionFailed:Connect(function(reason)
        print('Baseline connection failed', reason)
        Services.MenuService.Quit()
    end)
    Services.RunService.PreRender:Connect(function(dt)
        if not entered then
            if frame == 0 then
                frame = 1
                Network:StartSinglePlayer('CELL')
            end
            return
        end

        frame += 1
        if frame == 180 then
            print("BASELINE_SAMPLE_BEGIN")
        elseif frame > 180 and frame <= 480 then
            table.insert(samples, string.format('%.4f', dt * 1000))
        elseif frame == 481 then
            print("BASELINE_SAMPLE_END")
            local camera = Services.CameraService.CurrentCamera
            local eye = camera.Position

            print(string.format('BASELINE_CAMERA %.6f,%.6f,%.6f,%.6f,%.6f,%.6f',
                eye.X, eye.Y, eye.Z, camera.Yaw, camera.Pitch, math.deg(camera.FieldOfView)))
            for start = 1, #samples, 30 do
                print('FRAME_INTERVALS ' .. table.concat(samples, ',', start, start + 29))
            end
            local saved, reason = Services.SaveService:SaveSnapshot('Render baseline', 'Manual')
            if not saved then
                print('Baseline save failed', reason)
                Services.MenuService.Quit()
            end
        elseif frame == 510 then
            Services.MenuService.Quit()
        end
    end)
end)
'''


def prepare(binary, data, profile, name, cell, renderer):
    resources = profile / "resources"
    shutil.copytree(binary.parent / "resources", resources)
    entry = resources / "vfs/scripts/numidium-v2/startup.v2.lua"
    entry.write_text(STARTUP.replace("CELL", cell), encoding="utf-8")
    # Pin only the test client's presentation. A random rainstorm changes both lighting and draw cost.
    if name == "seyda":
        weather = entry.parent / "morrowind/weather_controller.lua"
        hook = "function WeatherController:OnWeatherChanged(state)"
        source = weather.read_text(encoding="utf-8")
        if source.count(hook) != 1:
            raise SystemExit("Cannot set up the exterior weather fixture")
        override = """
    if state then
        state = {
            Current = WeatherService:GetProfiles()[1],
            TransitionProgress = 0,
            WindDirection = Vector3.new(0, 1, 0),
        }
        print('BASELINE_WEATHER ' .. state.Current.RecordId)
    end"""
        weather.write_text(source.replace(hook, hook + override), encoding="utf-8")
    (profile / "data").mkdir()
    archives = "".join(f"fallback-archive={name}.bsa\n" for name in ("Morrowind", "Tribunal", "Bloodmoon")
                       if (data / f"{name}.bsa").exists())
    (profile / "numidium.cfg").write_text(
        f'renderer={renderer}\nrandom-seed=42\nno-grab=1\nuser-data="{profile.as_posix()}/userdata"\ndata-local="{profile.as_posix()}/data"\n'
        f'data="{data.as_posix()}"\nresources="{resources.as_posix()}"\n'
        'content=Morrowind.esm\n' + archives, encoding="utf-8")
    (profile / "settings.cfg").write_text(
        "[Video]\nresolution x = 1280\nresolution y = 720\nwindow maximized = false\nframerate limit = 0\n",
        encoding="utf-8")
    return entry


EFFECTS = '''
        if frame == 30 then
            local renderer = Services.RenderService
            local Vector3 = Numidium.Vector3
            local point = assert(renderer:WorldPointFromViewport(0.5, 0.5, 150))
            shot = renderer:CreateModel('w/magic_target_frost.nif')
            shot:SetPose(point, Vector3.new(0, 1, 0), 0)
            shot:SetLight(Vector3.new(0.4, 0.7, 1), 300)
            enchanted = renderer:CreateModel('w/w_knife_iron.nif')
            enchanted:SetGlow(Vector3.new(1, 0.5, 0.2))
            enchanted:SetPose(point, Vector3.new(1, 0, 0), 0)
        elseif frame == 60 then
            local renderer = Services.RenderService
            local Vector3 = Numidium.Vector3
            local point = assert(renderer:WorldPointFromViewport(0.5, 0.5, 150))

            shot:Destroy()
            shot = renderer:CreateModel('e/vfx_pattern02.nif')
            shot:Attach('Dummy01', 'w/magic_target_frost.nif')
            shot:Attach('Dummy02', 'w/magic_target_frost.nif')
            shot:SetPose(point, Vector3.new(0, 1, 0), 0.2, -1)
            shot:SetLight(Vector3.new(0.4, 0.7, 1), 66)
            renderer:PlayEffectAt('vfx_defaulthit.nif', point, 1)
        elseif frame > 60 and frame < 100 then
            local point = assert(Services.RenderService:WorldPointFromViewport(0.5, 0.5, 150))
            local age = (frame - 60) / 60

            enchanted:SetPose(point, Numidium.Vector3.new(1, 0, 0), age)
            shot:SetPose(point, Numidium.Vector3.new(0, 1, 0), age + 0.2, -2 * math.pi * age)
        elseif frame == 100 then
            enchanted:Destroy()
            enchanted = nil
            shot:Destroy()
            shot = nil
        elseif frame == 101 and settle < 2.5 then
            -- The hit animation expires in simulation time. Keep its teardown out of the timing window.
            settle += dt
            frame = 100
        end
'''


def capture(binary, data, profile, name, cell, renderer="vulkan", visibility=None, shader_water=False, effects=False,
            capture_frame=True, monitor=None, reconstruction=False, atmosphere=False, cascades=3):
    entry = prepare(binary, data, profile, name, cell, renderer)
    if reconstruction:
        with (profile / "settings.cfg").open("a", encoding="utf-8") as settings:
            settings.write("[Video]\nrender scale = 0.75\ntemporal antialiasing = true\n")
    if shader_water:
        with (profile / "settings.cfg").open("a", encoding="utf-8") as settings:
            settings.write("[Water]\nshader = true\n")
    if effects:
        source = entry.read_text(encoding="utf-8")
        setup = """if frame == 1 then
            local game = require('scripts.numidium-v2.game')
            Services.LightingService:SetProfile(game.EnhancedLighting)
        end
        """
        entry.write_text(source.replace('if frame == 180 then', setup + 'if frame == 180 then'), encoding="utf-8")
        if name == "guild":
            source = entry.read_text(encoding="utf-8").replace(
                "local samples = {}", "local samples = {}\n    local shot\n    local enchanted\n    local settle = 0")
            entry.write_text(source.replace("        frame += 1", "        frame += 1" + EFFECTS), encoding="utf-8")
        with (profile / "settings.cfg").open("a", encoding="utf-8") as settings:
            settings.write("[Water]\nshader = true\nrefraction = true\nreflection detail = 4\nrtt size = 512\n"
                           "[Shadows]\nenable shadows = true\nenable indoor shadows = true\nobject shadows = true\nactor shadows = true\n"
                           f"number of shadow maps = {cascades}\n"
                           "terrain shadows = true\nshadow map resolution = 1024\nmaximum shadow map distance = 4096\n"
                           "[Post Processing]\nenabled = true\nchain = adjustments\n")
            if atmosphere:
                settings.write("[Fog]\nexponential fog = true\nsky blending = true\nsky blending start = 0.45\n"
                               "sky rtt resolution = 320 180\n"
                               "[Shadows]\nsplit point uniform logarithmic ratio = 0.7\nsplit point bias = 8\n"
                               "use front face culling = true\nnormal offset distance = 1.5\n"
                               "polygon offset factor = 1.25\npolygon offset units = 3\n")
    env = os.environ.copy()
    if not capture_frame:
        env.pop("NUMIDIUM_VSG_CAPTURE_FRAMES", None)
    elif (effects or reconstruction) and renderer == "vulkan":
        env["NUMIDIUM_VSG_CAPTURE_WORLD_ONLY"] = "1"
        frames = env.get("NUMIDIUM_VSG_CAPTURE_FRAMES", "").split(",")
        env["NUMIDIUM_VSG_CAPTURE_FRAMES"] = ",".join(filter(None, [*frames, "480"]))
    if visibility:
        for key in ("NUMIDIUM_VSG_DIRECT", "NUMIDIUM_VSG_NO_OCCLUSION"):
            env.pop(key, None)
        if visibility == "direct":
            env["NUMIDIUM_VSG_DIRECT"] = "1"
        if visibility == "frustum":
            env["NUMIDIUM_VSG_NO_OCCLUSION"] = "1"
        env["NUMIDIUM_VSG_PROFILE"] = "1"
    command = [binary, "--replace=config", "--config", profile]
    env.update(NUMIDIUM_DEBUG_LEVEL="VERBOSE", NUMIDIUM_OSG_STATS_FILE=str(profile / "stats.txt"),
               NUMIDIUM_OSG_STATS_LIST="frame_rate;rendering")
    if monitor:
        result = monitor(command, profile, env, renderer)
    else:
        result = subprocess.run(command, cwd=profile, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                encoding="utf-8", errors="replace", timeout=150)
    (profile / "client.log").write_text(result.stdout, encoding="utf-8")
    result.check_returncode()
    scene = "exterior" if name == "seyda" else "interior"
    if renderer == "vulkan" and f"VSG client scene: live {scene}" not in result.stdout:
        raise SystemExit(f"Unexpected renderer for {name} in {profile}")
    if renderer == "vulkan" and name == "seyda" and (
            not re.search(r"VSG terrain: [1-9]\d* chunks", result.stdout) or "VSG atmosphere:" not in result.stdout):
        raise SystemExit(f"Missing landscape or atmosphere in {profile}")
    if renderer == "vulkan" and name == "guild" and "VSG actor parts:" not in result.stdout:
        raise SystemExit(f"Missing guild actors in {profile}")
    if name in ("seyda", "cave") and renderer == "vulkan" and not (effects or shader_water):
        if "VSG animated surface:" not in result.stdout:
            raise SystemExit(f"Missing animated water textures in {profile}")
    if effects and renderer == "vulkan":
        passes = "water=1 reflection=512 shadow=1024" if name in ("seyda", "cave") else "water=0 reflection=0 shadow=1024"
        sky = "320x180" if atmosphere and name == "seyda" else "0x0"
        expected = f"VSG effects: {passes} post=1 cascades={cascades} sky={sky}"
        if not any(expected in line and "bloom=1" in line for line in result.stdout.splitlines()) or (
                "VSG skipped unsupported" in result.stdout):
            raise SystemExit(f"Expected effects passes missing in {profile}")
        if name == "guild":
            roots = re.findall(r"VSG effect roots: (\d+)", result.stdout)
            if "2" not in roots or "3" not in roots or roots[-1] != "0":
                raise SystemExit(f"Unexpected projectile and impact lifecycle {roots} in {profile}")
    if renderer == "vulkan":
        if "VSG client UI ready with native Vulkan targets" not in result.stdout:
            raise SystemExit(f"Missing native Vulkan presentation in {profile}")
        if "Unregistered VSG UI target" in result.stdout or "VSG local map tile:" not in result.stdout:
            raise SystemExit(f"Missing Vulkan UI targets in {profile}")
    if reconstruction and "world=960x540 temporal=1" not in result.stdout:
        raise SystemExit(f"Missing temporal reconstruction in {profile}")
    if (effects or reconstruction) and renderer == "vulkan" and capture_frame:
        from test_vsg_interiors import read_frame
        w, h, rgb = read_frame(profile / "userdata/screenshots/vsg-ui-480.bmp")
        colors = {rgb(x, y) for x in range(0, w, 13) for y in range(0, h, 13)}
        if len(colors) < 100 or (w, h) != (1280, 720):
            raise SystemExit(f"Unexpected effects output in {profile}")
    samples = [line.split("FRAME_INTERVALS ")[1] for line in result.stdout.splitlines() if "FRAME_INTERVALS " in line]
    snapshots = list(profile.glob("userdata/**/snapshots/*.sqlite3"))
    if len(samples) != 10 or len(snapshots) != 1 or " E] " in result.stdout:
        raise SystemExit(f"Check {profile / 'client.log'} for startup or snapshot errors")
    if name == "seyda" and "baseline_weather clear" not in result.stdout.lower():
        raise SystemExit(f"Exterior weather did not initialize in {profile}")
    times = [float(value) for batch in samples for value in batch.split(",")]
    if len(times) != 300 or min(times) <= 0:
        raise SystemExit(f"Invalid frame times in {profile}")
    with sqlite3.connect(snapshots[0].as_uri() + "?mode=ro", uri=True) as db:
        image, = db.execute("SELECT image FROM preview").fetchone()
    if not image or not image.startswith(b"\xff\xd8"):
        raise SystemExit(f"No JPEG preview in {snapshots[0]}")
    (profile.parent / f"{name}.jpg").write_bytes(image)
    camera = re.search(r"BASELINE_CAMERA ([-0-9.,]+)", result.stdout)
    if not camera or len(camera[1].split(",")) != 6:
        raise SystemExit(f"Missing camera transform in {profile}")
    percentiles = statistics.quantiles(times, n=100)
    metrics = {"cell": cell, "camera": list(map(float, camera[1].split(","))),
               "median_ms": statistics.median(times), "p95_ms": percentiles[94], "p99_ms": percentiles[98],
               "max_ms": max(times), "over_16_67_ms": sum(t > 1000 / 60 for t in times),
               "over_33_33_ms": sum(t > 1000 / 30 for t in times)}
    if visibility:
        world = result.stdout.split(f"VSG client scene: live {scene}", 1)[1]
        if "VSG legacy depth" in world:
            raise SystemExit(f"Unexpected full-frame depth import in {profile}")
        batches = re.search(r"VSG visibility: (\d+) placements in (\d+) indirect batches, (\d+) occluder", result.stdout)
        if visibility == "direct":
            if batches:
                raise SystemExit("Direct draw override was ignored")
        else:
            if not batches:
                raise SystemExit(f"Missing GPU visibility pass in {profile}")
            placements, draws, triangles = map(int, batches.groups())
            if not 0 < draws <= placements or (triangles > 0) != (visibility == "hierarchical"):
                raise SystemExit(f"Unexpected visibility workload in {profile}")
            metrics.update(placements=placements, draws=draws, occluders=triangles)
        timings = re.findall(r"VSG mean ms \(\d+ frames\) (.*)", world)
        if len(timings) < 2:
            raise SystemExit(f"Missing steady presentation timings in {profile}")
        metrics["last_window_ms"] = {k: float(v) for k, v in (field.split("=") for field in timings[-1].split())}
    print(name, metrics, flush=True)
    return metrics


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--renderer", choices=("opengl", "vulkan"), default="vulkan")
    # Additional targeted scenes stay out of the paired performance baseline.
    scenes = {**SCENES, "cave": "Addamasartus"}
    parser.add_argument("--scene", choices=scenes)
    parser.add_argument("--visibility", choices=("direct", "frustum", "hierarchical"),
                        help="Check the selected VSG visibility path and collect presentation timings")
    parser.add_argument("--shader-water", action="store_true",
                        help="Use the OpenGL water shader instead of the default animated water textures")
    parser.add_argument("--reconstruction", action="store_true", help="Test temporal AA and 75% world scale")
    parser.add_argument("--effects", action="store_true",
                        help="Enable matching water, shadow and post settings on either renderer")
    parser.add_argument("--atmosphere", action="store_true",
                        help="Exercise exponential fog, sky blending and non-default shadow settings with --effects")
    parser.add_argument("--cascades", type=int, choices=range(1, 9), default=3,
                        help="Number of shadow map layers for --effects")
    parser.add_argument("--no-frame-capture", action="store_true",
                        help="Skip Vulkan frame readback during timing runs. Save previews are still checked.")
    args = parser.parse_args()
    if (args.atmosphere or args.cascades != 3) and not args.effects:
        parser.error("--atmosphere and --cascades require --effects")
    if args.effects and args.shader_water:
        parser.error("--effects already enables shader water")
    if args.shader_water and args.renderer != "opengl":
        parser.error("--shader-water selects the OpenGL reference material")
    if args.reconstruction and args.renderer != "vulkan":
        parser.error("--reconstruction requires --renderer vulkan")
    if args.visibility and args.renderer != "vulkan":
        parser.error("--visibility requires --renderer vulkan")
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="render-baseline-", dir=scratch))
    print(output, flush=True)
    results = {}
    selected = {args.scene: scenes[args.scene]} if args.scene else SCENES
    for name, cell in selected.items():
        results[name] = capture(args.numidium.resolve(), args.data.resolve(), output / name, name, cell,
                                args.renderer, args.visibility, args.shader_water, args.effects, not args.no_frame_capture,
                                reconstruction=args.reconstruction, atmosphere=args.atmosphere, cascades=args.cascades)
    (output / "timings.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
