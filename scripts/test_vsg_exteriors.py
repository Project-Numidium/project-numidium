'''Travel through Seyda Neen and neighboring cells with the real terrain and object pagers.'''

import argparse
import ctypes
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

from test_render_baseline import prepare, SCENES
from test_vsg_interiors import read_frame


SERVER = '''
local Services = Numidium.Services
local elapsed = 0
local step = 0
local route = {
    {-1, -9},
    {-1, -8},
    {-2, -8},
    {-2, -9},
}

Services.RunService.Heartbeat:Connect(function(dt)
    local player = Services.PlayerService:GetPlayers()[1]

    if not player or step >= #route * CYCLES + 2 then
        return
    end

    elapsed += dt

    if elapsed < 1.5 then
        return
    end

    elapsed = 0
    step += 1
    if step == 1 and NIGHT then
        local clock = Services.TimeService
        assert(clock:PassTime('Travel', 24 - clock:GetTime().Hour))
        print('PAGE_MIDNIGHT', clock:GetTime().Hour)
    end

    local cell

    if step == #route * CYCLES + 1 then
        cell = 'Balmora, Guild of Mages'
    elseif step == #route * CYCLES + 2 then
        cell = 'Esm3ExteriorCell:-2:-9'
    else
        local row = route[(step - 1) % #route + 1]
        cell = string.format('Esm3ExteriorCell:%d:%d', row[1], row[2])
    end

    assert(Services.SimulationService:TeleportPlayer(player, cell), cell)
    print('PAGE_TRAVEL', step, cell)
end)
'''

CLIENT = '''
local Services = Numidium.Services
local entered = false
local started = false
local seconds = 0
local seenInterior = false
local returned = 0
local elapsed = 0

local function OnDisconnect(reason)
    print('EXTERIOR_DISCONNECT', reason)
    Services.MenuService.Quit()
end

Services.RunService.WorldEntered:Connect(function()
    entered = true
end)

Services.RunService.PreRender:Connect(function(dt)
    if not entered then
        if not started then
            started = true
            Services.NetworkService.ConnectionFailed:Connect(OnDisconnect)
            Services.NetworkService.Disconnected:Connect(OnDisconnect)
            Services.NetworkService:StartSinglePlayer('Esm3ExteriorCell:-2:-9')
        end

        return
    end

    local camera = Services.CameraService.CurrentCamera
    local eye = camera.Position
    seconds += dt
    elapsed += dt

    if elapsed > 0.5 then
        print('PAGE_EYE', eye)
        elapsed = 0
    end

    if eye.Y > -20000 and seconds > 4 then
        seenInterior = true
    elseif seenInterior and eye.Y < -65536 and eye.X < -8192 then
        returned += 1

        if returned == 20 then
            print('EXTERIOR_RETURNED')
            Services.MenuService.Quit()
        end
    elseif seconds > 12 * CYCLES + 15 then
        Services.MenuService.Quit()
    end
end)
'''

WEATHER = '''
    local seconds = 0
    Services.RunService.PreRender:Connect(function(dt)
        seconds += dt

        if self.State and seconds > 2 and seconds < 9 then
            local blend = math.clamp((seconds - 2) / 3, 0, 1)
            RenderService:PresentWeather({
                Current = 'Clear',
                Next = 'Rain',
                Blend = blend,
                Wind = Vector3.new(0, 1, 0),
                NextWind = Vector3.new(0, 1, 0),
                UseNextEffects = blend > 0.5,
                Intensity = blend,
                CloudBlend = blend,
                Flash = 0,
            })
        elseif self.State and seconds >= 9 then
            self:Present(0, 0)
        end
    end)
'''


