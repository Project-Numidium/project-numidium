# First-party Luau style

These conventions apply to `numidium-v2`. The original `numidium/` scripts keep their existing style.
Use the `Numidium` v2 API for new scripts. Check `luau-spec/src/` for the public API.
If a capability is missing and the design is unclear, ask for direction. Keep new scripts free of legacy API calls.

## Names and formatting

- Indent with four spaces. Put one statement on each line.
- Use camelCase for local values, including widget instances, constants, loop variables,
  and parameters in functions and callbacks.
- Use PascalCase for classes, named functions, methods, properties, and events. Keep
  module, namespace, service, enum, and data type aliases in PascalCase too.
  In `local slider = MorrowindUI.Slider.new()`, `Slider` is the class and `slider` is the instance.
  Keep `self`, `_`, `.new()`, and existing public names and calling conventions intact.
- Use `snake_case.lua` for modules and `.v2.lua` for script entry points.
- Keep aliases recognizable. Alias a namespace, service, or data type and call its methods by name.
  Use `LayoutVector.new(...)` and `GridTrack.Fraction(...)`. Avoid aliases like `layout`, `size`, or `fraction` for constructors.
- Name functions for the action they perform. Use `CreateTextLabel`, `CreateBorderSegment`,
  `GetThumbTravelDistance`, `SetSliderValue`, `UpdateAppearance`, and `IsActiveDrag`.
- Use `OnPointerDown` for a handler and `FireActivated` for event dispatch. Give unrelated operations
  distinct names, even in separate scopes. A slider's `CreateArrowButton` and `OnArrowKeyPressed` are different operations.
- Use names like `LocalizeEngine` for translation functions. Prefer named fields such as
  `channel.Setting` and `channel.LocalizationKey` over positional entries like `row[1]` and `row[2]`.

## Spacing inside functions

- In an `if` statement, put each branch body on its own indented lines, even for a guard
  that only returns.
- Keep conditional assignments on one line, as in `handle.GridColumn = if horizontal < 0 then 1 else 3`.
  For long chains, wrap at `elseif` and `else`. Luau conditional expressions have no trailing `end`.
- Keep assignments for the same widget together. Leave a blank line before configuring
  another widget or moving on to a different task, such as connecting events.
- Inside functions and callbacks, leave a blank line after two or more consecutive
  local declarations. Top-level imports and constants can stay together.
- When an `if` interrupts assignments to the same object, leave a blank line above
  the `if` and below its `end`.
- Short groups of three lines or fewer can stay together without extra blank lines.

```luau
local function CreateLabel(parent, text, size)
    local label = MorrowindUI.Label.new()
    label.Text = text

    if size then
        label.Size = size
    end

    label.Parent = parent
    return label
end
```

## Game selection and directories

- Keep shared utilities such as `signal.lua` at the root. Use `ui/` for reusable layout
  and menu behavior and `ui/components/` for unthemed controls.
- Keep each game's startup, screens, and resources in its own directory. For Morrowind,
  use `morrowind/startup.lua`, `morrowind/ui/`, and `morrowind/ui/components/`.
  Keep game names, asset paths, and menu order out of shared UI code.
- Define stable save identities in `game_identity.lua` and select the game in
  `game.lua` using `ContentService.GetGameId()`. The title and pause
  entry points run in separate environments. Each requires the same selector and
  starts only its own screen. Load dialogs on demand.
- A game's startup module provides `Initialize()`, `StartTitle()` and `Dialogs`.
  Configure the starting cell in `Initialize()` at EngineReady so skipping the
  title still starts a SERVER session. If no game matches,
  return `false` from `game.lua`. Only `startup.v2.lua` reports the error. Other entry
  points return before creating widgets or connecting events.
- Application CLIENT scripts start with the VFS and UI available. Select the game
  through `game.lua`. Mount loading widgets from `loading.v2.lua` using LoadingService.
  Wait for RunService.ContentLoaded for records and RunService.EngineReady for menus.

## Module structure

Put dependencies and constants first, then the class, constructor, and methods.
Return the module at the end. Keep `.v2.lua` entry points small. Create the controller,
attach its root where needed, and connect lifecycle events there.

- Use classes for components, dialogs, settings pages, and screen controllers. Define
  `ClassName.new(...)`, keep instance state on `self`, and share methods through `__index`.
  Use `:` for instance methods and `.` for constructors and static functions.
- A styled primitive like `Label` or `TextButton` can return the widget or control it
  configures directly from `.new()`. Add a separate instance only when it needs state of its own.
- Use named static functions for stateless utilities such as `Layout.Grid` and `Text.Measure`.
  Export constants, theme resources, and namespaces as frozen tables.
- Preserve existing public calling conventions. When a public function uses dot syntax,
  keep the forwarding function short and put the behavior in the instance method.

```luau
local SettingsPage = {}
SettingsPage.__index = SettingsPage

function SettingsPage.new()
    local self = setmetatable({}, SettingsPage)
    self.Root = Numidium.UI.Frame.new()

    return self
end

function SettingsPage:SetVisible(visible)
    self.Root.Visible = visible
end

return table.freeze(SettingsPage)
```

- Give each substantial component its own file and keep screen-specific logic with its screen.
- Keep `morrowind/ui/theme.lua` focused on assembling `Numidium.UI.Morrowind`. Require specific dependencies
  directly within theme modules to avoid circular imports through that namespace.
- Keep substantial logic such as appearance updates, input handling, and validation out of nested functions.
  Short callbacks that forward an event to a named method are fine.
- Keep texture paths, colors, and cursor definitions in named theme tables. Keep game-specific
  assets and sounds out of generic controls.
- Register new or moved scripts in `files/data/CMakeLists.txt` and update their `require` paths.

## Construction and layout

Show widget creation, configuration, and parenting together. A component parents its internal
children. The caller places the component's root. Defer calculations that need a resolved
parent size until the widget has been attached and laid out.

```luau
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local MorrowindUI = UI.Morrowind

local label = MorrowindUI.Label.new()
label.Name = 'ChannelLabel'
label.Text = LocalizeEngine(channel.LocalizationKey)
label.Size = LayoutVector.new(1, 0, 0, 18)
label.Parent = channelRow
```

- Prefer explicit property assignments over long positional argument lists with `nil` placeholders.
  Use named options for configuration needed during construction.
- Return the widget directly for a styled primitive. Expose `.Root` and the relevant public
  methods, properties, and events for a composite component.
- Use Flex or Grid for ordinary layout. Prefer padding, gaps, alignment, and content sizing
  over manual offsets. Explicit positioning is appropriate for moving parts such as a slider thumb.
- Extract helpers when they express a shared behavior or layout rule. Keep simple assignments
  visible when a helper would only save a few lines.

## Events and lifetime

- Keep input state in the generic button. Let the themed component or caller decide how to
  display that state. Prefer named state fields and a change signal over passing several
  booleans to a constructor callback. Apply the initial appearance after assembling the widgets.
- Let panels raise events for actions such as requesting confirmation. The settings shell
  decides which dialog to show. Avoid passing a chain of unrelated callbacks into `.new()`.
- When consolidating Luau events, use a shared signal implementation. Preserve `:Connect()` and `:Disconnect()`
  semantics, including when a listener disconnects during dispatch.
- Tie subscriptions to the relevant widget where supported. Disconnect remaining listeners
  and release resources when the component is destroyed.

During refactors, preserve public APIs, visual appearance, focus behavior, and input handling.
Check the affected screens with the existing RelWithDebInfo build.
