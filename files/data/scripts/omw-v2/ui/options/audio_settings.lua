local ui = OpenMW.UI
local theme = ui.Morrowind
local settings = OpenMW.Services.SettingsService.Audio
local layout = ui.LayoutVector.new
local text = OpenMW.Services.L10NService.GetContext('OMWEngine')
local flow = require('scripts.omw-v2.ui.layout')
local rowHeight = 50
local channels = {
    {'Master', 'AudioMaster'},
    {'Voice', 'AudioVoice'},
    {'Effects', 'AudioEffects'},
    {'Footsteps', 'AudioFootsteps'},
    {'Music', 'AudioMusic'},
}

local function new(parent)
    local view = theme.ScrollPanel.new()
    view.Root.Parent = parent
    view.Content.Size = layout(1, 0, 0, #channels * rowHeight + 8)
    local grid = flow.Column(view.Content, 0, ui.Insets.new(8, 4, 8, 4))
    grid.Name = 'AudioRows'
    local first
    for _, row in channels do
        local channel, labelKey = row[1], row[2]
        local group = flow.Column(grid, 6)
        group.Size = layout(1, 0, 0, rowHeight)
        group.Name = channel

        theme.Label.new(group, text(labelKey), layout(1, 0, 0, 18), nil, 'Label')

        local slider = theme.Slider.new()
        slider.Root.Name = 'Slider'
        slider.Root.Size = layout(1, 0, 0, 18)
        slider.Root.Parent = group
        view.RevealOnFocus(slider.Root)
        slider.Value = settings[channel]

        slider.ValueChanged:Connect(function(value)
            settings[channel] = value
        end)
        settings:GetChangedSignal(channel):Connect(function(value)
            slider.Value = value
        end, slider.Root)
        first = first or slider
    end
    return {Root = view.Root, Focus = function() first:Focus() end}
end

return table.freeze({new = new})
