local Signal = require('scripts.omw-v2.signal')
local UI = OpenMW.UI
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Layout = require('scripts.omw-v2.ui.layout')

local MorrowindUI = UI.Morrowind
local rowHeight = MorrowindUI.ListItem.GetHeight()
local LocalizeMenu = OpenMW.Services.L10NService.GetContext('LuaV2Title')

local SaveList = {}
SaveList.__index = SaveList

function SaveList.new()
    local self = setmetatable({}, SaveList)
    self.SelectionChanged = Signal.new()
    self.Accepted = Signal.new()
    self.DeleteRequested = Signal.new()

    local list = MorrowindUI.Box.new()
    list.Name = 'SaveList'
    list.GridColumn = 1

    self.Scroll = MorrowindUI.ScrollPanel.new({WheelStep = rowHeight * 3})
    self.Scroll.Root.Parent = Layout.Cell(list, UI.Insets.new(4, 4, 4, 4))

    self.Column = Layout.Column(self.Scroll.Content)

    local emptyHost = Layout.Grid(list, {GridTrack.Fraction(1)}, {GridTrack.Pixels(24)}, UI.Insets.new(8, 8, 8, 0))

    self.Empty = MorrowindUI.Label.new()
    self.Empty.Name = 'NoSavedGames'
    self.Empty.Text = LocalizeMenu('NoSavedGames')
    self.Empty.Parent = emptyHost

    self.Rows, self.Slots, self.Selected = {}, {}, nil

    return table.freeze({
        Root = list,
        SelectionChanged = self.SelectionChanged.Event,
        Accepted = self.Accepted.Event,
        DeleteRequested = self.DeleteRequested.Event,
        Select = function(index) self:SelectSlot(index) end,
        SetSlots = function(entries, initial) self:SetSlots(entries, initial) end,
        GetSelected = function() return self.Slots[self.Selected], self.Selected end,
        GetSelectedWidget = function() return self.Rows[self.Selected] and self.Rows[self.Selected].Root end,
    })
end

function SaveList:SelectSlot(index)
    if self.Selected == index then
        return
    end

    self.Selected = index

    for rowIndex, row in self.Rows do
        row.SetSelected(rowIndex == index)
    end

    self.SelectionChanged:Fire(self.Slots[index], index)
end

function SaveList:FocusRow(index)
    if self.Rows[index] then
        self.Scroll.Reveal(self.Rows[index].Root)
        self.Rows[index].Root:Focus()
    end
end

function SaveList:SetSlots(entries, initial)
    for _, row in self.Rows do
        row.Root:Destroy()
    end

    table.clear(self.Rows)

    self.Slots = entries
    self.Scroll.Content.Size = LayoutVector.new(1, 0, 0, #self.Slots * rowHeight)

    self.Scroll.SetPosition(0, 0)
    self.Empty.Visible = #self.Slots == 0

    for index, slot in self.Slots do
        local row = MorrowindUI.ListItem.new()
        row.Root.Name = 'SaveRow' .. index
        row.Root.Size = LayoutVector.new(1, 0, 0, rowHeight)
        row.Root.Parent = self.Column
        row.Label.Text = slot.Description

        self.Rows[index] = row

        self.Scroll.RevealOnFocus(row.Root)
        row.Root.SelectionGained:Connect(function() self:SelectSlot(index) end)
        row.Activated:Connect(function(event)
            self:SelectSlot(index)

            if ((event.Clicks or 0) >= 2 or event.ScanCodeName == 'Return'
                or event.ScanCodeName == 'Keypad Enter' or event.ButtonName == 'a') then
                self.Accepted:Fire()
            end
        end)

        local function OnArrowKey(event)
            if event.ScanCodeName == 'Up' then
                self:FocusRow(index - 1)
            end

            if event.ScanCodeName == 'Down' then
                self:FocusRow(index + 1)
            end
        end

        row.Root.KeyDown:Connect(function(event)
            if event.ScanCodeName == 'Delete' then
                self.DeleteRequested:Fire()
            else
                OnArrowKey(event)
            end
        end)
        row.Root.KeyRepeated:Connect(OnArrowKey)
        row.Root.GamepadButtonDown:Connect(function(event)
            if event.ButtonName == 'dpup' then
                self:FocusRow(index - 1)
            end

            if event.ButtonName == 'dpdown' then
                self:FocusRow(index + 1)
            end
        end)
    end

    self.Selected = nil

    if self.Rows[initial] then
        self:SelectSlot(initial)
        self:FocusRow(initial)
    else
        self.SelectionChanged:Fire(nil, nil)
    end
end

return table.freeze({new = SaveList.new})
