local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local AudioSettings = OpenMW.Services.SettingsService.Audio
local LayoutVector = UI.LayoutVector
local LocalizeEngine = OpenMW.Services.L10NService.GetContext('OMWEngine')
local Layout = require('scripts.omw-v2.ui.layout')
local RowHeight = 50
local Channels = {
    {Setting = 'Master', LocalizationKey = 'AudioMaster'},
    {Setting = 'Voice', LocalizationKey = 'AudioVoice'},
    {Setting = 'Effects', LocalizationKey = 'AudioEffects'},
    {Setting = 'Footsteps', LocalizationKey = 'AudioFootsteps'},
    {Setting = 'Music', LocalizationKey = 'AudioMusic'},
}

local function new()
    local View = MorrowindUI.ScrollPanel.new()
    View.Content.Size = LayoutVector.new(1, 0, 0, #Channels * RowHeight + 8)
    local Rows = Layout.Column(View.Content, 0, UI.Insets.new(8, 4, 8, 4))
    Rows.Name = 'AudioRows'
    local FirstSlider
    for _, Channel in Channels do
        local ChannelRow = Layout.Column(Rows, 6)
        ChannelRow.Size = LayoutVector.new(1, 0, 0, RowHeight)
        ChannelRow.Name = Channel.Setting

        local Label = MorrowindUI.Label.new()
        Label.Name = 'Label'
        Label.Text = LocalizeEngine(Channel.LocalizationKey)
        Label.Size = LayoutVector.new(1, 0, 0, 18)
        Label.Parent = ChannelRow

        local Slider = MorrowindUI.Slider.new()
        Slider.Root.Name = 'Slider'
        Slider.Root.Size = LayoutVector.new(1, 0, 0, 18)
        Slider.Root.Parent = ChannelRow
        View.RevealOnFocus(Slider.Root)
        Slider.Value = AudioSettings[Channel.Setting]

        Slider.ValueChanged:Connect(function(Value)
            AudioSettings[Channel.Setting] = Value
        end)
        AudioSettings:GetChangedSignal(Channel.Setting):Connect(function(Value)
            Slider.Value = Value
        end, Slider.Root)
        FirstSlider = FirstSlider or Slider
    end
    return {Root = View.Root, Focus = function() FirstSlider:Focus() end}
end

return table.freeze({new = new})
