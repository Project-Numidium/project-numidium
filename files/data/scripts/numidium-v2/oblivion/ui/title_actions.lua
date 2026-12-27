local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Services = Numidium.Services
local Localize = Services.L10NService.GetContext('LuaV2Title')
local Layout = require('scripts.numidium-v2.ui.layout')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local Button = require('scripts.numidium-v2.oblivion.ui.components.button')

local TitleActions = {}
TitleActions.__index = TitleActions

function TitleActions.new(parent, actions)
    local self = setmetatable({}, TitleActions)
    self.Root = Layout.Row(parent)
    self.Root.Name = 'TitleActions'
    self.Buttons = {}
    self.ByName = {}

    for _, name in {'Continue', 'New', 'Load', 'Multiplayer', 'Options', 'Credits', 'Exit'} do
        local button = Button.new(name, Localize(name))
        button.Root.Parent = self.Root
        button.SetEnabled(actions[name] ~= nil)
        button.Root.Selectable = button.Root.Enabled

        if name == 'Exit' then
            button.ClickSound = Theme.Sounds.Cancel
        end

        if actions[name] then
            button.Activated:Connect(actions[name])
        end

        table.insert(self.Buttons, button)
        self.ByName[name] = button
    end

    return self
end

function TitleActions:Resize(width, height)
    local scale = math.min(width / 1280, height / 960)
    local size = math.max(1, math.round(28 * scale))
    local total = 0

    for _, button in self.Buttons do
        total += Services.FontService:MeasureText(button.Label.Text, {TextSize = size}).X
    end

    -- Leave room for Multiplayer in the original horizontal row.
    local available = width * 0.94 - #self.Buttons * math.round(40 * scale)

    if total > available then
        size = math.max(1, math.floor(size * available / total))
    end

    local rowWidth = 0

    for _, button in self.Buttons do
        rowWidth += Button.ResizeFloating(button, size, scale)
    end

    local gaps = #self.Buttons - 1
    local gap = math.clamp(math.floor((width * 0.94 - rowWidth) / gaps), 0, math.round(25 * scale))

    rowWidth += gap * gaps
    self.Root.FlexGap = gap
    self.Root.Size = LayoutVector.new(0, rowWidth, 0, math.round(64 * scale))
    self.Root.Position = LayoutVector.new(0.5, math.round(-rowWidth / 2), 0.79, math.round(-32 * scale))
end

function TitleActions:Navigate(key)
    local step = if key == 'Left' or key == 'dpleft' then -1
        elseif key == 'Right' or key == 'dpright' or key == 'Tab' then 1
        else 0

    if step == 0 then
        return
    end

    local current = 0
    for index, button in self.Buttons do
        if button.Focused then
            current = index
            break
        end
    end

    for offset = 1, #self.Buttons do
        local index = (current - 1 + step * offset) % #self.Buttons + 1
        local button = self.Buttons[index]

        if button.Root.Enabled then
            button.Root:Focus()
            return
        end
    end
end

return table.freeze(TitleActions)
