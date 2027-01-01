local Services = Numidium.Services
local Inventory = Services.InventoryService
local UI = Numidium.UI
local Choices = require('scripts.numidium-v2.oblivion.ui.components.choices')
local Slots = require('scripts.numidium-v2.oblivion.equipment_slots')

local function LookupRecord(id)
    return Services.RecordService:GetRecord(id)
end

local InventoryMenu = {}
InventoryMenu.__index = InventoryMenu

function InventoryMenu:Close()
    self.Menu:Close()
    if self.Container then
        Inventory:Request('Close')
    end
    if self.Pause then
        self.Pause:Release()
        self.Pause = nil
    end
    self.Container = nil
    self.Pending = nil
    self.Root.Visible = false
end

function InventoryMenu:ShowBag(storage, message)
    self.Menu:Close()
    local actor = Services.PlayerService.LocalPlayer.Actor
    local own = actor.Inventory
    local bag = if storage then self.Container else own
    if not bag or not bag.IsValid then
        self:Close()
        return
    end
    self.Root.Visible = true
    self.Storage = storage
    if not self.Pause then
        self.Pause = Services.TimeService:Pause()
    end

    local function Return()
        self:ShowBag(storage)
    end

    local function Request(action, item, count, destination, slot)
        if not item.IsValid or (destination and not destination.IsValid) then
            Return()
            return
        end
        self.Pending = Inventory:Request(action, item, count, destination, slot)
        self.Menu:Show('Inventory', {}, function() self:Close() end, nil, 'Waiting for the server…', 'Close')
        if not self.Pending then
            self:ShowBag(storage, 'Unable to send the request.')
        end
    end

    local rows = {}
    if self.Container then
        table.insert(rows, {Text = if storage then 'My inventory' else 'Container', Select = function()
            self:ShowBag(not storage)
        end})
        if storage and #bag:GetItems() > 0 then
            table.insert(rows, {Text = 'Take all', Select = function() Request('TakeAll', bag) end})
        end
    end

    local items = table.clone(bag:GetItems())
    table.sort(items, function(a, b)
        return if a.Name == b.Name then a.Id < b.Id else a.Name < b.Name
    end)

    for _, item in items do
        local label = if item.Name ~= '' then item.Name else item.Record.RecordId
        if item.Count > 1 then
            label ..= ' (' .. item.Count .. ')'
        end
        if item.EquippedSlot then
            label ..= '  [Equipped]'
        end

        table.insert(rows, {Text = label, Select = function()
            if not item.IsValid or item.Parent ~= bag then
                Return()
                return
            end

            local options = {}
            local slot = item.EquippedSlot
            if storage then
                table.insert(options, {Text = 'Take', Select = function() Request('Transfer', item, item.Count, own) end})
            else
                local primary = Slots.Primary(item.Record)
                local locked = Services.ItemService:GetProperty(item, 'TES4.EquipLocked')
                if primary and not locked then
                    local action = if slot then 'Unequip' else 'Equip'
                    table.insert(options, {Text = action, Select = function()
                        Request(action, item, item.Count, nil, slot or primary)
                    end})
                elseif not primary and Slots.CanUse(actor, item.Record, LookupRecord) then
                    table.insert(options, {Text = 'Use', Select = function() Request('Use', item, 1) end})
                end
                if self.Container and not slot and not item.Record.QuestItem then
                    table.insert(options, {Text = 'Store', Select = function()
                        Request('Transfer', item, item.Count, self.Container)
                    end})
                end
            end
            local detail = string.format('Weight  %.1f     Value  %d', item.Weight, item.Record.Value or 0)
            self.Menu:Show(label, options, Return, nil, detail, 'Return')
        end})
    end
    local title = if storage then bag.Parent.Name else string.format('Inventory    %.1f / %.1f', own.TotalWeight, own.Capacity)
    self.Menu:Show(title, rows, function() self:Close() end, nil, message, 'Close')
end

function InventoryMenu.new()
    local self = setmetatable({}, InventoryMenu)
    self.Root = UI.Frame.new()
    self.Root.Name = 'OblivionInventory'
    self.Root.Size = UI.LayoutVector.new(1, 0, 1, 0)
    self.Root.Visible = false
    self.Root.Parent = UI.Root
    self.Menu = Choices.new(self)

    Inventory.Opened:Connect(function(bag)
        if bag.Parent and bag.Parent:IsA('Container') and not Services.UIService:IsInputCaptured() then
            self.Container = bag
            self:ShowBag(true)
        end
    end)
    Inventory.Resolved:Connect(function(result)
        if self.Pending == result.Sequence then
            self.Pending = nil
            self:ShowBag(self.Storage, if result.Applied then nil else 'That action is unavailable.')
        end
    end)

    local function Input(key)
        if self.Root.Visible then
            self.Menu:OnInput(key)
        end
    end
    Services.UserInputService.KeyDown:Connect(function(event) Input(event.ScanCodeName) end)
    Services.UserInputService.GamepadButtonDown:Connect(function(event) Input(event.ButtonName) end)
    Services.RunService.PreRender:Connect(function()
        if self.Container and not self.Container.IsValid then
            self:Close()
        end
    end)
    Services.RunService.Stopping:Connect(function()
        self:Close()
        self.Root:Destroy()
    end)
    return self
end

return table.freeze(InventoryMenu)
