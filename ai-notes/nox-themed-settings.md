# Game-themed UI and the Settings menu

## Audio page

Morrowind's title **Options** button opens the Luau Audio page. **More Settings** opens the existing Settings window and its mod pages. Each of the five sliders applies volume changes as the user moves it. Closing the Audio page writes the user settings file.

`OpenMW.UI.Morrowind` lazily loads the theme in the calling script's environment. `Window.new(title)` returns a component with `Root`, `Heading`, `Content`, `Actions`, `CloseButton`, and `CloseRequested`. `Button.new()`, `Label.new()`, and `Slider.new()` return native Nox widgets. Sliders expose `Minimum`, `Maximum`, `Step`, `Value`, and `ValueChanged`. Changing `Value` in code initializes the control without sending an input event. [Morrowind theme module](../files/data/scripts/nox/ui/morrowind.lua)

Menu scripts can read and write `OpenMW.Services.Settings.Audio.Master`, `Voice`, `Effects`, `Footsteps`, and `Music` as numbers from zero to one. Changes apply on the main UI phase. `OpenMW.Services.Settings.Audio:Save()` saves after applying queued changes. [Audio page](../files/data/scripts/nox/ui/audio_settings.lua)

The first slider uses MyGUI's scrollbar for mouse dragging and stepping. A Luau slider can assemble a track and thumb from primitives once Nox exposes local pointer coordinates, pointer capture and release, focus, and keyboard and controller actions. Pointer capture keeps the drag active when the pointer leaves the thumb or track.

## Reusable controls

Expose Morrowind's Luau components under `OpenMW.UI.Morrowind`. A component such as `Morrowind.Window.new()` builds a Nox widget tree and exposes a root, a content area, and a close event. A themed button keeps the usual `Text` and `Activated` behavior. A slider exposes its value, range, step, and change event. Use the same public shape for each game theme so a screen can accept the theme selected by the game profile.

Keep shared behavior in `files/data/scripts/nox/ui/` and put Morrowind's components and artwork choices in a Morrowind subdirectory. Theme modules select fonts, textures, colors, spacing, and the appearance of hover, pressed, focused, and disabled states. Look up installed game art through the VFS and provide a basic appearance where an asset is missing. Build each control with constructors, `Parent`, and signals. Theme tables can stay private to the Luau modules. A game can replace a constructor when it needs different window chrome or control geometry.

Add a native primitive when a component needs renderer or input behavior that the current widgets lack. The first Settings screen needs a scalable background and border, text styling, and a slider that works with dragging, keyboard focus, and a controller. Reuse the existing MyGUI capabilities underneath those primitives. Luau decides where the controls go and how they look. Use Flex, Grid, and Padding for the panel, tabs, and setting rows.

## Settings migration

The current window combines MyGUI layout, control wiring, settings changes, and mod-page presentation. Its slider handlers update values immediately. Resolution changes use confirmation, and changes are dispatched to the affected engine systems. Keep those behaviors when moving each page. [Current Settings window](../apps/openmw/mwgui/settingswindow.cpp:517) · [Setting change dispatch](../apps/openmw/mwgui/settingswindow.cpp:897)

1. **Prove the theme with the Audio page.** Write a Morrowind window, button, label, and slider in Luau. Build one reusable setting-row component and a Settings shell with a heading and a close action. Use that shell from the title screen during verification.
2. **Expose the settings operations the page needs.** Let a menu script read and change an explicit set of settings through typed properties. Keep validation, applying changes on the engine thread, and persistence in the existing settings system. Luau chooses labels, ordering, descriptions, and when each control writes its value. Start with audio so live changes and persistence can be checked without changing display modes.
3. **Port the remaining pages in groups.** Add toggles and dropdowns for general and graphics settings, then tabs and scrolling as pages need them. Preserve the existing resolution confirmation, and port keyboard and controller rebinding through the existing input service once the layout is in place.
4. **Keep existing mod settings reachable during the switch.** Keep `openmw.ui.registerSettingsPage` working. Route the mod-settings entry to the existing renderer until the new shell can host legacy pages. Keep the current Settings entry point until the replacement has a route to every supported page.
5. **Reuse the screen with a second theme.** Exercise the same Audio page with different window chrome and control metrics. A future Oblivion theme can supply its own artwork and constructors through the same interface.

Verify with the existing RelWithDebInfo build and Morrowind data. Open Settings from the title, adjust and persist an audio value, check mouse, keyboard, and controller interaction, resize the window, close and reopen Settings, and confirm that existing mods can still open their settings.
