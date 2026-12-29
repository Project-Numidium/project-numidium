"""Exercise the shader panel, program edits and a restart in disposable game profiles."""

import argparse
import json
import os
from pathlib import Path
import shutil
import statistics
import subprocess
import tempfile
import time
import uuid

from test_oblivion_scene import prepare as prepare_prison
from test_vsg_streaming import CLIENT, prepare_snapshot


# The copy of the application entry point uses the production panel and preset controller.
DRIVER = """
local panel = Shaders.new(Game)
local lighting = Services.LightingService
local shaders = Services.ShaderService
local started = false
local frame = 0
local phase = 0
local elapsed = 0
local original = Game.LightingProfile.Exposure
local balance = 'shaders/effects/balance.nfx'
local vignette = 'shaders/effects/vignette.nfx'
local test = 'shaders/effects/fixture.nfx'
local restart = RESTART

Services.RunService.WorldEntered:Connect(function() started = true end)
Services.RunService.PreRender:Connect(function(dt)
    if not started then return end
    frame += 1
    elapsed += dt
    if elapsed > 35 then Services.MenuService.Quit() return end
    local p = panel.Profiles
    if frame == 24 then
        assert(Services.UserInputService.ReservedKeyDown)
        panel:OnKeyDown({ScanCodeName = 'F2'})
        assert(Services.UIService:IsInputCaptured())
        assert(p.ById[balance].Stage == 'hdr' and p.ById[vignette].Stage == 'display')
        assert(not p.ById['shaders/effects/other.nfx'])
        if restart then
            assert(p.Applied == 2 and #p.Edit.Chain == 2 and p.Edit.Lighting.Exposure == 2)
            assert(p.Edit.Chain[1].Values.warmth == 0.5)
            p:Select(0)
            assert(p:Apply() and #p.Edit.Chain == 0 and p.Slots[2])
            assert(math.abs(lighting:GetProfile().Exposure - original) < 0.001)
            panel:Close()
            print('NFX_RESTORED')
            Services.MenuService.Quit()
            return
        end
        assert(p.Applied == 0 and #p.Edit.Chain == 0)
        assert(math.abs(lighting:GetProfile().Exposure - original) < 0.001)
    elseif frame == 105 then
        p:Select(2)
        p:Toggle(p.ById[vignette])
        p:Toggle(p.ById[balance])
        assert(p.Edit.Chain[1].Id == balance)
        p.Edit.Chain[1].Values.warmth = 0.5
        p.Edit.Lighting.Exposure = 2
        p:Change()
        assert(p:Apply())
        panel.Effects:FireActivated()
        assert(not pcall(function() shaders:SetChain({{Id = vignette}, {Id = balance}}) end))
        assert(not pcall(function() shaders:SetChain({{Id = balance, Values = {warmth = 10}}}) end))
    elseif frame == 185 then
        local total, passes = shaders:GetTimings()
        if total then assert(#passes == 2) end
        print('NFX_TIMINGS',total,passes[1],passes[2])
        panel.Compare:FireActivated()
        assert(p.Comparing and math.abs(lighting:GetProfile().Exposure - original) < 0.001)
    elseif frame == 211 then
        panel.Compare:FireActivated()
        assert(not p.Comparing and lighting:GetProfile().Exposure == 2)
        p:Toggle(p.ById[test])
        p:Move(test, -1)
        assert(p.Edit.Chain[2].Id == test)
        p:Move(test, 1)
        assert(p.Edit.Chain[3].Id == test)
        print('NFX_EDIT')
        phase = 1
    elseif phase == 1 and p.ById[test].Error then
        assert(p.ById[test].Stage == 'display' and #p.Edit.Chain == 3)
        print('NFX_REJECTED')
        phase = 2
    elseif phase == 2 and not p.ById[test].Error and p.ById[test].Revision == 2 then
        assert(#p.Edit.Chain == 3)
        phase = 3
        frame = 300
    elseif phase == 3 and frame > 315 then
        panel:OnKeyDown({ScanCodeName = 'F2'})
        assert(not panel.Root and #p.Edit.Chain == 2)
        print('NFX_PASSED')
        Services.MenuService.Quit()
    end
end)
"""

BENCHMARK = """
Shaders.new(Game)
local shaders = Services.ShaderService
local monitor = Services.PerformanceService
local block = 0
local elapsed = 0
local effects = {{Id = 'shaders/effects/balance.nfx'}, {Id = 'shaders/effects/vignette.nfx'}}

Services.RunService.WorldEntered:Connect(function()
    shaders:GetEffects()
    shaders:SetProfiling(true)
    monitor:SetMonitoring(true, false, false)
    block = 1
end)
Services.RunService.PreRender:Connect(function(dt)
    if block == 0 then return end
    elapsed += dt
    if elapsed > 5 then
        block += 1
        elapsed = 0
        if block == 5 then
            print('NFX_DONE')
            Services.MenuService.Quit()
            return
        end
        shaders:SetChain(if block == 2 or block == 3 then effects else {})
    elseif elapsed >= 2 then
        local gpu, passes = shaders:GetTimings()
        local frames = monitor:GetSnapshot().FrameTimes
        if gpu and #frames > 0 then
            print('NFX_SAMPLE',block,frames[#frames],gpu,passes[1] or 0,passes[2] or 0)
        end
    end
end)
"""


