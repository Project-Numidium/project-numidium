local UI = Numidium.UI
local MagicRules = require('scripts.numidium-v2.morrowind.magic_rules')
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Layout = require('scripts.numidium-v2.ui.layout')
local Signal = require('scripts.numidium-v2.signal')
local ItemSlot = require('scripts.numidium-v2.morrowind.ui.inventory.item_slot')
local Equipment = require('scripts.numidium-v2.morrowind.equipment')
local InventoryViewService = Numidium.MorrowindServices.InventoryViewService
local ScrollBar = require('scripts.numidium-v2.morrowind.ui.components.scroll_bar')
local side = ItemSlot.Side
local scrollbarSpace = ScrollBar.Thickness + 2
local typeOrder = {
    Weapon = 1, Armor = 2, Clothing = 3, Potion = 4, Ingredient = 5, Apparatus = 6,
    Book = 7, Light = 8, Miscellaneous = 9, Lockpick = 10, Repair = 11, Probe = 12,
}

local ItemList = {}
ItemList.__index = ItemList

function ItemList.new()
    local self = setmetatable({}, ItemList)

    self.Scroll = UI.Morrowind.ScrollPanel.new({WheelStep = side})
    self.Root = self.Scroll.Root
    self.Root.Name = 'ItemList'
    self.Grid = Layout.Grid(self.Scroll.Content, {GridTrack.Pixels(side)}, {GridTrack.Pixels(side)})
    self.Activated = Signal.new()
    self.Highlighted = Signal.new()
    self.Dragged = Signal.new()
    self.Slots = {}
    self.Items = {}
    self.Records = {}
    self.Search = ''
    self.Filter = 'All'
    self.Rows = 1

    return self
end

function ItemList:GetInfo(item)
    local record = item.Record
    local info = self.Records[record]

    if not info or info.Revision ~= record.Revision then
        info = {
            Revision = record.Revision,
            Value = record.Value,
            Icon = InventoryViewService:ResolveIcon(record.Icon),
            Enchanted = record.EnchantmentId ~= nil and record.EnchantmentId ~= '',
            Slots = Equipment.GetSlots(item, Numidium.Morrowind.Enum),
        }

        self.Records[record] = info
    end

    return info
end

function ItemList:Matches(item)
    if self.Search ~= '' and not string.find(string.lower(item.Name), self.Search, 1, true) then
        return false
    end

    local apparel = item:IsA('Clothing') or item:IsA('Armor')
    local magic = item:IsA('Potion') or item:IsA('Ingredient') or self:GetInfo(item).Enchanted

    if self.Filter == 'Weapons' then
        return item:IsA('Weapon')
    elseif self.Filter == 'Apparel' then
        return apparel
    elseif self.Filter == 'Magic' then
        return magic
    elseif self.Filter == 'Misc' then
        return not item:IsA('Weapon') and not apparel and not item:IsA('Potion') and not item:IsA('Ingredient')
    end

    return true
end

function ItemList:FocusFirst()
    if #self.Items > 0 then
        self.Slots[1].Root:Focus()
    end
end

function ItemList:Navigate(index, event)
    local key = event.ScanCodeName or event.ButtonName
    local target

    if key == 'Tab' and self.TabExit then
        target = index + (if event.Shift then -1 else 1)

        if not self.Items[target] then
            self.TabExit:Focus()
            return
        end
    elseif key == 'Left' or key == 'dpleft' then
        target = index - self.Rows
    elseif key == 'Right' or key == 'dpright' then
        target = index + self.Rows
    elseif key == 'Up' or key == 'dpup' then
        target = index - 1
    elseif key == 'Down' or key == 'dpdown' then
        target = index + 1
    end

    if target and self.Items[target] then
        self.Slots[target].Root:Focus()
    end
end

function ItemList:CreateSlot(index)
    local slot = ItemSlot.new()
    slot.Root.Parent = self.Grid

    self.Scroll.RevealOnFocus(slot.Root)

    local function OnNavigate(event)
        self:Navigate(index, event)
    end

    slot.Root.KeyDown:Connect(OnNavigate)
    slot.Root.KeyRepeated:Connect(OnNavigate)
    slot.Root.GamepadButtonDown:Connect(OnNavigate)

    slot.Activated:Connect(function(event)
        if not self.Dragging and not self.CancelledPress then
            self.Activated:Fire(slot.Item, event)
        end
    end)

    slot.Highlighted.Event:Connect(function(active, anchor)
        self.Highlighted:Fire(slot.Item, active, anchor)
    end)

    slot.Root.PointerDown:Connect(function(event)
        if event.ButtonName == 'Left' then
            self.Press = event
            self.PressedSlot = slot
            self.CancelledPress = false
            self.Dragging = false
        end
    end)

    slot.Root.PointerMove:Connect(function(event)
        local start = self.Press

        if start and self.PressedSlot == slot and not self.Dragging
            and math.abs(event.UiX - start.UiX) + math.abs(event.UiY - start.UiY) > 5 then
            self.Dragging = true
            self.Dragged:Fire(slot.Item, start, false)
        end
    end)

    slot.Root.PointerUp:Connect(function(event)
        if event.ButtonName == 'Left' then
            self.Press = nil
            self.PressedSlot = nil
            self.CancelledPress = false

            if self.Dragging then
                self.Dragging = false
                self.Dragged:Fire(slot.Item, event, true)
                slot.Root.Visible = slot.Item ~= nil
            end
        end
    end)

    slot.Root.InputCancelled:Connect(function()
        self.Press = nil
        self.PressedSlot = nil
        self.CancelledPress = false
        self.Dragging = false
        slot.Root.Visible = slot.Item ~= nil
    end)

    table.insert(self.Slots, slot)
    return slot
