local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Input = Numidium.Services.UserInputService
local InputDevice = Numidium.Enum.InputDevice
local TextButton = require('scripts.numidium-v2.ui.components.text_button')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')

local floating = table.freeze({Padding = 40, Height = 64, Baseline = 6, Draw = Artwork.Selection})
local choice = table.freeze({Padding = 20, Height = 54, Baseline = 4, Draw = Artwork.Focus})
local Button = {}

local function UpdateAppearance(button)
    local device = Input:GetLastInputDevice()
    local navigating = device == InputDevice.Keyboard or device == InputDevice.Controller

    button.Highlight.Visible = button.Root.Enabled and (button.Pressed
        or (if navigating then button.Focused else button.Hovered))
end

function Button.new(name, text)
    local button = TextButton.new()
    button.ClickSound = Theme.Sounds.Accept
    button.Root.Name = name
    button.Label.Text = text
    button.Label.TextColor = Theme.Normal
    button.Label.ZIndex = 1

    button.Highlight = UI.Frame.new()
    button.Highlight.Name = 'Highlight'
    button.Highlight.Size = LayoutVector.new(1, 0, 1, 0)
    button.Highlight.Parent = button.Root

    button.Activated:Connect(function() Theme.PlaySound(button.ClickSound) end)
    button.StateChanged:Connect(UpdateAppearance)
    Input.LastInputDeviceChanged:Connect(function() UpdateAppearance(button) end, button.Root)
    UpdateAppearance(button)
    return button
end

local function Resize(button, textSize, scale, style)
    local textWidth = Numidium.Services.FontService:MeasureText(button.Label.Text, {TextSize = textSize}).X
    local width = textWidth + math.round(style.Padding * scale)
    local height = math.round(style.Height * scale)

    button.Label.TextSize = textSize
    button.Label.Position = LayoutVector.new(0, 0, 0, -math.round(style.Baseline * scale))
    button.Highlight.Position = LayoutVector.new(0, 0, 0, math.round(3 * scale))
    button.Root.Size = LayoutVector.new(0, width, 0, height)

    if button.Art then
        button.Art:Destroy()
    end

    button.Art = UI.Frame.new()
    button.Art.Size = LayoutVector.new(1, 0, 1, 0)
    button.Art.Parent = button.Highlight
    style.Draw(button.Art, width, height, scale)
    return width
end

function Button.ResizeFloating(button, textSize, scale)
    return Resize(button, textSize, scale, floating)
end

function Button.ResizeChoice(button, textSize, scale)
    return Resize(button, textSize, scale, choice)
end

return table.freeze(Button)
