local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local Services = OpenMW.Services
local SaveService = Services.SaveService
local LocalizeEngine = Services.L10NService.GetContext('OMWEngine')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local LocalizeCalendar = Services.L10NService.GetContext('Calendar')
local LayoutVector = UI.LayoutVector
local center = OpenMW.Enum.Alignment.Center
local start = OpenMW.Enum.Alignment.Start
local DominantAxis = OpenMW.Enum.DominantAxis
local Layout = require('scripts.omw-v2.ui.layout')

local function FormatPlayTime(value)
    local seconds = math.floor(math.max(0, value))
    local hours, minutes = math.floor(seconds / 3600), math.floor(seconds / 60) % 60
    local parts = {}

    if hours > 0 then
        table.insert(parts, LocalizeInterface('DurationHour', {hours = hours}))
    end

    if minutes > 0 then
        table.insert(parts, LocalizeInterface('DurationMinute', {minutes = minutes}))
    end

    table.insert(parts, LocalizeInterface('DurationSecond', {seconds = seconds % 60}))

    return table.concat(parts)
end

local SavePreview = {}
SavePreview.__index = SavePreview

function SavePreview.new()
    local self = setmetatable({}, SavePreview)
    self.Root = Layout.Column(nil, 4, UI.Insets.new(0, 0, 0, 6))

    self.Preview = MorrowindUI.Box.new(self.Root, LayoutVector.new(1, 0, .5, 19))
    self.Preview.Name = 'SavePreview'

    local screenshotArea = Layout.Cell(self.Preview, UI.Insets.new(3, 3, 3, 3))

    self.Image = UI.ImageLabel.new()
    self.Image.Name = 'SaveScreenshot'
    self.Image.GridAlignSelf, self.Image.GridJustifySelf = center, center
    self.Image.Parent = screenshotArea
    self.Image.Visible = false

    self.NoImage = MorrowindUI.Label.new(screenshotArea, LocalizeMenu('NoSavePreview'))
    self.NoImage.TextAlignH, self.NoImage.TextAlignV = center, center
    self.NoImage.Visible = false

    self.Info = MorrowindUI.Label.new()
    self.Info.Name = 'SaveDetails'
    self.Info.Size = LayoutVector.new(1, 0, 0, 0)
    self.Info.Parent = self.Root
    self.Info.FlexGrow = 1
    self.Info.TextAlignV = start

    Services.RunService.PreRender:Connect(function() self:FitScreenshot() end, self.Image)

    return self
end

function SavePreview:FitScreenshot()
    if not self.Image.Visible then
        return
    end

    local bounds = self.Preview.AbsoluteSize
    local availableWidth, availableHeight = math.max(0, bounds.X - 6), math.max(0, bounds.Y - 6)

    if availableWidth == self.Width and availableHeight == self.Height then
        return
    end

    self.Width, self.Height = availableWidth, availableHeight

    self.Image.DominantAxis = if availableWidth >= availableHeight * self.Image.AspectRatio then DominantAxis.Y else DominantAxis.X
    self.Image.Size = LayoutVector.new(0, availableWidth, 0, availableHeight)
end

function SavePreview:ShowSlot(slot, playerName)
    local screenshot = nil

    if slot and slot.HasScreenshot then
        if slot.WorldId then
            screenshot = SaveService:GetWorldScreenshot(slot.WorldId, slot.CharacterId, slot.Id)
        else
            screenshot = SaveService:GetScreenshot(slot.Handle)
        end
    end

    self.Image.Source = screenshot
    self.Image.Visible = screenshot ~= nil

    self.NoImage.Visible = slot ~= nil and screenshot == nil

    if screenshot then
        self.Image.AspectRatio = screenshot.Width / screenshot.Height
        self.Width, self.Height = nil, nil
        self:FitScreenshot()
    end

    local details = {}

    if slot then
        local metadata = slot.Metadata

        if metadata.CellName then
            table.insert(details, metadata.CellName)
        end

        if metadata.PlayerName and metadata.PlayerName ~= playerName then
            table.insert(details, metadata.PlayerName)
        end

        if metadata.Level then
            table.insert(details, LocalizeEngine('Level') .. ' ' .. metadata.Level)
        end

        if metadata.CurrentDay then
            table.insert(details, LocalizeCalendar('day') .. ' ' .. metadata.CurrentDay)
        end

        if metadata.MaximumHealth then
            table.insert(details, string.format('%s %d/%d', LocalizeEngine('Health'), math.floor(metadata.Health),
                math.floor(metadata.MaximumHealth)))
        end

        if metadata.InGameDate then
            table.insert(details, metadata.InGameDate)
        end

        if metadata.TimePlayed and metadata.TimePlayed > 0 then
            table.insert(details, LocalizeEngine('TimePlayed') .. ': ' .. FormatPlayTime(metadata.TimePlayed))
        end

        if slot.TimestampText then
            table.insert(details, slot.TimestampText)
        end
    end

    self.Info.Text = table.concat(details, '\n')
end

return table.freeze({new = SavePreview.new})
