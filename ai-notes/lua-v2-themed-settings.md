# Game-themed UI and the Settings menu

## Options menu

The title screen and in-game pause menu both open the Luau Settings shell on Preferences. Preferences, Audio, Controls, Video, Scripts, and Language share the shell and retain the selected tab when reopened in their menu. Sliders and toggles apply changes as the user interacts with them. Closing Options saves the user settings file.

`Numidium.UI.Morrowind` lazily loads the theme in the calling script's environment. `TitledWindow.new(title)` returns `Root`, `Heading`, and `RefreshAppearance()`. The Settings shell adds its tabs and footer inside the window. `Morrowind.Button.new()` returns a Luau component with `Root`, `Label`, `Activated`, `SetEnabled()`, and `SetSelected()`. Parent the component by assigning `button.Root.Parent`. `Morrowind.Label.new()` returns a v2 text widget. Mount the Luau slider with `slider.Root.Parent`. It exposes `Minimum`, `Maximum`, `Step`, `Value`, `ValueChanged`, `Focus()`, and `Destroy()`. Changing `Value` in code updates the thumb without firing `ValueChanged`. [Morrowind theme module](../files/data/scripts/numidium-v2/morrowind/ui/theme.lua)

Menu scripts can write and save engine settings through `Numidium.Services.SettingsService`. Its `Audio`, `Interface`, and `Gameplay` groups expose typed properties backed by Project Numidium's settings store. `SettingsService:Save()` saves after applying queued changes. [Audio page](../files/data/scripts/numidium-v2/morrowind/ui/options/audio_settings.lua) · [Preferences page](../files/data/scripts/numidium-v2/morrowind/ui/options/preferences_settings.lua)

`Morrowind.MessageModal.new(parent, options)` creates a centered panel with a dim backdrop. Parent your labels, buttons, or layout to `modal.Content`. Set `Width` and `Height` in logical pixels and pass the underlying content widget as `Background` so it is disabled while the modal is open. Use `modal.Open(initialFocus, returnFocus)` and `modal.Close()` to move focus between the modal and the caller. The caller wires dismissal and confirmation actions. [Settings restart notice](../files/data/scripts/numidium-v2/morrowind/ui/options/settings_shell.lua)

Use `group:GetChangedSignal("Property"):Connect(callback)` to listen for changes to a property. The callback receives the applied value and the previous value before the UI commits. Multiple writes in one UI phase produce a single notification if the effective value changed. A widget passed as the second argument to `Connect` disconnects the listener when the widget is destroyed. Morrowind titled windows subscribe to `SettingsService.Interface.MenuOpacity` to update their black background live.

`L10NService:GetAvailableLocales()` returns read-only `Code` and `DisplayName` entries for installed VFS locales. `SettingsService.Language` provides `PrimaryLanguage`, `SecondaryLanguage`, and `GmstOverridesL10n`. Assign `nil` to the secondary language to select **None**. The Language tab displays a restart notice after a change. The saved language preferences take effect on the next launch.

`InputActionService:GetBindableActions(bindingSet)` returns action IDs and localized names for `KeyboardMouse` or `Controller`. `GetBinding(id, bindingSet)` returns the physical input kind, code, and display name, or `nil` for **None**. Menu scripts can call `BeginRebind(id, bindingSet)` to capture through the existing engine input manager. The session exposes `Cancel()` and `Finished`, which emits `Applied` or `Cancelled`. `BindingChanged` sends the affected action ID and binding set after a rebind or reset. `ResetBindings(bindingSet)` restores that set's defaults and `SaveBindings()` writes `input_v3.xml`. The Controls page uses `SettingsService.Input` for camera sensitivity, axis inversion, and enabling controller input. [Controls page](../files/data/scripts/numidium-v2/morrowind/ui/options/controls_settings.lua)

