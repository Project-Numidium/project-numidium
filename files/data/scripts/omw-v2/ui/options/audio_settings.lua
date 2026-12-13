local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local audioSettings = OpenMW.Services.SettingsService.Audio
local LayoutVector = UI.LayoutVector
local LocalizeEngine = OpenMW.Services.L10NService.GetContext('OMWEngine')
local Layout = require('scripts.omw-v2.ui.layout')
local rowHeight = 50
local channels = {
    {Setting = 'Master', LocalizationKey = 'AudioMaster'},
    {Setting = 'Voice', LocalizationKey = 'AudioVoice'},
    {Setting = 'Effects', LocalizationKey = 'AudioEffects'},
    {Setting = 'Footsteps', LocalizationKey = 'AudioFootsteps'},
    {Setting = 'Music', LocalizationKey = 'AudioMusic'},
}

local function new()
    local view = MorrowindUI.ScrollPanel.new()
    view.Content.Size = LayoutVector.new(1, 0, 0, #channels * rowHeight + 8)

    local rows = Layout.Column(view.Content, 0, UI.Insets.new(8, 4, 8, 4))
    rows.Name = 'AudioRows'

    local firstSlider

    for _, channel in channels do
        local channelRow = Layout.Column(rows, 6)
        channelRow.Size = LayoutVector.new(1, 0, 0, rowHeight)
        channelRow.Name = channel.Setting

        local label = MorrowindUI.Label.new()
        label.Name = 'Label'
        label.Text = LocalizeEngine(channel.LocalizationKey)
        label.Size = LayoutVector.new(1, 0, 0, 18)
        label.Parent = channelRow

        local slider = MorrowindUI.Slider.new()
        slider.Root.Name = 'Slider'
        slider.Root.Size = LayoutVector.new(1, 0, 0, 18)
        slider.Root.Parent = channelRow

        view.RevealOnFocus(slider.Root)
        slider.Value = audioSettings[channel.Setting]

        slider.ValueChanged:Connect(function(value)
            audioSettings[channel.Setting] = value
        end)

        audioSettings:GetChangedSignal(channel.Setting):Connect(function(value)
            slider.Value = value
        end, slider.Root)

        firstSlider = firstSlider or slider
    end

    return {Root = view.Root, Focus = function() firstSlider:Focus() end}
end

return table.freeze({new = new})
