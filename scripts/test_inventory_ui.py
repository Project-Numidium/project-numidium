"""Exercise the trusted world UI with a separate Morrowind profile and resource tree."""

import argparse
import os
import re
from pathlib import Path
import shutil
import sqlite3
import struct
import subprocess
import tempfile
import sys


rest_scenarios = ("rest", "wait", "wake", "enemy")


def write_chargen_prompt(profile, scenario):
    # A temporary override of Main opens the actual MWScript prompt without walking the tutorial.
    def subrecord(tag, value):
        return struct.pack("<4sI", tag, len(value)) + value

    def record(tag, value):
        return struct.pack("<4sIII", tag, len(value), 0, 0) + value

    count = 2 if scenario in ("presets", "inventory", *rest_scenarios) else 1
    header = subrecord(b"HEDR", struct.pack("<fI32s256sI", 1.3, 0, b"", b"", count))
    header += subrecord(b"MAST", b"Morrowind.esm\0") + subrecord(b"DATA", bytes(8))
    script = subrecord(b"SCHD", struct.pack("<32s5I", b"Main", 0, 0, 0, 0, 0))
    command = {
        "wake": (
            'short ticks\nset ticks to ticks + 1\nif (ticks == 15)\nEnableRest\n"active_de_p_bed_04"->ShowRestMenu\nendif\n'
            'if (GetPCSleep == 0)\nreturn\nendif\nWakeUpPC\nEnableMapMenu'
        ),
        "rest": "EnableRest",
        "wait": "EnableRest",
        "enemy": 'EnableRest\n"Caius Cosades"->StartCombat Player',
        "reader": 'Player->AddItem "bk_firmament" 1',
        "inventory": (
            'EnableInventoryMenu\nPlayer->AddItem "ingred_bread_01" 3\n'
            'Player->AddItem "iron_helmet" 1'
        ),
        # Grant the heavy weapons after the moving attack so the test actor can walk.
        "weapons": (
            'short ticks\nset ticks to ticks + 1\nif (ticks == 1)\nEnableInventoryMenu\n'
            'EnablePlayerControls\nEnablePlayerFighting\nPlayer->AddItem "chargen dagger" 1\n'
            'Player->AddItem "torch" 1\nendif\n'
            'if (ticks < 160)\nreturn\nendif\n'
        ) + "\n".join(
            f'Player->AddItem "{name}" 1' for name in (
                "iron longsword", "iron claymore", "iron club", "iron warhammer",
                "steel staff", "iron spear", "iron war axe", "iron battle axe", "long bow",
                "steel crossbow", "iron throwing knife",
            )
        ),
        "preview": 'EnableInventoryMenu\nEnableMapMenu\nEnableStatsMenu\nEnableMagicMenu',
        "map": 'EnableInventoryMenu\nEnableMapMenu\nShowMap "Balmora"',
        "equipment": (
            'EnableInventoryMenu\nEnableStatsMenu\nEnableMagicMenu\nEnableMapMenu\n'
            'Player->AddItem "ring_keley" 1\nPlayer->AddItem "iron_helmet" 1\nPlayer->AddItem "iron dagger" 1\n'
            'Player->AddItem "expensive_shirt_01" 1\n'
            'Player->AddItem "pick_apprentice_01" 1\nPlayer->AddItem "probe_apprentice_01" 1\n'
            'Player->AddItem "sc_hellfire" 1\n'
            'Player->AddItem "bk_firmament" 1\nPlayer->AddItem "ingred_bread_01" 3'
        ),
        "race": "EnableRaceMenu",
        "birthsign": "EnableBirthMenu",
        "review": "EnableStatReviewMenu",
        "private_review": "EnableStatReviewMenu",
        "pause": (
            'short ticks\nset ticks to ticks + 1\n'
            'if (ticks == 6)\nPlayer->Say "vo\\a\\f\\Atk_AF001.mp3" "First test subtitle"\nendif\n'
            'if (ticks == 16)\nPlayer->Say "vo\\a\\f\\Atk_AF002.mp3" "Second test subtitle"\nendif\n'
            'if (ticks < 26)\nreturn\nendif\n'
            'Journal "A1_1_FindSpymaster" 1\nJournal "A1_1_FindSpymaster" 1\n'
            'MessageBox "Test bottom notification"\nMessageBox "Test pause" "Ok"'
        ),
    }.get(scenario, "EnableClassMenu")
    script += subrecord(b"SCTX", f"begin Main\n{command}\nStopScript Main\nend Main\n".encode())
    plugin = record(b"TES3", header) + record(b"SCPT", script)
    if scenario in rest_scenarios:
        cell = subrecord(b"NAME", b"Balmora, Caius Cosades' House\0")
        cell += subrecord(b"DATA", struct.pack("<3i", 5 if scenario in ("wait", "wake") else 1, 0, 0))
        plugin += record(b"CELL", cell)
    if scenario == "inventory":
        # Place the crate beside the entry on SERVER. A console-spawned reference is local to the renderer.
        cell = subrecord(b"NAME", b"Balmora, Caius Cosades' House\0")
        cell += subrecord(b"DATA", struct.pack("<3i", 1, 0, 0))
        cell += subrecord(b"FRMR", struct.pack("<I", 1)) + subrecord(b"NAME", b"crate_02\0")
        cell += subrecord(b"DATA", struct.pack("<6f", 173, -263, 70, 0, 0, 0))
        # Keep the pickup targets in view above the crate, clear of room geometry.
        for index, x in enumerate((153, 193), 2):
            cell += subrecord(b"FRMR", struct.pack("<I", index)) + subrecord(b"NAME", b"bk_firmament\0")
            cell += subrecord(b"DATA", struct.pack("<6f", x, -267, 194, 0, 0, 0))
            cell += subrecord(b"FRMR", struct.pack("<I", index + 2)) + subrecord(b"NAME", b"ingred_bread_01\0")
            cell += subrecord(b"NAM9", struct.pack("<i", 3))
            cell += subrecord(b"DATA", struct.pack("<6f", x, -267, 212, 0, 0, 0))
        plugin += record(b"CELL", cell)
    if scenario == "presets":
        # A playable plugin class with no matching levelup texture.
        custom = subrecord(b"NAME", b"test_scout\0") + subrecord(b"FNAM", b"Z-Test Scout\0")
        # Two favorites, combat, five minor/major pairs, playable and services.
        custom += subrecord(b"CLDT", struct.pack("<15i", 0, 3, 0, 5, 0, 6, 1, 7, 2, 8, 3, 9, 4, 1, 0))
        plugin += record(b"CLAS", custom)

    folder = profile / "data"
    folder.mkdir()
    (folder / "chargen-test.naddon").write_bytes(plugin)


