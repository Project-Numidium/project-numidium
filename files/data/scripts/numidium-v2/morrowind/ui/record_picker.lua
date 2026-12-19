local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local LayoutVector = UI.LayoutVector
local Signal = require('scripts.numidium-v2.signal')
local Layout = require('scripts.numidium-v2.ui.layout')
local Picker = require('scripts.numidium-v2.morrowind.ui.class.picker')

local rowHeight = 18

local RecordPicker = {}
RecordPicker.__index = RecordPicker

function RecordPicker.new(parent, records, listWidth, imageName)
    local self = setmetatable({}, RecordPicker)
    self.Records = records
    self.Rows = {}
    self.SelectionChanged = Signal.new()
    self.Accepted = Signal.new()

    table.sort(records, function(left, right) return left.Name < right.Name end)

    local preview = Layout.Row(parent, 8)
    preview.Size = LayoutVector.new(1, 0, 0, 137)

    self:CreateList(preview, listWidth)
    self:CreateArtwork(preview, imageName)

    return self
end

function RecordPicker:CreateList(parent, width)
    local frame = MorrowindUI.Box.new(parent, LayoutVector.new(0, width, 1, 0))
    self.Scroll = MorrowindUI.ScrollPanel.new({WheelStep = rowHeight * 3, AutoHideVerticalScroll = false})
    self.Scroll.Root.Parent = Layout.Cell(frame, UI.Insets.new(3, 4, 4, 4))
    self.Scroll.Content.Size = LayoutVector.new(1, 0, 0, #self.Records * rowHeight)

    local column = Layout.Column(self.Scroll.Content)

    for index, record in ipairs(self.Records) do
        local row = Picker.CreateItem(column, record.Name, false, function(event)
            self:OnRowActivated(index, event)
        end)

        row.Root.Name = record.Id
        self.Rows[index] = row

        row.Root.SelectionGained:Connect(function() self:Select(index) end)
        row.Root.KeyDown:Connect(function(event) self:Navigate(index, event.ScanCodeName) end)
        row.Root.KeyRepeated:Connect(function(event) self:Navigate(index, event.ScanCodeName) end)
        row.Root.GamepadButtonDown:Connect(function(event) self:Navigate(index, event.ButtonName) end)
    end
end

function RecordPicker:CreateArtwork(parent, name)
    local image, frame = Picker.CreateArtwork(parent, LayoutVector.new(0, 0, 1, 0), name)
    frame.FlexGrow = 1
    self.Artwork = image
end

function RecordPicker:Open(modal, current, fallback)
    local index = self.Selected or 1

    if current and not self.Selected then
        local id = string.lower(current)

        for position, record in ipairs(self.Records) do
            if record.Id == id then
                index = position
                break
            end
        end
    end

    local row = self.Rows[index]
    modal.Open(if row then row.Root else fallback)

    if row then
        self:Select(index)
        self.Scroll.Reveal(row.Root)
    end
end

function RecordPicker:Select(index)
    if self.Selected == index then
        return
    end

    if self.Selected then
        self.Rows[self.Selected].SetSelected(false)
    end

    local record = self.Records[index]
    local row = self.Rows[index]

    self.Selected = index
    row.SetSelected(true)
    self.Scroll.Reveal(row.Root)

    self.SelectionChanged:Fire(record)
end

function RecordPicker:Navigate(index, key)
    local target

    if key == 'Up' or key == 'dpup' then
        target = index - 1
    elseif key == 'Down' or key == 'dpdown' then
        target = index + 1
    end

    if target and self.Rows[target] then
        self.Scroll.Reveal(self.Rows[target].Root)
        self.Rows[target].Root:Focus()
    end
end

function RecordPicker:OnRowActivated(index, event)
    self:Select(index)

    if event.Clicks == 2 or event.ScanCodeName == 'Return' or event.ScanCodeName == 'Keypad Enter' then
        self.Accepted:Fire(self.Records[index])
    end
end

function RecordPicker:Destroy()
    self.SelectionChanged:Destroy()
    self.Accepted:Destroy()
end

return table.freeze(RecordPicker)
