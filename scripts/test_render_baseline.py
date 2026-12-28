'''Capture two Morrowind save previews and steady frame intervals in isolated client profiles.'''

import argparse
import json
import os
from pathlib import Path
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
        if frame > 180 and frame <= 480 then
            table.insert(samples, string.format('%.4f', dt * 1000))
        elseif frame == 481 then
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


def capture(binary, data, profile, name, cell, renderer="opengl"):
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
    result = subprocess.run([binary, "--replace=config", "--config", profile], cwd=profile,
                            env={**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE",
                                 "NUMIDIUM_OSG_STATS_FILE": str(profile / "stats.txt"),
                                 "NUMIDIUM_OSG_STATS_LIST": "frame_rate;rendering"},
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding="utf-8", errors="replace", timeout=150)
    (profile / "client.log").write_text(result.stdout, encoding="utf-8")
    result.check_returncode()
    if renderer == "vulkan" and (("VSG client scene: live interior" in result.stdout) != (name == "guild")):
        raise SystemExit(f"Unexpected renderer for {name} in {profile}")
    if renderer == "vulkan" and name == "guild" and "VSG actor parts:" not in result.stdout:
        raise SystemExit(f"Missing guild actors in {profile}")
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
    metrics = {"cell": cell, "median_ms": statistics.median(times),
               "p95_ms": statistics.quantiles(times, n=100)[94], "max_ms": max(times)}
    print(name, metrics, flush=True)
    return metrics


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--renderer", choices=("opengl", "vulkan"), default="opengl")
    args = parser.parse_args()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="render-baseline-", dir=scratch))
    print(output, flush=True)
    results = {}
    for name, cell in SCENES.items():
        results[name] = capture(args.numidium.resolve(), args.data.resolve(), output / name, name, cell, args.renderer)
    (output / "timings.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
