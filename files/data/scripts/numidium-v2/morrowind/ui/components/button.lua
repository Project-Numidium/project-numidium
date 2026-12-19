local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.numidium-v2.ui.layout')
local Border = require('scripts.numidium-v2.morrowind.ui.components.border')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')
local ThemedTextButton = require('scripts.numidium-v2.morrowind.ui.components.themed_text_button')

local Button = {}

function Button.new(options)
    local button = ThemedTextButton.new()
    button.Root.Size = LayoutVector.new(0, 140, 0, 28)

    -- The native button text area has three pixels above it and five below.
    local fitWidth = options and options.FitWidthToContent

    local horizontalPadding = if fitWidth then 9 else 0

    local caption = Layout.Cell(button.Root,
        UI.Insets.new(horizontalPadding, 3, horizontalPadding, 5))

    button.Label.Parent = caption

    if fitWidth then
        button.Root.FitWidthToContent = true
    end

    Border.new(button.Root, Textures.BorderTextures.Button, 4)

    return button
end

return table.freeze(Button)
