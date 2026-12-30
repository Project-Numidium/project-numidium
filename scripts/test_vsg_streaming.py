"""Measure exterior travel or perspective switching from a copy of a Morrowind single-player snapshot."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import statistics
import subprocess
import tempfile
import uuid

from test_vsg_interiors import read_frame


CLIENT = """
Numidium.Services.RunService.EngineReady:Connect(function()
    local services = Numidium.Services
    local saves = services.SaveService
    local performance = services.PerformanceService
    local capture = CAPTURE
    local perspective = PERSPECTIVE
    local switches = 0
    local frame = 0
    local elapsed = 0
    local entered = false
    local previous = nil

    services.RunService.WorldEntered:Connect(function()
        entered = true
    end)
    services.NetworkService.ConnectionFailed:Connect(function(reason)
        print('STREAM_FAILED', reason)
        services.MenuService.Quit()
    end)
    services.RunService.PreRender:Connect(function(dt)
        if frame >= 2 and not entered then
            return
        end
        frame += 1
        if frame == 2 then
            local world = saves:GetWorlds()[1]
            local character = saves:GetWorldCharacters(world.Id)[1]
            for _, slot in saves:GetSnapshots(world.Id, character.Id) do
                if slot.Description == SNAPSHOT then
                    print('STREAM_START', slot.Description, slot.Metadata.CellName)
                    assert(saves:PlayWorld(world.Id, character.Id, slot.Id))
                    return
                end
            end
            services.MenuService.Quit()
        elseif frame >= 4 then
            if frame == 4 then
                performance:SetMonitoring(true, true, false)
            end
            local camera = services.CameraService.CurrentCamera
            elapsed += dt
            -- Recreate the viewer while its one-shot map views are idle. A later tile
            -- must be able to draw geometry compiled after the preset switch.
            if REBUILD_MAP and (frame == 6 or frame == 10 or frame == 14) then
                local game = require('scripts.numidium-v2.game')
                local profile = if frame == 10 then game.LightingProfile else game.EnhancedLighting
                services.LightingService:SetProfile(profile)
                print('STREAM_PRESET', frame)
            end
            if perspective then
                if elapsed < 3 then return end
                if switches < 60 and elapsed >= 3 + (switches + 1) * 0.15 then
                    local modes = Numidium.Enum.CameraMode
                    local mode = if camera.Mode == modes.FirstPerson then modes.ThirdPerson else modes.FirstPerson
                    camera.PrimaryMode = mode
                    camera:SetMode(mode, true)
                    switches += 1
                end
            else
                camera.Yaw = 1.57
                camera.Pitch = 0.12
            end
            if capture then
                if frame >= 330 then
                    camera.Yaw = 0
                    camera.Pitch = 0.55
                elseif frame >= 260 then
                    camera.Yaw = 3.14
                elseif frame >= 190 then
                    camera.Yaw = 0
                elseif frame >= 120 then
                    camera.Pitch = -0.6
                end
            end
            local pos = camera.Position
            local cell = tostring(math.floor(pos.X / 8192)) .. ',' .. tostring(math.floor(pos.Y / 8192))
            if previous ~= cell then
                previous = cell
                print('STREAM_CELL', cell, frame)
            end
            local stats = performance:GetSnapshot()
            local times = stats.FrameTimes
            if frame > 60 then
                -- A completed present may be observed one update after a simulation stall.
                print('STREAM_SAMPLE', frame, times[#times], stats.LocalSimulation, stats.Scene, stats.Compile, stats.GPU, stats.GPUMain)
            end
            if (capture and frame >= 395) or (not capture and elapsed >= DURATION) then
                print('STREAM_DONE')
                services.MenuService.Quit()
            end
        end
    end)
end)
"""


def activation_intervals(travel, require_complete=False):
    """Measure the whole transition, including unloads and delayed presents after the last load."""
    cells, intervals = [], []
    started = False
    end = 0
    for line in travel.splitlines():
        if " I] Unloading cell " in line:
            started = True
        elif " I] Loading cell " in line:
            started = True
            cells.append(line.split(" I] Loading cell ", 1)[1])
            end = len(intervals) + 4
        elif started and "STREAM_SAMPLE\t" in line:
            intervals.append(float(line.split("STREAM_SAMPLE\t", 1)[1].split()[1]))
    if require_complete and len(intervals) < end:
        raise SystemExit("Travel ended before the last cell activation finished presenting")
    return cells, intervals[:end]


def prepare_snapshot(args, profile):
    binary = args.numidium.resolve()
    data = profile / "user"
    world = str(args.world)
    source = args.profile / "multiplayer/worlds" / world
    if not (source / "singleplayer").is_file():
        raise SystemExit("Expected a private world")
    shutil.copytree(source, data / "multiplayer/worlds" / world)
    shutil.copyfile(args.profile / "multiplayer-account.id", data / "multiplayer-account.id")
    shutil.copyfile(args.profile / "settings.cfg", profile / "settings.cfg")
    shutil.copytree(binary.parent / "resources", profile / "resources")
    (profile / "data").mkdir()
    source_config = (args.profile / "numidium.cfg").read_text(encoding="utf8")
    config = f"""no-grab=1
user-data="{data.as_posix()}"
data-local="{profile.as_posix()}/data"
resources="{profile.as_posix()}/resources"
fallback=Movies_Company_Logo,missing.bik
"""
    config += "".join(line for line in source_config.splitlines(True)
                      if line.startswith(("content=", "data=", "fallback-archive=")))
    (profile / "numidium.cfg").write_text(config, encoding="utf8")
    return data


def run(args, output, profile):
    binary = args.numidium.resolve()
    data = prepare_snapshot(args, profile)
    scripts = profile / "resources/vfs/scripts/numidium-v2"
    startup = CLIENT.replace("DURATION", str(args.seconds)).replace("CAPTURE", str(args.capture_views).lower())
    startup = startup.replace("PERSPECTIVE", str(args.check_perspective).lower())
    startup = startup.replace("REBUILD_MAP", str(args.check_map_recompile).lower())
    startup = startup.replace("SNAPSHOT", json.dumps(args.snapshot, ensure_ascii=False))
    (scripts / "startup.v2.lua").write_text(startup, encoding="utf8")
    if args.check_map_recompile:
        with (scripts / "world_ui.v2.lua").open("a", encoding="utf8") as world_ui:
            world_ui.write("""
local tileFrame = 0
Numidium.Services.RunService.PreRender:Connect(function()
    tileFrame += 1

    if tileFrame < 120 or tileFrame % 60 ~= 0 then
        return
    end

    local map = Numidium.Services.MapService
    local state = map:GetState()

    if state and state.GridX then
        local x = if tileFrame % 120 == 0 then state.GridX + 1 else state.GridX - 1
        map:GetTile(x, state.GridY)
        map:ExploreTile(x, state.GridY)
    end
end)
""")
    if args.classic:
        with (scripts / "world_ui.v2.lua").open("a", encoding="utf8") as world_ui:
            world_ui.write("\nNumidium.Services.LightingService:SetProfile(nil)\n")
    if args.enhanced:
        with (scripts / "world_ui.v2.lua").open("a", encoding="utf8") as world_ui:
            world_ui.write("\nNumidium.Services.LightingService:SetProfile(Game.EnhancedLighting)\n")
    if not args.capture_views and not args.check_perspective:
        controls = scripts / "morrowind/player_controls.lua"
        text = controls.read_text(encoding="utf8")
        forward = "1"
        if args.check_map_recompile:
            # Let the idle view disappear from the old compile manager before
            # the alternate page buffer is first populated by player travel.
            hook = "function PlayerControls:OnInputStep(state, camera)"
            if text.count(hook) != 1:
                raise SystemExit(f"Missing input step in {controls}")
            text = text.replace(hook, hook + "\n    self.TestSteps = (self.TestSteps or 0) + 1")
            forward = "if self.TestSteps > 50 then 1 else 0"
        for old, new in (("Forward = forward,", f"Forward = {forward},"), ("Run = run,", "Run = true,")):
            if text.count(old) != 1:
                raise SystemExit(f"Unrecognized movement module at {old}")
            text = text.replace(old, new)
        controls.write_text(text, encoding="utf8")
    verbose = args.check_bounce or args.check_water_crossing or args.check_perspective or args.check_map_recompile
    env = dict(os.environ, NUMIDIUM_DEBUG_LEVEL="VERBOSE" if verbose else "INFO",
               NUMIDIUM_STREAM_PROFILE="1",
               TEMP=str(profile), TMP=str(profile))
    frames = (90, 160, 230, 300, 370)
    if args.capture_views:
        env.update(NUMIDIUM_DEBUG_LEVEL="VERBOSE", NUMIDIUM_VSG_CAPTURE_WORLD_ONLY="1",
                   NUMIDIUM_VSG_CAPTURE_FRAMES=",".join(map(str, frames)))
    log = output / "streaming.log"
    with log.open("w", encoding="utf8") as stream:
        subprocess.run([binary, "--replace=config", "--config", profile], cwd=profile, env=env,
                       stdout=stream, stderr=subprocess.STDOUT, timeout=args.seconds * 2 + 90, check=True)
    text = log.read_text(encoding="utf8", errors="replace")
    cells = re.findall(r"STREAM_CELL\s+([\d,-]+)\s+(\d+)", text)
    if args.check_bounce:
        updates = re.findall(r"VSG bounce grid: (\d+) triangles, spacing=(\d+) lights=\d+ scroll=(\d)", text)
        if not updates or "VSG terrain:" not in text or not any(int(n) and scroll == "1" for n, _, scroll in updates):
            raise SystemExit(f"No incremental exterior irradiance updates during travel. See {log}")
        print("GI full builds", sum(s == "0" for _, _, s in updates), "scrolls", sum(s == "1" for _, _, s in updates))
    if args.capture_views:
        if not cells or "STREAM_DONE" not in text or " E] " in text:
            raise SystemExit(f"Could not capture views. See {log}")
        passes = re.findall(r"VSG effects: .*hdr=(\d)", text)
        if not passes or int(passes[-1]) != int(not args.classic):
            raise SystemExit(f"Unexpected HDR state {passes} in {log}")
        print("HDR", passes[-1], "views", frames)
        for frame in frames:
            image = data / f"screenshots/vsg-ui-{frame}.bmp"
            width, height, pixel = read_frame(image)
            levels = [sum(pixel(x, y)) for x in range(width // 8, 7 * width // 8, 8)
                      for y in range(height // 8, 7 * height // 8, 8)]
            if max(levels) == min(levels):
                raise SystemExit(f"Empty world image at frame {frame}")
            shutil.copyfile(image, output / f"view-{frame}.bmp")
        return
    if not cells or "STREAM_DONE" not in text or " E] " in text:
        raise SystemExit(f"Could not verify the run. See {log}")
    if args.check_map_recompile:
        # Check the actual ordering, so a route missing the deferred draw cannot pass.
        before, marker, after = text.rpartition("STREAM_PRESET")
        if not marker or "VSG local map tile:" not in before or before.count("STREAM_PRESET") != 2:
            raise SystemExit(f"Missing initial minimap or preset switches. See {log}")
        rebuilt, paged, streamed = after.partition("VSG paged parts:")
        compilation, tile, _ = streamed.partition("VSG local map tile:")
        if not paged or "VSG effects:" not in rebuilt or "VSG effects:" in compilation:
            raise SystemExit(f"Expected incremental paging after preset switch. See {log}")
        if not tile or "VSG incremental compile:" not in compilation:
            raise SystemExit(f"Missing deferred map draw after incremental compile. See {log}")
        print("Map tiles after preset changes and streaming", streamed.count("VSG local map tile:"))
    if not args.check_perspective and len(cells) < 2:
        raise SystemExit(f"Could not verify a crossing. See {log}")
    samples = [line.split("STREAM_SAMPLE\t")[1].split() for line in text.splitlines() if "STREAM_SAMPLE\t" in line]
    print("Camera cells and frames", cells)
    for i, name in enumerate(("present interval", "local simulation", "scene", "compile"), 1):
        values = [float(row[i]) for row in samples if row[i] != "nil"]
        print(name, "peak ms after warm-up", round(max(values), 2))
        if i == 1:
            percentiles = statistics.quantiles(values, n=100)
            print("sampled intervals", len(values), "median ms", round(statistics.median(values), 2),
                  "p95 ms", round(percentiles[94], 2), "p99 ms", round(percentiles[98], 2))
    for i, name in ((5, "GPU"), (6, "GPU main")):
        values = [float(row[i]) for row in samples if row[i] != "nil"]
        if values:
            print(name, "median ms", round(statistics.median(values), 2))
    warmup, _, travel = text.partition("STREAM_SAMPLE\t")
    travel = travel.partition("STREAM_DONE")[0]
    loaded, intervals = activation_intervals(travel, require_complete=args.min_activations > 0)
    if len(set(loaded)) < args.min_activations:
        raise SystemExit(f"Only {len(set(loaded))} distinct cells activated after warm-up in {log}")
    if "Warning: Tried to add " in travel and "to the scene twice" in travel:
        raise SystemExit(f"Duplicate scene insertion during travel in {log}")
    if intervals:
        print("Activated cells", loaded)
        print("Activation window peak ms", round(max(intervals), 2),
              "over 33.33 ms", sum(value > 1000 / 30 for value in intervals))
    for stage in ("client.load", "client.insert", "renderer.compileBranches",
                  "renderer.exterior", "worker.terrainTextures", "renderer.rebuild"):
        times = re.findall(rf"Streaming {re.escape(stage)} ms=([\d.e+-]+)", travel)
        if times:
            print(stage, "peak logged ms after warm-up", round(max(map(float, times)), 2))
    if (args.check_water_crossing or args.check_perspective) and "Streaming renderer.rebuild " not in warmup:
        raise SystemExit(f"Missing frame graph profiling in {log}")
    if args.check_perspective:
        views = re.findall(r"VSG player perspective: (first|third)", travel)
        if len(views) != 60 or any(a == b for a, b in zip(views, views[1:])):
            raise SystemExit(f"Expected 60 alternating player views, got {views} in {log}")
        # Allow lazy creation on first use. Repeated toggles must reuse both rigs.
        rigs = re.findall(r"Native skeleton (.*?\.1st\.nif) ", travel, re.IGNORECASE)
        if len(rigs) > 1 or "Streaming renderer.rebuild " in travel:
            raise SystemExit(f"Perspective changes rebuilt skeletons or the frame graph in {log}")
        if travel.count("VSG terrain:") > 1:
            raise SystemExit(f"Stationary perspective changes repeatedly replaced terrain in {log}")
        print("Player perspective changes", len(views), "new first-person rigs", len(rigs))
    if args.enhanced and verbose and "accumulate=1 detailFilter=1" not in text:
        raise SystemExit(f"Enhanced lighting not active in {log}")
    if args.check_water_crossing:
        states = re.findall(r"VSG atmosphere: .* underwater=([01])", warmup)
        if not states or not re.search(rf"VSG atmosphere: .* underwater={1 - int(states[-1])}", travel):
            raise SystemExit(f"No water crossing after warm-up in {log}")
        if "Streaming renderer.rebuild " in travel:
            raise SystemExit(f"Frame graph rebuilt during travel in {log}")
    for name in ("geometry reuse", "page buffer reuse", "page input bytes"):
        counts = re.findall(rf"VSG {name}: (\d+) of (\d+)", text)
        # Each alternating scenery branch needs an initial allocation.
        if len(counts) > 2:
            total, possible = (sum(map(int, column)) for column in zip(*counts[2:]))
            print(name, "after first two selections", total, "of", possible)
            if args.check_reuse and name != "page input bytes" and not total:
                raise SystemExit(f"No {name} in {log}")
        elif args.check_reuse:
            raise SystemExit(f"Too few scenery updates for {name} in {log}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--profile", type=Path, required=True)
    parser.add_argument("--world", type=uuid.UUID, required=True)
    parser.add_argument("--snapshot", default="Autosave")
    parser.add_argument("--seconds", type=int, default=16)
    parser.add_argument("--min-activations", type=int, default=0,
                        help="Require at least this many distinct cell loads after warm-up during travel")
    lighting = parser.add_mutually_exclusive_group()
    lighting.add_argument("--enhanced", action="store_true", help="Run with the game's Enhanced lighting profile")
    lighting.add_argument("--classic", action="store_true", help="Reset the lighting profile in the copied client")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--capture-views", action="store_true", help="Capture stationary views instead of timing travel")
    modes.add_argument("--check-perspective", action="store_true",
                       help="Switch perspective 60 times after warm-up and check renderer and skeleton reuse")
    modes.add_argument("--check-map-recompile", action="store_true",
                       help="Switch shader presets before streaming new objects and drawing a later minimap tile")
    modes.add_argument("--check-bounce", action="store_true", help="Require incremental exterior GI during travel")
    modes.add_argument("--check-reuse", action="store_true", help="Require repeated paged scenery updates")
    modes.add_argument("--check-water-crossing", action="store_true",
                       help="Require a route crossing the water surface without rebuilding the frame graph")
    options = parser.parse_args()
    if options.check_bounce:
        if options.classic:
            parser.error("--check-bounce requires Enhanced")
        options.enhanced = True
    if options.check_perspective and options.seconds < 13:
        parser.error("--check-perspective requires at least 13 seconds")
    if options.min_activations < 0 or ((options.capture_views or options.check_perspective) and options.min_activations):
        parser.error("--min-activations requires a nonnegative count and a travel run")
    root = Path(__file__).resolve().parents[1] / "ai-tests"
    root.mkdir(exist_ok=True)
    result = Path(tempfile.mkdtemp(prefix="streaming-", dir=root))
    print(result, flush=True)
    with tempfile.TemporaryDirectory(dir=result) as scratch:
        run(options, result, Path(scratch))
