local UI = OpenMW.UI
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.omw-v2.ui.layout')
local Border = require('scripts.omw-v2.ui.morrowind.border')
local Textures = require('scripts.omw-v2.ui.morrowind.textures')
local ThemedTextButton = require('scripts.omw-v2.ui.morrowind.themed_text_button')

local function CreateButton(Options)
    local Button = ThemedTextButton.new()
    Button.Root.Size = LayoutVector.new(0, 140, 0, 28)
    -- The native button text area has three pixels above it and five below.
    local FitWidth = Options and Options.FitWidthToContent
    local HorizontalPadding = if FitWidth then 9 else 0
    local Caption = Layout.Cell(Button.Root,
        UI.Insets.new(HorizontalPadding, 3, HorizontalPadding, 5))
    Button.Label.Parent = Caption
    if FitWidth then Button.Root.FitWidthToContent = true end
    Border.new(Button.Root, Textures.BorderTextures.Button, 4)
    return Button
end

return table.freeze({new = CreateButton})
