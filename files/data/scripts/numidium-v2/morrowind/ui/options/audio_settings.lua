local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local audioPreferences = Numidium.Services.SettingsService.Audio
local LayoutVector = UI.LayoutVector
local LocalizeEngine = Numidium.Services.L10NService.GetContext('NumidiumEngine')
local Layout = require('scripts.numidium-v2.ui.layout')
local rowHeight = 50
local channels = {
    {Setting = 'Master', LocalizationKey = 'AudioMaster'},
    {Setting = 'Voice', LocalizationKey = 'AudioVoice'},
    {Setting = 'Effects', LocalizationKey = 'AudioEffects'},
    {Setting = 'Footsteps', LocalizationKey = 'AudioFootsteps'},
    {Setting = 'Music', LocalizationKey = 'AudioMusic'},
}

local AudioSettings = {}
AudioSettings.__index = AudioSettings

function AudioSettings.new()
    local self = setmetatable({}, AudioSettings)

    self.View = MorrowindUI.ScrollPanel.new()
    self.View.Content.Size = LayoutVector.new(1, 0, 0, #channels * rowHeight + 8)

    self.Rows = Layout.Column(self.View.Content, 0, UI.Insets.new(8, 4, 8, 4))
    self.Rows.Name = 'AudioRows'

    for _, channel in channels do
        local slider = self:CreateChannelRow(channel)
        self.FirstSlider = self.FirstSlider or slider
    end

    return {
        Root = self.View.Root,
        Focus = function() self:Focus() end,
    }
end

function AudioSettings:Focus()
    self.FirstSlider:Focus()
end

function AudioSettings:CreateChannelRow(channel)
    local channelRow = Layout.Column(self.Rows, 6)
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

    self.View.RevealOnFocus(slider.Root)
    slider.Value = audioPreferences[channel.Setting]

    slider.ValueChanged:Connect(function(value)
        audioPreferences[channel.Setting] = value
    end)

    audioPreferences:GetChangedSignal(channel.Setting):Connect(function(value)
        slider.Value = value
    end, slider.Root)

    return slider
end

return table.freeze({new = AudioSettings.new})
