local Colors = OpenMW.Colors
local SoundService = OpenMW.Services.SoundService
local TextButton = require('scripts.omw-v2.ui.components.text_button')

local ButtonTextColors = {
    Disabled = Colors:FromHex('#b3a887'),
    SelectedPressed = Colors:FromHex('#dfe2f4'),
    SelectedHighlighted = Colors:FromHex('#9fa9df'),
    Selected = Colors:FromHex('#6070ca'),
    Pressed = Colors:FromHex('#f3eddd'),
    Highlighted = Colors:FromHex('#dfc99f'),
    Normal = Colors:FromHex('#caa560'),
}

local function UpdateButtonText(Control)
    local Highlighted = Control.Hovered or Control.Focused
    local Color
    if not Control.Root.Enabled then
        Color = ButtonTextColors.Disabled
    elseif Control.Selected then
        Color = if Control.Pressed then ButtonTextColors.SelectedPressed
            elseif Highlighted then ButtonTextColors.SelectedHighlighted else ButtonTextColors.Selected
    else
        Color = if Control.Pressed then ButtonTextColors.Pressed
            elseif Highlighted then ButtonTextColors.Highlighted else ButtonTextColors.Normal
    end

    Control.Label.TextColor = Color
    if Control.LeadingLabel then Control.LeadingLabel.TextColor = Color end
end

local function CreateTextButton(LeadingLabel)
    local Control = TextButton.new()
    Control.LeadingLabel = LeadingLabel
    Control.StateChanged:Connect(UpdateButtonText)
    Control.Activated:Connect(function() SoundService.playSound('Menu Click') end)
    UpdateButtonText(Control)
    return Control
end

return table.freeze({new = CreateTextButton})
