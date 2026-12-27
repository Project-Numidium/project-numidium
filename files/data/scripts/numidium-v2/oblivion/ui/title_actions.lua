local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Services = Numidium.Services
local Localize = Services.L10NService.GetContext('LuaV2Title')
local Layout = require('scripts.numidium-v2.ui.layout')
local TextButton = require('scripts.numidium-v2.ui.components.text_button')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')

local TitleActions = {}
TitleActions.__index = TitleActions

local function UpdateAppearance(button)
    button.Label.TextColor = if button.Pressed then Theme.Pressed
        elseif button.Hovered or button.Focused then Theme.Highlight
        else Theme.Normal
    button.Label.Opacity = if button.Root.Enabled then 1 else 0.58
end

function TitleActions.new(parent, actions)
    local self = setmetatable({}, TitleActions)
    self.Root = Layout.Row(parent)
    self.Root.Name = 'TitleActions'
    self.Buttons = {}

    for _, name in {'Continue', 'New', 'Load', 'Multiplayer', 'Options', 'Credits', 'Exit'} do
        local button = TextButton.new()
        button.Root.Name = name
        button.Label.Text = Localize(name)
        button.Root.Parent = self.Root

        button.StateChanged:Connect(UpdateAppearance)
        button.SetEnabled(actions[name] ~= nil)
        button.Root.Selectable = button.Root.Enabled

        if actions[name] then
            button.Activated:Connect(actions[name])
        end

        table.insert(self.Buttons, button)
    end

    return self
end

function TitleActions:Resize(width, height)
    local size = math.max(1, math.floor(math.min(height / 24, width / 32)))
    local total = 0

    for _, button in self.Buttons do
        total += Services.FontService:MeasureText(button.Label.Text, {TextSize = size}).X
    end

    total += #self.Buttons * size * 0.86
    if total > width * 0.88 then
        size = math.max(1, math.floor(size * width * 0.88 / total))
    end

    local padding = math.floor(size * 0.86)
    local rowWidth = 0

    for _, button in self.Buttons do
        button.Label.TextSize = size
        local buttonWidth = Services.FontService:MeasureText(button.Label.Text, {TextSize = size}).X + padding
        button.Root.Size = LayoutVector.new(0, buttonWidth, 1, 0)
        rowWidth += buttonWidth
    end

    self.Root.Size = LayoutVector.new(0, rowWidth, 0, math.round(size * 1.5))
    self.Root.Position = LayoutVector.new(0.5, math.round(-rowWidth / 2), 0.785, math.round(-size * 0.75))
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
