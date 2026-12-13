local Signal = require('scripts.omw-v2.signal')
local UI = OpenMW.UI
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Layout = require('scripts.omw-v2.ui.layout')

local MorrowindUI = UI.Morrowind
local RowHeight = MorrowindUI.ListItem.GetHeight()
local LocalizeMenu = OpenMW.Services.L10NService.GetContext('LuaV2Title')

local SaveList = {}
SaveList.__index = SaveList

function SaveList.new()
    local self = setmetatable({}, SaveList)
    self.SelectionChanged = Signal.new()
    self.Accepted = Signal.new()
    self.DeleteRequested = Signal.new()
    local List = MorrowindUI.Box.new()
    List.Name = 'SaveList'
    List.GridColumn = 1
    self.Scroll = MorrowindUI.ScrollPanel.new({WheelStep = RowHeight * 3})
    self.Scroll.Root.Parent = Layout.Cell(List, UI.Insets.new(4, 4, 4, 4))
    self.Column = Layout.Column(self.Scroll.Content)
    local EmptyHost = Layout.Grid(List, {GridTrack.Fraction(1)}, {GridTrack.Pixels(24)}, UI.Insets.new(8, 8, 8, 0))

    self.Empty = MorrowindUI.Label.new()
    self.Empty.Name = 'NoSavedGames'
    self.Empty.Text = LocalizeMenu('NoSavedGames')
    self.Empty.Parent = EmptyHost
    self.Rows, self.Slots, self.Selected = {}, {}, nil

    return table.freeze({
        Root = List,
        SelectionChanged = self.SelectionChanged.Event,
        Accepted = self.Accepted.Event,
        DeleteRequested = self.DeleteRequested.Event,
        Select = function(Index) self:SelectSlot(Index) end,
        SetSlots = function(Entries, Initial) self:SetSlots(Entries, Initial) end,
        GetSelected = function() return self.Slots[self.Selected], self.Selected end,
        GetSelectedWidget = function() return self.Rows[self.Selected] and self.Rows[self.Selected].Root end,
    })
end

function SaveList:SelectSlot(Index)
    if self.Selected == Index then return end
    self.Selected = Index
    for RowIndex, Row in self.Rows do
        Row.SetSelected(RowIndex == Index)
    end
    self.SelectionChanged:Fire(self.Slots[Index], Index)
end

function SaveList:FocusRow(Index)
    if self.Rows[Index] then
        self.Scroll.Reveal(self.Rows[Index].Root)
        self.Rows[Index].Root:Focus()
    end
end

function SaveList:SetSlots(Entries, Initial)
    for _, Row in self.Rows do Row.Root:Destroy() end
    table.clear(self.Rows)
    self.Slots = Entries
    self.Scroll.Content.Size = LayoutVector.new(1, 0, 0, #self.Slots * RowHeight)
    self.Scroll.SetPosition(0, 0)
    self.Empty.Visible = #self.Slots == 0
    for Index, Slot in self.Slots do
        local Row = MorrowindUI.ListItem.new()
        Row.Root.Name = 'SaveRow' .. Index
        Row.Root.Size = LayoutVector.new(1, 0, 0, RowHeight)
        Row.Root.Parent = self.Column
        Row.Label.Text = Slot.Description
        self.Rows[Index] = Row
        self.Scroll.RevealOnFocus(Row.Root)
        Row.Root.SelectionGained:Connect(function() self:SelectSlot(Index) end)
        Row.Activated:Connect(function(Event)
            self:SelectSlot(Index)
            if ((Event.Clicks or 0) >= 2 or Event.ScanCodeName == 'Return'
                or Event.ScanCodeName == 'Keypad Enter' or Event.ButtonName == 'a') then
                self.Accepted:Fire()
            end
        end)
        local function OnArrowKey(Event)
            if Event.ScanCodeName == 'Up' then self:FocusRow(Index - 1) end
            if Event.ScanCodeName == 'Down' then self:FocusRow(Index + 1) end
        end
        Row.Root.KeyDown:Connect(function(Event)
            if Event.ScanCodeName == 'Delete' then self.DeleteRequested:Fire() else OnArrowKey(Event) end
        end)
        Row.Root.KeyRepeated:Connect(OnArrowKey)
        Row.Root.GamepadButtonDown:Connect(function(Event)
            if Event.ButtonName == 'dpup' then self:FocusRow(Index - 1) end
            if Event.ButtonName == 'dpdown' then self:FocusRow(Index + 1) end
        end)
    end
    self.Selected = nil
    if self.Rows[Initial] then
        self:SelectSlot(Initial)
        self:FocusRow(Initial)
    else
        self.SelectionChanged:Fire(nil, nil)
    end
end

return table.freeze({new = SaveList.new})
