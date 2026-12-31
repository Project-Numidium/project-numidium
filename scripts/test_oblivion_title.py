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
    "oblivionintro.bik", "map loop.bik", "oblivionintro.bik", "map loop.bik",
    "oblivionintro.bik", "map loop.bik",
)
ARCHIVES = ("Meshes", "Textures - Compressed", "Sounds", "Voices1", "Voices2", "Misc")

# Run inside a private copy of the trusted application scripts. Let all six movies
# reach playback naturally before exercising the title controls.
CHECK_TITLE = """
local Game = require('scripts.numidium-v2.game')
local Services = Numidium.Services

Services.RunService.EngineReady:Connect(function()
    Game.Initialize()
    local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
    -- Start unbound, then supply a session fixture to exercise the playable layout.
    local TitleScreen = require('scripts.numidium-v2.oblivion.ui.title_screen')
    local title = TitleScreen.new()
    title:Mount()
    local credits = false
    local exitFrame = 0
    local Signal = require('scripts.numidium-v2.signal')
    local prepared = Signal.new()
    local disconnected = Signal.new()
    local failed = Signal.new()
    local starts, entries = 0, 0
    local network = {
        WorldPrepared = prepared.Event,
        Disconnected = disconnected.Event,
        ConnectionFailed = failed.Event,
        PrepareNewGame = function(_, name)
            assert(#name > 0)
            starts += 1
        end,
        EnterWorld = function()
            entries += 1
        end,
    }

    local function CheckFrame()
        if title.Video.PlaybackState ~= 'Playing' then
            return
        end

        if title.Credits.Playing then
            title.Credits:Advance()
            return
        end

        if title.NewGameIntro.Playing then
            assert(not title.Video.Looped and not title.Overlay.Visible)
            assert(not Services.MenuService.IsMusicPlaying())
            if starts == 3 then
                failed:Fire('Preparation cancelled by test')
                title.NewGameIntro:OnInput('Escape')
                assert(entries == 2 and not title.NewGameIntro.Playing and title.Overlay.Visible)
                assert(title.ErrorDialog.Root.Visible)
                title:OnInput('Escape')
                assert(not title.ErrorDialog.Root.Visible)
                return
            end

            title.NewGameIntro:OnInput('Space')
            assert(entries == starts - 1)
            title.NewGameIntro:OnInput(if starts == 1 then 'Escape' else 'start')
            title.NewGameIntro:OnInput('Escape')
            assert(entries == starts and not title.NewGameIntro.Playing)
            disconnected:Fire()
            return
        end

        if not title.Overlay.Visible or title.Fade < 3 then
            return
        end

        assert(title.Video.Looped)
        assert(title.Version.TextColor:asHex() == 'd39c5b')
        assert(Services.MenuService.IsMusicPlaying())
        assert(Services.CursorService.DefaultCursor.Name == 'Oblivion.Arrow')
        assert(Services.FontService.DefaultFont == 'Oblivion.Regular')
        local fonts = Services.FontService:GetFonts()

        for _, name in {'Regular', 'Shadowed', 'Small', 'Daedric', 'Handwritten'} do
            assert(table.find(fonts, 'Oblivion.' .. name))
        end

        local buttons = title.Actions.Buttons
        local width, height = Numidium.UI.GetViewportSize()

        assert(title.Actions.Root.AbsoluteSize.X < width)
        for index, name in {'Continue', 'New', 'Load', 'Multiplayer', 'Options', 'Credits', 'Exit'} do
            assert(buttons[index].Root.Name == name)
            assert(buttons[index].Root.Enabled == (index >= 5 or (title.Network ~= nil and index == 2)))
            assert(buttons[index].Label.TextColor:asHex() == '752e17')
            assert(buttons[index].Label.Opacity == 1)
            assert(buttons[index].Label.TextSize <= math.round(height * 28 / 960))
        end

        if not credits then
            local fonts = Services.FontService
            local regular = {Name = 'Oblivion.Regular', Source = 'fonts/kingthings_regular.fnt', BaselineOffset = -6/28}
            assert(fonts:RegisterFont(regular) == fonts.DefaultFont)
            for _, offset in {0, math.huge, -2, 0/0} do
                regular.BaselineOffset = offset
                assert(not pcall(function() fonts:RegisterFont(regular) end))
            end
            local small = {Name = 'Oblivion.Small', Source = 'fonts/tahoma_bold_small.fnt'}
            assert(fonts:RegisterFont(small) == 'Oblivion.Small')
            assert(Theme.Sounds.Accept == 'sound/fx/ui/menu/ui_menu_ok.wav')
            assert(Theme.Sounds.Cancel == 'sound/fx/ui/menu/ui_menu_cancel.wav')
            assert(title.MusicButton.ClickSound == Theme.Sounds.Accept)
            assert(Services.SoundService:PlaySoundFile('') == false)
            assert(Services.SoundService:PlaySoundFile('sound/missing-title-click.wav') == false)
            buttons[1]:FireActivated()
            buttons[5]:FireActivated()
            assert(title.MusicButton.Root.Visible)
            title:OnInput('Escape')
            assert(title.Actions.Root.Visible)
            buttons[6]:FireActivated()
            assert(title.Credits.Playing)
            credits = true
            return
        end

        -- Exercise real playback, validating cancellation and name entry before preparation.
        if starts < 3 then
            if not title.Network then
                title:BindSession(network)
            end

            if not title.NameDialog or not title.NameDialog.Root.Visible then
                buttons[2]:FireActivated()
                return
            end

            local dialog = title.NameDialog
            assert(dialog.Root.Visible and Services.UIService:GetFocusedWidget() == dialog.Entry)
            assert(dialog.Entry.TextColor:asHex() == '752e17')
            assert(dialog.Field.Left.Visible and dialog.Field.Right.Visible)
            assert(dialog.Entry.TextSize == dialog.Message.TextSize)

            if starts == 0 then
                for _, name in {'', ' space', 'space ', string.rep('x', 65)} do
                    dialog.Entry.Text = name
                    dialog:Close(true)
                    assert(dialog.Root.Visible and starts == 0)
                end

                title:OnInput('Escape')
                assert(not dialog.Root.Visible)
                buttons[2]:FireActivated()
            end

            dialog.Field:SetText('Title test')
            assert(not dialog.Field.Background.Label.Visible)
            dialog.Confirm:FireActivated()
            title:PrepareGame('Duplicate')
            assert(starts == entries + 1 and not title.NewGameIntro.Playing)
            prepared:Fire()
            assert(title.NewGameIntro.Playing)
            return
        end

        exitFrame += 1
        local dialog = title.ExitDialog

        if exitFrame == 1 then
            buttons[7]:FireActivated()
            assert(title.ExitDialog.Root.Visible)
        elseif exitFrame == 4 then
            assert(dialog.Message.Text == 'Exit the game?')
            assert(dialog.Message.TextColor == Theme.Normal)
            assert(dialog.Confirm.Label.TextColor == Theme.Normal and dialog.Cancel.Label.TextColor == Theme.Normal)
            assert(dialog.Confirm.Label.Text == 'Exit Game' and dialog.Cancel.Label.Text == 'Cancel')
            assert(Services.UIService:GetFocusedWidget() == dialog.Cancel.Root)
            assert(dialog.Panel.AbsoluteSize.X == 591 and dialog.Panel.AbsoluteSize.Y == 201)
            title:OnInput('Escape')
            assert(not dialog.Root.Visible)
        elseif exitFrame == 7 then
            buttons[7]:FireActivated()
            dialog.Cancel:FireActivated()
            assert(not dialog.Root.Visible)
        elseif exitFrame == 10 then
            buttons[7]:FireActivated()
            title:OnInput('b')
            assert(not dialog.Root.Visible)
            buttons[7]:FireActivated()
        elseif exitFrame == 13 then
            title:OnInput('dpup')
        elseif exitFrame == 16 then
            assert(Services.UIService:GetFocusedWidget() == dialog.Confirm.Root)
            dialog.Confirm:FireActivated()
            assert(not dialog.Root.Visible)
            print('OBLIVION_TITLE_PASSED')
        end
    end

    Services.RunService.PreRender:Connect(function()
        local ok, message = pcall(CheckFrame)

        if not ok then
            print('Oblivion title check failed', message)
            Services.MenuService.Quit()
        end
    end)
end)
"""


