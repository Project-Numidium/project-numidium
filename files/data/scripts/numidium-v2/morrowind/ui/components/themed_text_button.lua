local Colors = Numidium.Colors
local Constants = require('scripts.numidium-v2.morrowind.ui.constants')
local TextButton = require('scripts.numidium-v2.ui.components.text_button')

local buttonTextColors = {
    Disabled = Colors:FromHex('#b3a887'),
    SelectedPressed = Colors:FromHex('#dfe2f4'),
    SelectedHighlighted = Colors:FromHex('#9fa9df'),
    Selected = Colors:FromHex('#6070ca'),
    Pressed = Colors:FromHex('#f3eddd'),
    Highlighted = Colors:FromHex('#dfc99f'),
    Normal = Constants.TextColor,
}

local ThemedTextButton = {}

function ThemedTextButton.new(leadingLabel)
    local control = TextButton.new()
    control.LeadingLabel = leadingLabel

    control.StateChanged:Connect(ThemedTextButton.UpdateAppearance)
    control.Activated:Connect(function() Numidium.Services.SoundService.playSound('Menu Click') end)
    ThemedTextButton.UpdateAppearance(control)

    return control
end

function ThemedTextButton.UpdateAppearance(control)
    local highlighted = control.Hovered or control.Focused
    local color

    if not control.Root.Enabled then
        color = buttonTextColors.Disabled
    elseif control.Selected then
        color = if control.Pressed then buttonTextColors.SelectedPressed
            elseif highlighted then buttonTextColors.SelectedHighlighted
            else buttonTextColors.Selected
    else
        color = if control.Pressed then buttonTextColors.Pressed
            elseif highlighted then buttonTextColors.Highlighted
            else buttonTextColors.Normal
    end

    control.Label.TextColor = color

    if control.LeadingLabel then
        control.LeadingLabel.TextColor = color
    end
end

return table.freeze({new = ThemedTextButton.new})