Menu scripts can list registered mod settings pages with `ScriptSettingsService:GetPages()`. The Scripts tab filters the names and search hints and uses the returned page ID as `UI.ScriptSettingsPage.PageId`. The host attaches the original page so existing legacy callbacks and storage work. `GetRevision()` tracks pages added or removed, and `Save()` writes permanent Lua storage. [Scripts page](../files/data/scripts/numidium-v2/morrowind/ui/options/scripts_settings.lua)

`DisplayService:GetDisplayModes()` lists read-only `Width` and `Height` pairs for the configured display. Write both dimensions together through `SettingsService.Video.Resolution`. `WindowMode` and `VSyncMode` use `Numidium.Enum` values. The Video page confirms a resolution before writing it and uses the desktop resolution in borderless fullscreen. `DisplayService.SupportsGammaCorrection` controls whether it offers gamma. [Video page](../files/data/scripts/numidium-v2/morrowind/ui/options/video_settings.lua)

The Video page also uses `SettingsService.Camera`, `.Graphics`, `.Water`, `.Lighting`, and `.Shadows`. `RenderService:SupportsClusteredLighting()` reports whether the renderer supports that option, and `Lighting:ResetToDefaults()` queues a reset to the configured defaults. The Language and Video pages share `Morrowind.Dropdown` for scrollable choices.

Set `Frame.Overlay = true` to draw a popup and its descendants over the ordinary widgets in the same render node. The frame still uses its parent for positioning and clipping. `MessageModal` and the dropdown panel set this so the background text and images stay below the popup.

Widgets have a case-sensitive `Name`. `FindFirstChildByName`, `FindAllChildrenByName`, `FindFirstDescendantByName`, `FindAllDescendantsByName`, `FindFirstAncestorByName`, and `FindAllAncestorsByName` query the current tree. Child searches follow parenting order, descendant searches visit each branch before the next sibling, and ancestor searches start at the immediate parent. First-match methods return a widget or `nil`. All-match methods return an array of widgets. Use `window.Root:FindFirstDescendantByName("InnerContent")` as the parent for controls.

`ImageLabel.TileHorizontal` and `ImageLabel.TileVertical` default to `false`. Enabling an axis repeats the texture at its source size in logical UI pixels along that axis. The Morrowind caption uses horizontal tiling.

`TextLabel` supports `TextAlignH` and `TextAlignV` with `Numidium.Enum.Alignment.Start`, `Center`, and `End`. Labels default to left and bottom. The Luau button component centers its label on both axes. `TextAlignment` is an alias for `TextAlignH`. `TextColor` accepts a packed RGB integer such as `0xcaa560`.

`Numidium.Services.FontService:MeasureText(text, options)` returns an immutable size with `X` and `Y` in logical UI pixels. It measures unwrapped text synchronously with the renderer's font metrics. The optional `Font` and `TextSize` fields use the same registered font names and sizes as `TextLabel`. Omitting them uses the UI default font at its default size. Morrowind uses the measured width plus theme padding for tabs and captions.

`Numidium.Services.FontService:GetFonts()` returns a read-only array of usable font names. The `Default` alias appears first when available, followed by registered font names in sorted order.

Assign a `UI.LayoutVector.new(xScale, xOffset, yScale, yOffset)` to `Size` or `Position`. Each value has read-only `XScale`, `XOffset`, `YScale`, and `YOffset` fields. `AbsoluteSize` and `AbsolutePosition` have read-only `X` and `Y` fields in logical UI pixels. They include parent layout and padding. Position is relative to the UI viewport, and both values describe the layout rectangle before clipping and rotation.

`CursorService:RegisterCursor({Source = path, Size = {X = 32, Y = 32}, Hotspot = {X = 0, Y = 0}})` creates a cursor from a VFS texture, with optional `Name` and clockwise `Rotation` in degrees. Assign the handle to a widget's `Cursor` property. A nil property inherits the nearest parent cursor. The Morrowind theme sets `CursorService.DefaultCursor` to its arrow when available. Assign nil to restore the engine default.