# Trace actual playback in the private theme before its exports are frozen.
TRACE_SOUND = """
local PlaySound = Theme.PlaySound
function Theme.PlaySound(path)
    local started = PlaySound(path)
    print('TITLE_SOUND ' .. tostring(path) .. ' ' .. tostring(started))
    return started
end
"""


def run_title(binary, data, profile, *, renderer="vulkan"):
    resources = profile / "resources"
    shutil.copytree(binary.parent / "resources", resources)
    scripts = resources / "vfs/scripts/numidium-v2"
    (scripts / "startup.v2.lua").write_text(CHECK_TITLE, encoding="utf-8")
    theme = scripts / "oblivion/ui/theme.lua"
    export = "return table.freeze(Theme)"
    theme.write_text(theme.read_text(encoding="utf-8").replace(export, TRACE_SOUND + export), encoding="utf-8")
    (profile / "data").mkdir()
    (profile / "numidium.cfg").write_text(
        f'renderer={renderer}\nno-grab=1\nuser-data="{profile.as_posix()}/userdata"\n'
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
    sounds = tuple(line.split("TITLE_SOUND ")[1] for line in game.stdout.splitlines() if "TITLE_SOUND " in line)
    ok, cancel = "sound/fx/ui/menu/ui_menu_ok.wav true", "sound/fx/ui/menu/ui_menu_cancel.wav true"
    # Options, Credits, cancelled name entry, three named starts, error dismissal and four Exit dialogs.
    if sounds != (ok, cancel, ok, ok, cancel) + (ok,) * 7 + (cancel, cancel) * 4:
        raise SystemExit(f"Unexpected Oblivion title sound playback {sounds}")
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
