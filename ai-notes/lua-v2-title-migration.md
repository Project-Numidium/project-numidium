# Luau startup and title screen

1. Select a supported game from the content list. When no game matches, the startup script reports one error and the built-in scripts skip the title, pause dialogs, and loading screen.
2. Add image widgets and a video widget to the v2 UI API. The script chooses the assets, sizes, focus, and ordering. The native widgets render textures and advance video on the regular frame loop.
3. Keep the post-load startup sequence in Luau. Read the configured title logo and new-game movie from the existing media settings. Stock Morrowind shows its static 4:3 artwork after the logo. A content profile can supply `video/menu_background.bik` for an animated background. The script also manages credits, music, skipping, and unavailable media. Queue the engine's new-game operation after the script finishes the movie. A direct engine or legacy API request starts a new game immediately.
4. Move the settings and save/load screens independently. The first title uses the existing dialogs through menu operations. The in-game pause menu and the early resource-loading screen can each have their own script when their APIs are ready.

The engine presents the early Project Numidium splash and configured company logo during startup. The title script starts after content loading. Direct save loading and the menu bypass still work. The in-game pause menu remains native.

## Verification

Use the existing RelWithDebInfo build. Launch with Morrowind data and exercise configured logo playback, skip, animated or static backgrounds, the options and load dialogs, credits, and New Game. Check absent media and an alternate master. Run the existing Lua integration tests to catch changes to legacy entry points.