end

local function GetChargePercent(item)
    local enchantment = item.Record.Enchantment

    if not enchantment then
        return -1
    elseif enchantment.Type == Numidium.Morrowind.Enum.EnchantmentType.ConstantEffect then
        return 101
    end

    local current, maximum = MagicRules.ItemCharge(Numidium.Morrowind.Records, enchantment, item.Charge)
    return if maximum > 0 then math.floor(current * 100 / maximum) else 100
end

local function SortItems(left, right)
    local leftEquipped = left.EquippedSlot ~= nil
    local rightEquipped = right.EquippedSlot ~= nil

    if leftEquipped ~= rightEquipped then
        return leftEquipped
    end

    local leftType = typeOrder[left.ClassName] or math.huge
    local rightType = typeOrder[right.ClassName] or math.huge

    if leftType ~= rightType then
        return leftType < rightType
    end

    local leftName = string.lower(left.Name)
    local rightName = string.lower(right.Name)

    if leftName ~= rightName then
        return leftName < rightName
    end

    local leftCharge = GetChargePercent(left)
    local rightCharge = GetChargePercent(right)

    if leftCharge ~= rightCharge then
        return leftCharge > rightCharge
    elseif left.Condition ~= right.Condition then
        return left.Condition > right.Condition
    elseif left.Record.Value ~= right.Record.Value then
        return left.Record.Value > right.Record.Value
    elseif left.Weight ~= right.Weight then
        return left.Weight > right.Weight
    elseif left.Record.RecordId ~= right.Record.RecordId then
        return left.Record.RecordId < right.Record.RecordId
    end

    return left.Id < right.Id
end

function ItemList:Refresh(inventory, preview)
    self.Preview = preview
    self.Inventory = inventory
    self.Revision = inventory.Revision
    self.Items = {}

    local items = if preview then preview.Items else inventory:GetItems()

    for _, item in items do
        if item:IsA('Item') and (item ~= self.CarriedItem or item.Count > self.CarriedCount) and self:Matches(item) then
            table.insert(self.Items, item)
        end
    end

    table.sort(self.Items, function(left, right)
        if preview and preview.Pending[left] ~= preview.Pending[right] then
            return preview.Pending[left] == true
        end

        return SortItems(left, right)
    end)
end

function ItemList:LayoutSlots(size)
    local rows = math.max(1, math.floor(size.Y / side))

    if math.ceil(#self.Items / rows) * side > size.X then
        rows = math.max(1, math.floor((size.Y - scrollbarSpace) / side))
    end

    local columns = math.max(1, math.ceil(#self.Items / rows))
    self.Rows = rows
    -- Empty space to the right of the last column is also a drop target.
    self.Scroll.Content.Size = LayoutVector.new(0, math.max(size.X, columns * side), 1, 0)
    self.Grid.GridTemplateColumns = table.create(columns, GridTrack.Pixels(side))
    self.Grid.GridTemplateRows = table.create(rows, GridTrack.Pixels(side))

    for index, item in self.Items do
        local slot = self.Slots[index] or self:CreateSlot(index)

        slot.Root.Visible = true
        slot.Root.GridColumn = math.ceil(index / rows)
        slot.Root.GridRow = (index - 1) % rows + 1
        local preview = self.Preview
        local count = if preview then preview.Counts[item] else item.Count

        if item == self.CarriedItem then
            count -= self.CarriedCount
        end

        -- A count change may arrive during the next Ctrl-click. Only cancel the
        -- press if the slot now represents a different stack.
        if self.Press and self.PressedSlot == slot and not self.Dragging and slot.Item ~= item then
            self.CancelledPress = true
            self.Press = nil
        end

        slot:SetItem(item, self:GetInfo(item), count, preview and preview.Pending[item])
    end

    for index = #self.Items + 1, #self.Slots do
        local slot = self.Slots[index]
        -- Keep the press target alive until release even if the last item moves to the cursor.
        slot.Root.Visible = self.Dragging and self.PressedSlot == slot or false
        slot.Content.Visible = false
        slot.Item = nil
    end
end

function ItemList:SetCarried(item, count)
    if self.CarriedItem ~= item or self.CarriedCount ~= count then
        self.CarriedItem = item
        self.CarriedCount = count
        self.Revision = nil
    end
end

function ItemList:Update(inventory, preview)
    local size = self.Root.AbsoluteSize
    local changed = preview ~= self.Preview or inventory ~= self.Inventory or inventory.Revision ~= self.Revision

    if changed then
        self:Refresh(inventory, preview)
    end

    if size.X > 0 and size.Y > 0 and (changed or size.X ~= self.Width or size.Y ~= self.Height) then
        self.Width, self.Height = size.X, size.Y
        self:LayoutSlots(size)
    end
end

function ItemList:SelectFilter(filter, search)
    self.Filter = filter
    self.Search = string.lower(search)
    self.Revision = nil
    self.Scroll.SetPosition(0, 0)
end

return table.freeze({new = ItemList.new, SortItems = SortItems})