def benchmark(command, profile, env, entry, source):
    entry.write_text(source.replace("Shaders.new(Game)", BENCHMARK), encoding="utf8")
    log = profile / "benchmark.log"
    env.pop("NUMIDIUM_VSG_CAPTURE_FRAMES")
    with log.open("w", encoding="utf8") as stream:
        subprocess.run(command, cwd=profile, env=env, stdout=stream, stderr=subprocess.STDOUT, timeout=120, check=True)
    text = log.read_text(encoding="utf8", errors="replace")
    rows = [line.split("NFX_SAMPLE\t")[1].split() for line in text.splitlines() if "NFX_SAMPLE\t" in line]
    if "NFX_DONE" not in text or " E] " in text or set(row[0] for row in rows) != set("1234"):
        raise SystemExit(f"Incomplete GPU benchmark. See {log}")
    for blocks, name in (("14", "Default"), ("23", "Color balance + vignette")):
        samples = [list(map(float, row[1:])) for row in rows if row[0] in blocks]
        frames, gpu, hdr, display = zip(*samples)
        if blocks == "14" and (max(hdr) or max(display)):
            raise SystemExit(f"Unexpected shader pass on Default. See {log}")
        print(name, len(samples), "frames, median ms", round(statistics.median(frames), 3),
              "p95 ms", round(statistics.quantiles(frames, n=100)[94], 3),
              "GPU ms", round(statistics.median(gpu), 3), "pass ms", round(statistics.median(hdr), 3),
              round(statistics.median(display), 3))


HEADER = """version: 1
name: Live edit test
stage: display
divisor: 2
---
"""


def run(args, folder, oblivion):
    binary = args.numidium.resolve()
    profile = folder / ("oblivion" if oblivion else "morrowind")
    profile.mkdir()
    if oblivion:
        prepare_prison(binary, args.oblivion.resolve(), profile, skip_menu=True)
    else:
        prepare_snapshot(args, profile)
    scripts = profile / "resources/vfs/scripts/numidium-v2"
    startup = scripts / "startup.v2.lua"
    if oblivion:
        shutil.copyfile(binary.parent / "resources/vfs/scripts/numidium-v2/startup.v2.lua", startup)
    else:
        loader = CLIENT.split("        elseif frame >= 4 then")[0]
        loader = loader.replace("SNAPSHOT", json.dumps(args.snapshot, ensure_ascii=False))
        startup.write_text(loader + "        end\n    end)\nend)\n", encoding="utf8")
    entry = scripts / "shaders.v2.lua"
    source = entry.read_text(encoding="utf8")
    assert source.count("Shaders.new(Game)") == 1
    effects = profile / "data/shaders/effects"
    effects.mkdir(parents=True)
    fixture = effects / "fixture.nfx"
    fixture.write_text(HEADER + "return color;\n", encoding="utf8")
    (effects / "other.nfx").write_text("game: unsupported\n" + HEADER + "return color;\n", encoding="utf8")
    env = dict(os.environ, NUMIDIUM_DEBUG_LEVEL="VERBOSE", TEMP=str(profile), TMP=str(profile),
               NUMIDIUM_VSG_CAPTURE_WORLD_ONLY="1", NUMIDIUM_VSG_CAPTURE_FRAMES="85,165")
    command = [binary, "--replace=config", "--config", profile]
    if oblivion:
        command.append("--skip-menu")
    if args.benchmark:
        return benchmark(command, profile, env, entry, source)
    for restart in (False, True):
        if restart:
            env.pop("NUMIDIUM_VSG_CAPTURE_FRAMES")
        driver = DRIVER.replace("RESTART", str(restart).lower())
        entry.write_text(source.replace("Shaders.new(Game)", driver), encoding="utf8")
        log = profile / ("restart.log" if restart else "client.log")
        with log.open("w", encoding="utf8") as stream:
            proc = subprocess.Popen(command, cwd=profile, env=env, stdout=stream, stderr=subprocess.STDOUT)
            deadline = time.monotonic() + 100
            edited = repaired = False
            try:
                while proc.poll() is None and time.monotonic() < deadline:
                    time.sleep(.15)
                    text = log.read_text(encoding="utf8", errors="replace")
                    if not edited and "NFX_EDIT" in text:
                        fixture.write_text(HEADER + "return invalidName;\n", encoding="utf8")
                        edited = True
                    if not repaired and "NFX_REJECTED" in text:
                        fixture.write_text(HEADER + "return color * 0.95;\n", encoding="utf8")
                        repaired = True
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()
        text = log.read_text(encoding="utf8", errors="replace")
        required = ["NFX_RESTORED"] if restart else ["NFX_PASSED", "VSG NFX passes: 3", "NFX_REJECTED"]
        if proc.returncode or " E] " in text or not all(marker in text for marker in required):
            raise SystemExit(f"Shader test failed. See {log}")
        for line in text.splitlines():
            if "NFX_TIMINGS" in line:
                print(line)
        print(profile.name, "default restored" if restart else "shader checks passed", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--benchmark", action="store_true", help="Time Default and both sample passes in ABBA order")
    parser.add_argument("--profile", type=Path)
    parser.add_argument("--world", type=uuid.UUID)
    parser.add_argument("--snapshot", default="FPSTest")
    parser.add_argument("--oblivion", type=Path, help="Oblivion Data directory")
    options = parser.parse_args()
    if bool(options.profile) != bool(options.world) or not (options.world or options.oblivion):
        parser.error("Supply --profile and --world or --oblivion")
    root = Path(__file__).resolve().parents[1] / "ai-tests"
    root.mkdir(exist_ok=True)
    result = Path(tempfile.mkdtemp(prefix="shaders-", dir=root))
    print(result, flush=True)
    if options.world:
        run(options, result, False)
    if options.oblivion:
        run(options, result, True)