`Numidium.UI.Morrowind.Cursors` exposes `Arrow`, `HorizontalResize`, `VerticalResize`, `DiagonalResize`, `DiagonalResizeReverse`, and `DropGround` when `Morrowind.esm` is loaded.

`TitledWindow.new(title, options)` supplies eight resize handles and lets the user move the window by dragging anywhere on its caption. Both operations clamp to the viewport. Place the window under `UI.Root` or a frame that leaves its children's positions to the caller. The optional `MinimumWidth`, `MinimumHeight`, and `ViewportMargin` values are in logical UI pixels. Options uses a 640 × 550 minimum where the viewport permits it, with a 12-pixel margin before the user first moves or resizes it.

The slider uses the shared widget events for captured dragging, track clicks, wheel steps, and selection. Left and Right or the gamepad D-pad adjust the focused slider. Tab, Shift-Tab, and the controller shoulder buttons cycle through controls.

## Reusable controls

Expose Morrowind's Luau components under `Numidium.UI.Morrowind`. Buttons use a shared Luau component to handle activation and pass input state to `updateAppearance`. Morrowind buttons play the `Menu Click` record on activation using `Numidium.Services.SoundService.playSound(soundId)`. The service plays a non-positional sound effect and returns whether playback started. A slider exposes its value, range, step, and change event. Use the same public shape for each game theme so a screen can accept the theme selected by the game profile.

Keep shared behavior in `files/data/scripts/numidium-v2/ui/` and put Morrowind's components and artwork choices in a Morrowind subdirectory. Theme modules select fonts, textures, colors, spacing, and the appearance of hover, pressed, focused, and disabled states. Look up installed game art through the VFS and provide a basic appearance where an asset is missing. Build each control with constructors, `Parent`, and signals. Theme tables can stay private to the Luau modules. A game can replace a constructor when it needs different window chrome or control geometry.

Add a native primitive when a component needs renderer or input behavior that the current widgets lack. The first Settings screen needs a scalable background and border, text styling, and a slider that works with dragging, keyboard focus, and a controller. Reuse the existing MyGUI capabilities underneath those primitives. Luau decides where the controls go and how they look. Use Flex, Grid, and Padding for the panel, tabs, and setting rows.

## Settings migration

The title Options button opens the Luau shell directly. The existing native pause menu queues `MenuService.OptionsRequested`, and the pause Options script opens the same shell. `MenuService.SetOptionsOpen()` suspends the pause menu's controls until the shell closes. [Pause Options script](../files/data/scripts/numidium-v2/pause_options.v2.lua) · [Settings application](../apps/numidium/mwluav2/classes/services/settingsstore.cpp)

1. **Prove the theme with the Audio page.** Write a Morrowind window, button, label, and slider in Luau. Build one reusable setting-row component and a Settings shell with a heading and a close action. Use that shell from the title screen during verification.
2. **Expose the settings operations the page needs.** Let a menu script read and change an explicit set of settings through typed properties. Keep validation, applying changes on the engine thread, and persistence in the existing settings system. Luau chooses labels, ordering, descriptions, and when each control writes its value. Start with audio so live changes and persistence can be checked without changing display modes.
3. **Port the remaining pages in groups.** Add toggles and dropdowns for general and graphics settings, then tabs and scrolling as pages need them. Preserve the existing resolution confirmation, and port keyboard and controller rebinding through the existing input service once the layout is in place.
4. **Keep existing mod settings reachable.** `numidium.ui.registerSettingsPage` feeds the Scripts tab, which mounts the original mod pages through the compatibility bridge.
5. **Reuse the screen with a second theme.** Exercise the same Audio page with different window chrome and control metrics. A future Oblivion theme can supply its own artwork and constructors through the same interface.

Verify with the existing RelWithDebInfo build and Morrowind data. Open Settings from the title, adjust and persist an audio value, check mouse, keyboard, and controller interaction, resize the window, close and reopen Settings, and confirm that existing mods can still open their settings.
