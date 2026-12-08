# Nox UI and the first playtest menu

Start with a separate, experimental Nox UI API backed by MyGUI. The first goal is to launch the client with its selected game content, open a Luau main menu, and use it to host or join a local playtest.

## Backend choice

| Approach | What it gives us | Work for the first menu |
| --- | --- | --- |
| MyGUI through a new Nox binding | Existing in-engine composition, text, textures, widgets, and input routing | Translate a small Nox element tree, mount one menu root, and define focus and navigation behavior |
| Clay | Responsive layout, text wrapping and scroll geometry, and a renderer-independent draw list | Supply text metrics and drawing through the engine. Provide widget state, text editing, keyboard and controller focus, and event dispatch |
| Custom UI stack | Full control over layout, rendering, and interaction | Implement and maintain layout, drawing, input, font and text behavior, scrolling, and widget lifecycle |

Use MyGUI for the first menu and evaluate Clay when a real screen needs layout that is awkward to maintain with the existing adapter. Use the MyGUI capabilities available in the checkout. The upstream project lists newer features that may be absent from the pinned dependency. If Clay computes layout while MyGUI draws widgets, let one system determine widget geometry for each root. [MyGUI features](https://github.com/MyGUI/mygui/blob/master/README.md#features) · [Clay layout and rendering](https://github.com/nicbarker/clay)

## Separate source and API directories

Use `files/nox_api/` for the public Luau API definitions, `apps/openmw/noxlua/` for the engine-facing Nox bindings, `components/nox_ui/` for the Nox layout and backend implementation, and `files/data/scripts/nox/` for the built-in Nox screens. These paths are proposed for implementation. Register Nox packages explicitly for their contexts. Keep the existing `openmw.ui` and its legacy layout schema available to existing mods. Use a separate Nox reference and tooling path for typed Luau definitions.

Menu and player scripts ending in `.nox.lua` receive the read-only `OpenMW` namespace. Use `OpenMW.UI.Frame.new()`, `TextLabel.new()`, and `Button.new()` to create detached widgets, then assign `Parent` to mount them under `OpenMW.UI.Root`. Properties are readable immediately, and rotation is in degrees. `Button.Activated:Connect(fn)` returns a connection with `Disconnect()`. `Destroy()` removes a widget and its descendants. Templates remain part of the original API.

Each script has its own tree. `ZIndex` orders siblings, with higher values drawn and picked in front. All trees use one interactive MyGUI layer below the settings and modal layers. Keep public ordering local to each tree until a screen needs explicit cross-tree ordering.

`Size` and `Position` take an immutable `OpenMW.UI.LayoutVector.new(xScale, xOffset, yScale, yOffset)`. Each axis resolves to the parent dimension times the scale, plus the offset in UI pixels. For example, `panel.Size = OpenMW.UI.LayoutVector.new(0.5, -12, 0, 80)` makes the panel half its parent's width minus 12 pixels, with an 80-pixel height. The root uses the viewport size. Reading `X`, `Y`, `Width`, or `Height` returns the resolved pixel value. Writing one of those properties sets that axis to a fixed pixel value and leaves the other axis as it was.

Set `widget.Padding = OpenMW.UI.Insets.new(left, top, right, bottom)` to inset its children by nonnegative whole UI pixels. The value is immutable and has `Left`, `Top`, `Right`, and `Bottom` fields. Children resolve their relative units against the remaining area, and Flex and Grid align and space children in that same area. Padding leaves the widget's outer bounds and its own text or artwork in place.

`UI.Flex.new()` lays out a row or column. Set `FlexDirection`, `FlexGap`, `FlexAlignItems`, and `FlexJustifyContent` on the container. A child's preferred size comes from `Size`. Set `FlexGrow` to share spare space, `FlexShrink` to control compression, and `FlexAlignSelf` to override cross-axis alignment.

`UI.Grid.new()` takes arrays of `UI.GridTrack.Pixels(n)`, `GridTrack.Auto()`, or `GridTrack.Fraction(weight)` in `GridTemplateColumns` and `GridTemplateRows`. Auto tracks fit their largest child on that axis. Fraction tracks share the space left by fixed tracks, auto tracks, and gaps. Set `GridColumnGap`, `GridRowGap`, `GridAlignItems` (vertical), and `GridJustifyItems` (horizontal) on the container. Children are placed in row order, with `GridRow` and `GridColumn` taking priority when set. Indices start at one. `GridAlignSelf` and `GridJustifySelf` override the corresponding container settings. Set a child override to `nil` to inherit alignment or return to automatic placement.

Use `OpenMW.Enum.Alignment` (`Start`, `Center`, `End`, `Stretch`), `OpenMW.Enum.FlexDirection` (`Row`, `Column`), and `OpenMW.Enum.Justification` (`Start`, `Center`, `End`, `SpaceBetween`, `SpaceAround`, `SpaceEvenly`). The container determines the positions of visible children. Hidden children leave the flow. Their authored `Position` is available if they move back under a regular frame.

Nox entry scripts register callbacks as they run. `OpenMW.Events.OnFrame` and `OpenMW.Services.RunService.PreRender` are the same signal. It passes the render-frame delta to active menu and player scripts, including when their UI is hidden. Menu scripts can also connect to `OnStateChanged` and `OnCancel`. The cancel signal identifies Escape or controller B with `OpenMW.Enum.InputDevice`. `Connect()` returns a connection with `Disconnect()`, and removing the script releases its callbacks.

The engine processes input first. Before rendering and before the Lua update worker starts, it dispatches Nox widget events, emits `OnFrame`, and applies the widget changes. Input hit testing uses the tree committed for the previous draw. This phase gives UI mutations same-frame drawing. [Frame loop](../apps/openmw/engine.cpp)

Keep host and join behavior in a separate native session service. A tentative `nox.session` package would give the client menu typed host, join, cancel, and status operations. The menu supplies the user's choices and shows progress or errors. The service selects the live content profile, manages the server process and network connection, and validates the transition into the game. Treat these names and the API lifecycle as experimental until the first menu exercises them.

## Implementation order

1. **Mount a Luau title menu after client content initialization.** Built-in Luau controls the title layout, actions, and media. The same script supplies a basic title for other masters. The legacy in-game UI and script API remain available. [Luau title script](../files/data/scripts/nox/startup.nox.lua) · [Title migration](nox-title-migration.md)
2. **Wire host and join status to the menu.** For the first playtest, let the client’s native service start the existing dedicated executable as a child using the selected content list. Wait for readiness and join over loopback through the same content handshake as other clients. Support cancel, error recovery, and clean shutdown. An in-process listen server can use the same menu actions later once the client and server have independent world services.
3. **Enter a playable client scene.** Add the C++ client connection, apply the initial server state to the rendered interior, send local input, and map incoming actor and door updates to the scene. The current test harness proves packet exchange and headless state changes. A menu button alone cannot make that session playable.
4. **Decide whether the backend needs to change using a demanding screen.** Test a scrollable join or inventory panel with controller focus, a text field, clipped rows, long localized labels, and viewport resizing. Try Clay if the constraint is layout. Keep the same Nox API and compare the required integration work before replacing any legacy UI renderer.

Verify the first menu with the existing Visual Studio 2026 RelWithDebInfo build and Morrowind content. Check initial display before a world is entered, keyboard and controller activation, resize, callback cleanup on reload, and the in-game pause menu. For the playtest, verify that starting from the menu reaches a rendered client scene, that a manifest mismatch leaves the menu usable, and that stopping the session releases its resources and any local server process.
