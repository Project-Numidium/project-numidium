"""Run the stock Oblivion title sequence with an isolated Numidium profile."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

MOVIES = (
    "bethesda softworks hd720p.bik", "2k games.bik", "game studios.bik", "oblivion legal.bik",
    "oblivion iv logo.bik", "map loop.bik", "creditsmenu.bik", "map loop.bik",
)
ARCHIVES = ("Meshes", "Textures - Compressed", "Sounds", "Voices1", "Voices2", "Misc")

# Run inside a private copy of the trusted application scripts. Let all six movies
# reach playback naturally before exercising the title controls.
CHECK_TITLE = """
local Game = require('scripts.numidium-v2.game')
local Services = Numidium.Services

Services.RunService.EngineReady:Connect(function()
    Game.Initialize()
    local title = Game.StartTitle()
    local credits = false

    Services.RunService.PreRender:Connect(function()
        if title.Video.PlaybackState ~= 'Playing' then
            return
        end

        if title.Credits.Playing then
            title.Credits:Advance()
            return
        end

        if not title.Overlay.Visible or title.Fade < 3 then
            return
        end

        assert(title.Video.Looped)
        assert(Services.MenuService.IsMusicPlaying())
        assert(Services.CursorService.DefaultCursor.Name == 'Oblivion.Arrow')
        assert(Services.FontService.DefaultFont == 'Oblivion.Regular')
        local fonts = Services.FontService:GetFonts()

        for _, name in {'Regular', 'Shadowed', 'Small', 'Daedric', 'Handwritten'} do
            assert(table.find(fonts, 'Oblivion.' .. name))
        end

        local buttons = title.Actions.Buttons
        local width = Numidium.UI.GetViewportSize()

        assert(title.Actions.Root.AbsoluteSize.X < width)
        for index, name in {'Continue', 'New', 'Load', 'Multiplayer', 'Options', 'Credits', 'Exit'} do
            assert(buttons[index].Root.Name == name)
            assert(buttons[index].Root.Enabled == (index >= 5))
        end

        if credits then
            print('OBLIVION_TITLE_PASSED')
            buttons[7]:FireActivated()
        else
            buttons[5]:FireActivated()
            assert(title.MusicButton.Root.Visible)
            title:OnInput('Escape')
            assert(title.Actions.Root.Visible)
            buttons[6]:FireActivated()
            assert(title.Credits.Playing)
            credits = true
        end
    end)
end)
"""


def run_title(binary, data, profile):
    resources = profile / "resources"
    shutil.copytree(binary.parent / "resources", resources)
    (resources / "vfs/scripts/numidium-v2/startup.v2.lua").write_text(CHECK_TITLE, encoding="utf-8")
    (profile / "data").mkdir()
    (profile / "numidium.cfg").write_text(
        f'no-grab=1\nuser-data="{profile.as_posix()}/userdata"\n'
        f'data-local="{profile.as_posix()}/data"\ndata="{data.as_posix()}"\n'
        f'resources="{resources.as_posix()}"\ncontent=Oblivion.esm\n'
        + "".join(f"fallback-archive=Oblivion - {name}.bsa\n" for name in ARCHIVES),
        encoding="utf-8",
    )
    (profile / "settings.cfg").write_text(
        "[Video]\nresolution x = 960\nresolution y = 720\nwindow maximized = false\nframerate limit = 60\n",
        encoding="utf-8",
    )
    game = subprocess.run(
        [binary, "--replace=config", "--config", profile], cwd=profile,
        env={**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE"},
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8", errors="replace", timeout=90,
    )
    marker = "Lua API v2 UI video: video/"
    videos = tuple(line.split(marker)[1] for line in game.stdout.splitlines() if marker in line)
    if game.returncode or videos != MOVIES or "OBLIVION_TITLE_PASSED" not in game.stdout or " E] " in game.stdout:
        print(game.stdout)
        raise SystemExit("Oblivion title test failed")
    print("OBLIVION_TITLE_PASSED")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True, help="Original Oblivion Data directory")
    args = parser.parse_args()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="oblivion-title-", dir=scratch) as tmp:
        run_title(args.numidium.resolve(), args.data.resolve(), Path(tmp))