def resident_mb(process):
    if sys.platform == "win32":
        # PROCESS_MEMORY_COUNTERS begins with two DWORDs and eight SIZE_T values.
        counters = (ctypes.c_size_t * 10)()
        size = ctypes.sizeof(counters)
        handle = ctypes.c_void_p(int(process._handle))
        if ctypes.windll.psapi.GetProcessMemoryInfo(handle, counters, size):
            return counters[8 // ctypes.sizeof(ctypes.c_size_t) + 1] // 1048576
    elif sys.platform.startswith("linux"):
        status = Path(f"/proc/{process.pid}/statm")
        if status.exists():
            return int(status.read_text().split()[1]) * os.sysconf("SC_PAGE_SIZE") // 1048576
    return None


def check(binary, data, profile, cycles, renderer, night=False, effects=False):
    entry = prepare(binary, data, profile, "seyda", SCENES["seyda"], renderer)
    entry.write_text(CLIENT.replace("CYCLES", str(cycles)), encoding="utf-8")
    weather = entry.parent / "morrowind/weather_controller.lua"
    source = weather.read_text(encoding="utf-8")
    hook = "function WeatherController:Mount()"
    weather.write_text(source.replace(hook, hook + WEATHER), encoding="utf-8")
    (profile / "data/travel.nscripts").write_text("SERVER: travel.v2.lua\n", encoding="utf-8")
    route = SERVER.replace("CYCLES", str(cycles)).replace("and NIGHT", "and " + str(night).lower())
    (profile / "data/travel.v2.lua").write_text(route, encoding="utf-8")
    with (profile / "numidium.cfg").open("a", encoding="utf-8") as cfg:
        cfg.write("content=travel.nscripts\n")
    with (profile / "settings.cfg").open("a", encoding="utf-8") as settings:
        settings.write("[Camera]\nviewing distance = 20000\n[Terrain]\ndistant terrain = true\n"
                       "object paging = true\nobject paging active grid = true\n")

        if effects:
            settings.write("[Water]\nshader = true\nrefraction = true\nreflection detail = 4\nrtt size = 512\n"
                           "[Shadows]\nenable shadows = true\nobject shadows = true\nactor shadows = true\n"
                           "terrain shadows = true\nnumber of shadow maps = 3\nshadow map resolution = 1024\n"
                           "[Fog]\nradial fog = true\nsky blending = true\nsky rtt resolution = 512 256\n")

    log = profile / "client.log"
    samples = []
    frames = ",".join(str(i) for i in range(90, 2500, 50))
    env = {**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE", "NUMIDIUM_VSG_CAPTURE_WORLD_ONLY": "1",
           "NUMIDIUM_VSG_CAPTURE_FRAMES": frames}
    with log.open("w", encoding="utf-8") as output, (profile / "memory.csv").open("w", encoding="utf-8") as memory:
        memory.write("seconds,resident_mib\n")
        start = time.monotonic()
        with subprocess.Popen([binary, "--replace=config", "--config", profile], cwd=profile, env=env,
                              stdout=output, stderr=subprocess.STDOUT) as process:
            while process.poll() is None:
                elapsed = time.monotonic() - start
                if elapsed > 120 + cycles * 30:
                    process.kill()
                    raise SystemExit(f"Travel timed out. See {profile}")
                resident = resident_mb(process)
                if resident:
                    samples.append(resident)
                    memory.write(f"{elapsed:.2f},{resident}\n")
                    memory.flush()
                time.sleep(0.5)
    duration = time.monotonic() - start
    text = log.read_text(encoding="utf-8", errors="replace")
    if (process.returncode or " E] " in text or "EXTERIOR_RETURNED" not in text
            or text.count("PAGE_TRAVEL") != 4 * cycles + 2):
        reason = re.search(r"EXTERIOR_DISCONNECT[ \t]+([^\n]*)", text)
        detail = f" ({reason[1]})" if reason else ""
        raise SystemExit(f"Travel failed{detail}. See {log}")
    eyes = re.findall(r"PAGE_EYE\s+Vector3\(([-\d.]+), ([-\d.]+),", text)
    visited = {(int(float(x) // 8192), int(float(y) // 8192)) for x, y in eyes}
    if not {(-2, -9), (-2, -8), (-1, -9), (-1, -8)} <= visited:
        raise SystemExit(f"Missing client cell visits {visited}. See {log}")
    if renderer == "vulkan":
        if effects and not re.search(r"VSG effects: water=1 reflection=512 shadow=1024 .*cascades=3 sky=512x256", text):
            raise SystemExit(f"Missing water, sky or shadow passes in {log}")
        if night and ("PAGE_MIDNIGHT" not in text or not re.search(r"VSG star field parts: [1-9]\d*", text)):
            raise SystemExit(f"Missing authored night sky in {log}")
        if night and not re.search(r"VSG atmosphere: .* moons=[a-z_]+,[a-z_]+", text):
            raise SystemExit(f"Missing lunar phase textures in {log}")
        pages = re.findall(r"VSG terrain: (\d+) chunks, (\d+) reused, (\d+) object pages", text)
        if not any(int(n) and int(m) for n, _, m in pages) or "VSG paged parts:" not in text:
            raise SystemExit(f"Missing terrain or paged objects in {log}")
        # The stock route has many copies of the same static materials. Catch one
        # descriptor set per draw even on hardware fast enough to hide the stall.
        materials = re.findall(r"VSG paged material sets: (\d+) cached, (\d+) reused", text)
        if not any(int(cached) > 0 and int(reused) > 0 for cached, reused in materials):
            raise SystemExit(f"No shared paged material bindings in {log}")
        if not re.search(r"VSG atmosphere: .*next=\S+ water=1", text) or "VSG client scene: live interior" not in text:
            raise SystemExit(f"Missing weather or cell transition in {log}")
        rain = text.split("next=textures/tx_sky_rainy.dds", 1)
        if len(rain) != 2 or not re.search(r"VSG live particles: [1-9]\d* weather", rain[1]):
            raise SystemExit(f"Rain did not produce any live VSG particles in {log}")
        after_guild = text.rsplit("VSG client scene: live interior", 1)[-1]
        if "VSG client scene: live exterior" not in after_guild or not re.search(r"VSG terrain: [1-9]\d* chunks", after_guild):
            raise SystemExit(f"Landscape did not resume after interior in {log}")
        if not any(0 < int(reused) < int(n) for n, reused, _ in pages):
            raise SystemExit(f"No partial reuse across terrain selections in {log}")
        # On this stock route, cell changes and weather can rebuild actor draws.
        # Advancing the enchantment textures must not recompile the scene every frame.
        rebuilds = text.count("VSG actor parts:")
        if rebuilds > 5 * len(pages):
            raise SystemExit(f"Excessive actor rebuilds ({rebuilds} for {len(pages)} terrain updates) in {log}")
        # Read swapchain pixels only after the first populated selection. Ignore the HUD and loading screens.
        start = re.search(r"VSG terrain: [1-9]\d* chunks", text)
        frames = re.findall(r"VSG captured UI frame (\d+)", text[start.end():])
        views = set()
        for frame in frames:
            w, h, rgb = read_frame(profile / "userdata/screenshots" / f"vsg-ui-{frame}.bmp")
            view = tuple(rgb(x, y) for y in range(h // 8, 7 * h // 8, 24)
                         for x in range(w // 8, 7 * w // 8, 24))
            if len(set(view)) > 100:
                views.add(view)
        if len(views) < 2:
            raise SystemExit(f"Blank or frozen landscape in {profile}")
        print("Terrain updates", len(pages), "peak chunks", max(int(p[0]) for p in pages),
              "distinct views", len(views), "actor rebuilds", rebuilds)
    print("Travel passed", 4 * cycles + 2, f"moves in {duration:.1f}s, peak resident MiB", max(samples, default=None))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--cycles", type=int, default=3)
    parser.add_argument("--renderer", choices=("opengl", "vulkan"), default="vulkan")
    parser.add_argument("--night", action="store_true", help="Advance the server clock to midnight during travel")
    parser.add_argument("--effects", action="store_true", help="Enable sky blending, cascades and shader water during travel")
    args = parser.parse_args()
    if args.cycles < 1:
        parser.error("--cycles must be positive")
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="vsg-exterior-", dir=scratch))
    print(folder, flush=True)
    check(args.numidium.resolve(), args.data.resolve(), folder, args.cycles, args.renderer, args.night, args.effects)
