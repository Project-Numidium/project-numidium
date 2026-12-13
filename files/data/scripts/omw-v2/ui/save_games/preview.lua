local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local Services = OpenMW.Services
local SaveService = Services.SaveService
local LocalizeEngine = Services.L10NService.GetContext('OMWEngine')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local LocalizeCalendar = Services.L10NService.GetContext('Calendar')
local LayoutVector = UI.LayoutVector
local Center = OpenMW.Enum.Alignment.Center
local Start = OpenMW.Enum.Alignment.Start
local DominantAxis = OpenMW.Enum.DominantAxis
local Layout = require('scripts.omw-v2.ui.layout')

local function FormatPlayTime(Value)
    local Seconds = math.floor(math.max(0, Value))
    local Hours, Minutes = math.floor(Seconds / 3600), math.floor(Seconds / 60) % 60
    local Parts = {}
    if Hours > 0 then table.insert(Parts, LocalizeInterface('DurationHour', {hours = Hours})) end
    if Minutes > 0 then table.insert(Parts, LocalizeInterface('DurationMinute', {minutes = Minutes})) end
    table.insert(Parts, LocalizeInterface('DurationSecond', {seconds = Seconds % 60}))
    return table.concat(Parts)
end

local SavePreview = {}
SavePreview.__index = SavePreview

function SavePreview.new()
    local self = setmetatable({}, SavePreview)
    self.Root = Layout.Column(nil, 4, UI.Insets.new(0, 0, 0, 6))
    self.Preview = MorrowindUI.Box.new(self.Root, LayoutVector.new(1, 0, .5, 19))
    self.Preview.Name = 'SavePreview'
    local ScreenshotArea = Layout.Cell(self.Preview, UI.Insets.new(3, 3, 3, 3))
    self.Image = UI.ImageLabel.new()
    self.Image.Name = 'SaveScreenshot'
    self.Image.GridAlignSelf, self.Image.GridJustifySelf = Center, Center
    self.Image.Parent = ScreenshotArea
    self.Image.Visible = false
    self.NoImage = MorrowindUI.Label.new(ScreenshotArea, LocalizeMenu('NoSavePreview'))
    self.NoImage.TextAlignH, self.NoImage.TextAlignV = Center, Center
    self.NoImage.Visible = false

    self.Info = MorrowindUI.Label.new()
    self.Info.Name = 'SaveDetails'
    self.Info.Size = LayoutVector.new(1, 0, 0, 0)
    self.Info.Parent = self.Root
    self.Info.FlexGrow = 1
    self.Info.TextAlignV = Start

    Services.RunService.PreRender:Connect(function() self:FitScreenshot() end, self.Image)

    return self
end

function SavePreview:FitScreenshot()
    if not self.Image.Visible then return end
    local Bounds = self.Preview.AbsoluteSize
    local AvailableWidth, AvailableHeight = math.max(0, Bounds.X - 6), math.max(0, Bounds.Y - 6)
    if AvailableWidth == self.Width and AvailableHeight == self.Height then return end
    self.Width, self.Height = AvailableWidth, AvailableHeight
    self.Image.DominantAxis = if AvailableWidth >= AvailableHeight * self.Image.AspectRatio then DominantAxis.Y else DominantAxis.X
    self.Image.Size = LayoutVector.new(0, AvailableWidth, 0, AvailableHeight)
end

function SavePreview:ShowSlot(Slot, PlayerName)
    local Screenshot = if Slot and Slot.HasScreenshot then SaveService:GetScreenshot(Slot.Handle) else nil
    self.Image.Source = Screenshot
    self.Image.Visible = Screenshot ~= nil
    self.NoImage.Visible = Slot ~= nil and Screenshot == nil
    if Screenshot then
        self.Image.AspectRatio = Screenshot.Width / Screenshot.Height
        self.Width, self.Height = nil, nil
        self:FitScreenshot()
    end

    local Details = {}
    if Slot then
        local Metadata = Slot.Metadata
        if Metadata.CellName then table.insert(Details, Metadata.CellName) end
        if Metadata.PlayerName and Metadata.PlayerName ~= PlayerName then table.insert(Details, Metadata.PlayerName) end
        if Metadata.Level then table.insert(Details, LocalizeEngine('Level') .. ' ' .. Metadata.Level) end
        if Metadata.CurrentDay then table.insert(Details, LocalizeCalendar('day') .. ' ' .. Metadata.CurrentDay) end
        if Metadata.MaximumHealth then
            table.insert(Details, string.format('%s %d/%d', LocalizeEngine('Health'), math.floor(Metadata.Health),
                math.floor(Metadata.MaximumHealth)))
        end
        if Metadata.InGameDate then table.insert(Details, Metadata.InGameDate) end
        if Metadata.TimePlayed and Metadata.TimePlayed > 0 then
            table.insert(Details, LocalizeEngine('TimePlayed') .. ': ' .. FormatPlayTime(Metadata.TimePlayed))
        end
        if Slot.TimestampText then table.insert(Details, Slot.TimestampText) end
    end
    self.Info.Text = table.concat(Details, '\n')
end

return table.freeze({new = SavePreview.new})