def check_exploration_save(profile):
    maps = list((profile / "userdata/maps").glob("*/*.sqlite3"))
    if len(maps) != 1:
        raise SystemExit("Expected one character exploration database")
    db = sqlite3.connect(maps[0].resolve().as_uri() + "?mode=ro", uri=True)
    try:
        if db.execute("PRAGMA integrity_check").fetchall() != [("ok",)]:
            raise SystemExit("Damaged exploration database")
        if not db.execute("SELECT 1 FROM tile WHERE length(fog) > 0").fetchone():
            raise SystemExit("Missing saved exploration tile")
        overlay = db.execute("SELECT png FROM overlay WHERE id=1").fetchone()
        if not overlay or not overlay[0].startswith(b"\x89PNG\r\n\x1a\n") or not overlay[0].endswith(b"IEND\xaeB\x60\x82"):
            raise SystemExit("Missing or incomplete exploration PNG")
    finally:
        db.close()


def run_game(binary, data, profile, scenario, *, full_intro=False, join_port=None, check_run=None,
             renderer="vulkan", scale=1.0, resume_renderer=None, second_binary=None):
    # Never install a test script in the player's trusted resource directory.
    resources = profile / "resources"
    shutil.copytree(binary.parent / "resources", resources)
    entry = resources / "vfs/scripts/numidium-v2"
    fixture = Path(__file__).parent / "data/inventory_ui"

    chargen = scenario in ("race", "class", "presets", "interview", "birthsign", "review")
    death_session = scenario in ("private_death", "host_death", "death")
    private = scenario in ("pause", "private_review", "equipment", "weapons", "map", "preview")
    console_start = scenario in ("inventory", "greeting", *rest_scenarios)
    plugin = ""
    if chargen or private or scenario in ("reader", "inventory", *rest_scenarios):
        write_chargen_prompt(profile, scenario)
        plugin = "content=chargen-test.naddon\n"
    if death_session or scenario in rest_scenarios:
        folder = profile / "data"
        folder.mkdir(exist_ok=True)
        name = "death" if death_session else "rest"
        (folder / f"{name}.nscripts").write_text(f"SERVER: {name}_server.v2.lua\n", encoding="utf-8")
        shutil.copyfile(fixture / f"{name}_server.v2.lua", folder / f"{name}_server.v2.lua")
        plugin += f"content={name}.nscripts\n"

    if death_session:
        if scenario == "death":
            # A fresh private world without a snapshot should open the pause menu directly.
            shutil.copyfile(fixture / "death.v2.lua", entry / "startup.v2.lua")
        else:
            shutil.copyfile(fixture / "death_controls.v2.lua", entry / "controls.v2.lua")
            shutil.copyfile(fixture / "death_world.v2.lua", entry / "world_ui.v2.lua")
            startup = (fixture / "death_session.v2.lua").read_text(encoding="utf-8")
            (entry / "startup.v2.lua").write_text(
                startup.replace("local hosted = false", f"local hosted = {str(scenario == 'host_death').lower()}"),
                encoding="utf-8")
        (entry / "pause.v2.lua").write_text("", encoding="utf-8")
    elif private:
        startup = (fixture / "private.v2.lua").read_text(encoding="utf-8")
        if scenario == "map":
            startup = startup.replace("Balmora, Guild of Mages", "Esm3ExteriorCell:-2:-9")
            startup = startup.replace("local saveMap = false", "local saveMap = true")
        if scenario == "weapons":
            startup = startup.replace("frames == 490", "frames == 950")
            shutil.copyfile(fixture / "weapon_controls.v2.lua", entry / "controls.v2.lua")
        (entry / "startup.v2.lua").write_text(startup, encoding="utf-8")
        if scenario in ("pause", "equipment", "weapons", "map", "preview"):
            shutil.copyfile(fixture / f"{scenario}.v2.lua", entry / "world_ui.v2.lua")
        else:
            review = (fixture / "review.v2.lua").read_text(encoding="utf-8")
            (entry / "world_ui.v2.lua").write_text(review.replace("local private = false", "local private = true"), encoding="utf-8")
    elif scenario == "review":
        host = (fixture / "host.v2.lua").read_text(encoding="utf-8").replace("frames == 270", "frames == 490")
        (entry / "startup.v2.lua").write_text(host, encoding="utf-8")
        shutil.copyfile(fixture / "review.v2.lua", entry / "world_ui.v2.lua")
    elif scenario in ("multiplayer", "locations", "dialogue"):
        shutil.copyfile(fixture / f"{scenario}.v2.lua", entry / "startup.v2.lua")
    elif not console_start:
        host = (fixture / "host.v2.lua").read_text(encoding="utf-8")
        if scenario == "reader":
            host = host.replace("frames == 270", "frames == 660")
        if scenario == "network":
            host = host.replace("frames == 270", "frames == 360")
            if join_port is not None:
                host = re.sub(r"        local saved = .*\n        NetworkService:Host\(.*\)",
                              f"        NetworkService:Join('127.0.0.1', {int(join_port)})", host)
                if "NetworkService:Join(" not in host or "NetworkService:Host(" in host:
                    raise RuntimeError("Expected a dedicated loopback join")
            shutil.copyfile(fixture / "animation_controls.v2.lua", entry / "controls.v2.lua")
        if scenario == "singleplayer":
            shutil.copyfile(fixture / "pause_menu.v2.lua", entry / "pause.v2.lua")
            host = (fixture / "singleplayer.v2.lua").read_text(encoding="utf-8")
            with (entry / "loading.v2.lua").open("a", encoding="utf-8") as loading:
                loading.write((fixture / "loading.v2.lua").read_text(encoding="utf-8"))
            if full_intro:
                host = host.replace("local skipIntro = true", "local skipIntro = false")
        if scenario == "skipmenu":
            host = (binary.parent / "resources/vfs/scripts/numidium-v2/startup.v2.lua").read_text(encoding="utf-8")
            host += """
local frames = 0
Numidium.Services.RunService.PreRender:Connect(function()
    frames += 1
    if frames == 300 then
        Numidium.Services.MenuService.Quit()
    end
end)
"""
        if scenario == "exterior":
            host = host.replace("Balmora, Guild of Mages", "Esm3ExteriorCell:-2:-2")
        (entry / "startup.v2.lua").write_text(host, encoding="utf-8")
        script = f"{scenario}.v2.lua" if chargen or scenario == "reader" else "network.v2.lua"
        shutil.copyfile(fixture / script, entry / "world_ui.v2.lua")
    else:
        shutil.copyfile(fixture / "startup.v2.lua", entry / "startup.v2.lua")
        if scenario in rest_scenarios:
            startup = entry / "startup.v2.lua"
            startup.write_text(startup.read_text(encoding="utf-8").replace("frames == 75", "frames == 240"), encoding="utf-8")
            script = (fixture / "rest.v2.lua").read_text(encoding="utf-8")
            script = script.replace('local scenario = "Rest"', f'local scenario = "{scenario.title()}"')
            (entry / "world_ui.v2.lua").write_text(script, encoding="utf-8")
        else:
            name = "world_ui" if scenario == "inventory" else scenario
            shutil.copyfile(fixture / f"{name}.v2.lua", entry / "world_ui.v2.lua")

    # Test entries use menu and control services that become available at EngineReady.
    def on_ready(path, prefix=""):
        source = path.read_text(encoding="utf-8")
        path.write_text(prefix + "\nNumidium.Services.RunService.EngineReady:Connect(function()\n"
                        + source + "\nend)\n", encoding="utf-8")

    if scenario != "skipmenu":
        prefix = (fixture / "lifecycle.v2.lua").read_text(encoding="utf-8") if scenario == "singleplayer" else ""
        on_ready(entry / "startup.v2.lua", prefix)
    if scenario in ("private_death", "host_death", "network", "weapons"):
        on_ready(entry / "controls.v2.lua")

    commands = profile / "spawn.txt"
    commands.write_text({
        "inventory": 'MessageBox "Native notification test"\n',
        "greeting": '"Caius Cosades"->ForceGreeting\n',
    }.get(scenario, ""), encoding="utf-8")
    start = "start=Balmora, Caius Cosades' House\n" if console_start else ""
    questions = ""
    if scenario == "interview":
        config = (binary.parent / "numidium.cfg").read_text(encoding="utf-8")
        questions = "".join(line for line in config.splitlines(keepends=True) if line.startswith("fallback=Question_"))

    company_movie = ""
    if scenario in ("singleplayer", "skipmenu"):
        company_movie = "bethesda logo.bik"
    elif scenario == "network":
        company_movie = "missing-test-movie.bik"
    movie_setting = f"fallback=Movies_Company_Logo,{company_movie}\n" if company_movie else ""
    # Weather preloading requests the snow and blizzard particle models even for an interior start.
    weather_archive = "fallback-archive=Bloodmoon.bsa\n" if (data / "Bloodmoon.bsa").is_file() else ""

    (profile / "numidium.cfg").write_text(
        f'skip-menu={int(console_start or scenario == "skipmenu")}\nno-grab=1\n'
        f'renderer={renderer}\n{start}'
        f'user-data="{profile.as_posix()}/userdata"\n'
        f'data-local="{profile.as_posix()}/data"\n'
        f'data="{data.as_posix()}"\n'
        f'resources="{resources.as_posix()}"\n'
        'content=Morrowind.esm\nfallback-archive=Morrowind.bsa\n'
        f'{weather_archive}{plugin}{questions}{movie_setting}'
        f'script-run={commands.as_posix()}\n',
        encoding="utf-8",
    )
    (profile / "settings.cfg").write_text(
        "[Video]\nresolution x = 800\nresolution y = 600\nwindow maximized = false\nframerate limit = 60\n"
        # Legacy profiles must not be able to disable map zoom.
        + ("[Map]\nallow zooming = false\n" if scenario == "map" else "")
        + ("[Saves]\nautosave = false\n" if scenario == "wake" else "")
        + ("[GUI]\ntooltip delay = 0.1\n" if scenario == "class" else "")
        + (f"[GUI]\nscaling factor = {scale}\n" if scenario == "preview" else "")
        + ("[GUI]\nsubtitles = true\n" if scenario in ("singleplayer", "pause") else "")
        + ("[Windows]\ninventory pin = true\n" if scenario == "singleplayer" else ""), encoding="utf-8"
    )
    game = subprocess.run(
        [binary, "--replace=config", "--config", profile], cwd=profile,
        env={**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE"} if scenario in ("singleplayer", "skipmenu") else None,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        encoding="utf-8",
        errors="replace",
        timeout=150 if full_intro else 90,
    )
    errors = ("CLIENT scripts/numidium-v2/", "Luau loading screen:", "Combat simulation failed:", "Lua API v2 UI callback:", "CLIENT world UI:", "Luau callback disconnected:", "World simulation step failed:", "Rest interrupted by script error", "RigGeometry rendering with no skeleton")
    marker = {"inventory": "INVENTORY_UI_PASSED", "private_review": "REVIEW_PASSED"}.get(
        scenario, f"{scenario.upper()}_PASSED"
    )
    if company_movie:
        should_play = scenario == "singleplayer" and (data / "Video" / company_movie).is_file()
        missing = scenario != "skipmenu" and not should_play
        playback = f"Lua API v2 UI video: video/{company_movie}"
        skipped = f"Startup movie not found: video/{company_movie}"
        if (game.stdout.count(playback) != int(should_play) or game.stdout.count(skipped) != int(missing)
                or (should_play and game.stdout.index(playback) > game.stdout.find("CLIENT_READY"))):
            print(game.stdout)
            raise SystemExit("Unexpected startup movie playback or missing-file handling")
    if scenario in rest_scenarios:
        saves = list((profile / "userdata").rglob("snapshots/*.sqlite3"))
        if len(saves) != (1 if scenario in ("rest", "wait") else 0):
            print(game.stdout)
            raise SystemExit(f"Unexpected {scenario} autosaves: {saves}")
        for save in saves:
            db = sqlite3.connect(save.resolve().as_uri() + "?mode=ro", uri=True)
            try:
                assert db.execute("SELECT kind FROM slot").fetchone() == ("Auto",)
            finally:
                db.close()
    if death_session:
        expected = ["PLAYER_DEATH_EVENT"]
        if scenario != "death":
            expected.append("FULL_BODY_DEATH")
        if scenario == "host_death":
            expected.extend(["SHIP_RESPAWN", "JAIL_MARKER_RESPAWN"])
        if any(message not in game.stdout for message in expected) or "DEATH_SESSION_FAILED" in game.stdout:
            print(game.stdout)
            raise SystemExit("Character death test failed")
    if check_run:
        check_run(scenario, game.stdout)
    if scenario == "network" and "ANIMATION_PASSED" not in game.stdout:
        print(game.stdout)
        raise SystemExit("Player animation test failed")
    if scenario == "singleplayer":
        if "PAUSE_MENU_PASSED" not in game.stdout:
            print(game.stdout)
            raise SystemExit("Private pause menu test failed")
        if game.stdout.count("CLIENT_READY") != 1 or game.stdout.count("CLIENT_WORLD_LEFT") != 1:
            print(game.stdout)
            raise SystemExit("CLIENT application lifecycle failed")
        # Ignore the application startup splash. New must commit its own splash before the next menu frame.
        _, requested, after_request = game.stdout.partition("NEW_GAME_REQUESTED")
        first_frame, next_frame, _ = after_request.partition("NEW_GAME_NEXT_FRAME")
        if not requested or not next_frame or "Showing Luau loading screen with splash artwork" not in first_frame:
            print(game.stdout)
            raise SystemExit("New did not show the loading screen on the request frame")
        loading, prepared, gameplay = after_request.partition("NEW_GAME_PREPARED")
        if "LOADING_PANEL_READY" not in loading:
            print(game.stdout)
            raise SystemExit("The loading script did not lay out the shared progress panel")
        progress = [float(value) for value in re.findall(r"World loading ([0-9.]+)%", loading)]
        if (not prepared or len(progress) < 4 or progress[0] != 0 or progress[-1] != 100
                or progress != sorted(progress) or loading.count("Showing Luau loading screen") != 1
                or "Showing Luau loading screen" in gameplay.partition(marker)[0]):
            print(game.stdout)
            raise SystemExit("Expected one continuous load before the new-game intro")
        if not re.search(r"WORLD_START_SECONDS\s+0(?:\.0+)?\s", gameplay):
            print(game.stdout)
            raise SystemExit("World simulation advanced before the intro ended")
        if (data / "Video/mw_intro.bik").exists() and "NEW_GAME_INTRO" not in gameplay:
            print(game.stdout)
            raise SystemExit("Expected the new-game intro after world preparation")
        if "RETURNED_TO_TITLE" not in game.stdout:
            print(game.stdout)
            raise SystemExit("Return to title failed")
    if game.returncode or marker not in game.stdout or any(error in game.stdout for error in errors):
        print(game.stdout)
        raise SystemExit("Inventory UI test failed")
    print(marker if scenario != "skipmenu" else "SKIP_MENU_PASSED")
    if scenario == "map":
        check_exploration_save(profile)
    if chargen or scenario in ("singleplayer", "map"):
        command = [second_binary or binary, "--replace=config", "--config", profile]
        if resume_renderer:
            command.append(f"--renderer={resume_renderer}")
        replay = subprocess.run(
            command, cwd=profile, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            encoding="utf-8", errors="replace", timeout=90,
        )
        if replay.returncode or marker not in replay.stdout or "RESUMED_WORLD" not in replay.stdout or any(
            error in replay.stdout for error in errors
        ):
            print(replay.stdout)
            raise SystemExit("World resume test failed")
        if check_run:
            check_run("resume", replay.stdout)
        print("RESUMED_WORLD")
        if scenario == "map":
            check_exploration_save(profile)


if __name__ == "__main__":
    sys.stdout.reconfigure(errors="backslashreplace")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True, help="Built Project Numidium executable")
    parser.add_argument("--data", type=Path, required=True, help="Morrowind Data Files directory")
    parser.add_argument("--network", action="store_true", help="Test embedded multiplayer instead of private worlds")
    parser.add_argument("--full-intro", action="store_true", help="Wait for the Morrowind intro to end without skipping")
    parser.add_argument("--race", action="store_true", help="Test the Morrowind character appearance dialog")
    parser.add_argument("--class-menu", action="store_true", help="Test generated, preset and custom classes and persistence")
    parser.add_argument("--birthsign", action="store_true", help="Test birthsign artwork, effects, Back and persistence")
    parser.add_argument("--review", action="store_true", help="Test character review, editing and confirmation")
    parser.add_argument("--dialogue", action="store_true", help="Test dialogue layout, choices, links and scrolling")
    parser.add_argument("--locations", action="store_true", help="Test exterior save previews and cell names")
    parser.add_argument("--death", action="store_true", help="Test private death and hosted respawns")
    parser.add_argument("--pause", action="store_true", help="Test private pauses and uninterrupted hosting")
    parser.add_argument("--weapons", action="store_true", help="Check drawn weapon poses with the stock animations")
    parser.add_argument("--map", action="store_true", help="Check map exploration, discovery and resume")
    parser.add_argument("--equipment", action="store_true", help="Check inventory layout and paper doll interaction")
    parser.add_argument("--reader", action="store_true", help="Test illustrated books and scrolls")
    args = parser.parse_args()
    scenarios = ("inventory", "greeting", *rest_scenarios)
    if args.network:
        scenarios = ("singleplayer", "skipmenu", "network", "exterior", "multiplayer")
    if args.full_intro:
        scenarios = ("singleplayer",)
    if args.race:
        scenarios = ("race",)
    if args.class_menu:
        scenarios = ("interview", "presets", "class")
    if args.birthsign:
        scenarios = ("birthsign",)
    if args.review:
        scenarios = ("review",)
    if args.pause:
        scenarios = ("pause", "private_review", "review", "death")
    if args.dialogue:
        scenarios = ("dialogue",)
    if args.locations:
        scenarios = ("locations",)
    if args.death:
        scenarios = ("private_death", "host_death", "death")
    if args.weapons:
        scenarios = ("weapons",)
    if args.map:
        scenarios = ("map",)
    if args.equipment:
        scenarios = ("equipment",)
    if args.reader:
        scenarios = ("reader",)
    for scenario in scenarios:
        with tempfile.TemporaryDirectory(prefix=f"numidium-{scenario}-") as tmp:
            run_game(args.numidium.resolve(), args.data.resolve(), Path(tmp), scenario, full_intro=args.full_intro)
