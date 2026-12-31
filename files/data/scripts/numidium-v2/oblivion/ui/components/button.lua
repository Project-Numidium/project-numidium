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

local function Resize(button, textSize, scale, style, fixedWidth, fixedHeight)
    local textWidth = Numidium.Services.FontService:MeasureText(button.Label.Text, {TextSize = textSize}).X
    local width = fixedWidth or textWidth + math.round(style.Padding * scale)
    local height = fixedHeight or math.round(style.Height * scale)

    button.Label.TextSize = textSize
    button.Label.Size = LayoutVector.new(1, 0, 1, 0)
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

function Button.ResizeFloating(button, textSize, scale, width)
    return Resize(button, textSize, scale, floating, width)
end

function Button.ResizeTopic(button, textSize, scale, width, height)
    -- Fit the entire paper border in a short topic row. Wrapped topics use
    -- the expandable frame so the horizontal strip never repeats vertically.
    if height > math.round(64 * scale) then
        Resize(button, textSize, scale, choice, width, height)
    else
        Resize(button, textSize, height / 64, floating, width, height)
    end
    button.Highlight.Position = LayoutVector.new(0, 0, 0, 0)
end

function Button.ResizeLong(button, textSize, scale)
    local width, height = math.round(177 * scale), math.round(44 * scale)

    if button.Paper then
        button.Paper:Destroy()
    end

    button.Paper = UI.Frame.new()
    button.Paper.Size = LayoutVector.new(1, 0, 1, 0)
    button.Highlight.ZIndex = 1
    button.Label.ZIndex = 2
    button.Paper.Parent = button.Root
    Artwork.Region(button.Paper, Theme.LongButton, scale, 0, 0, width, height)

    if button.Art then
        button.Art:Destroy()
    end

    button.Art = UI.Frame.new()
    button.Art.Size = LayoutVector.new(1, 0, 1, 0)
    button.Art.Parent = button.Highlight
    Artwork.Region(button.Art, Theme.LongButtonHover, scale, 0, 0, width, height)
    button.Label.TextSize = textSize
    -- Only the first 37 of 44 source rows are inside the button's outline.
    -- Center the line there, then account for Kingthings' low glyphs at this text size.
    button.Label.Size = LayoutVector.new(1, 0, 0, math.round(37 * scale))
    button.Label.Position = LayoutVector.new(0, 0, 0, -math.round(textSize / 5))
    button.Root.Size = LayoutVector.new(0, width, 0, height)
end

function Button.ResizeChoice(button, textSize, scale)
    return Resize(button, textSize, scale, choice)
end

return table.freeze(Button)
