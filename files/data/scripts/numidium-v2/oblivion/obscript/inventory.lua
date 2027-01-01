-- Inventory events use committed stack identities. The owner of a carried script
-- is the individual stack, while Player is relative to the participating actor.
local InventoryScripts = {}
local lockProperty = 'TES4.EquipLocked'

local function Holder(vm, id)
    if not id or id:sub(1, 10) ~= 'inventory:' then
        return nil
    end
    return vm.World:GetObjectById(id:sub(11))
end

local function Form(object)
    if not object then
        return 0
    end
    return if object.Id:sub(1, 6) == 'actor:' then 0x14 else tonumber(object.Id) or 0
end

local function ItemScript(vm, id, record)
    if not record or not record.ScriptId then
        return nil
    end

    local item = vm.World:GetObjectById(id)
    local form = tonumber(id)
    local ref = vm.ItemScripts[id] or (form and vm.References[form])
    if not ref or not ref.Record then
        local key = item and item.ReferenceId or 'item:' .. id
        ref = vm:Attach(ref or {Id = key, Form = form, Object = item, Loaded = true}, record)
    end

    ref.ItemId = id
    ref.Object = item
    local parent = item and item.Parent
    local owner = parent and Holder(vm, parent.Id)
    ref.PlayerContext = if Form(owner) == 0x14 then owner else nil
    ref.Suspended = not item
    vm.ItemScripts[id] = ref
    if form then
        vm.References[form] = ref
    end
    return ref
end

local function Dispatch(vm, holder, id, record, event, actorEvent)
    if not holder or not record then
        return
    end
    local source = Form(holder)
    local player, action = vm.Player, vm.Action
    if source == 0x14 then
        vm.Player = holder
    end

    vm.Action = source
    local ref = ItemScript(vm, id, record)
    if ref then
        local filter = if source == 0x14 then vm.PlayerId else holder.ReferenceId
        vm:Dispatch(ref, event, filter)
    end
    if actorEvent and source ~= 0x14 and holder:IsA('Actor') and holder.Record and holder.Record.ScriptId then
        vm:Dispatch(vm:Bind(source, holder), actorEvent, record.RecordId)
    end
    vm.Player, vm.Action = player, action
end

local function OnTransaction(vm, event)
    for _, change in event.EquipmentChanges do
        local equip = change.Action == 'Equip'
        Dispatch(vm, vm.World:GetObjectById(change.ActorId), change.ItemId, vm.Records:GetRecord(change.RecordId),
            if equip then vm.Event.OnEquip else vm.Event.OnUnequip,
            if equip then vm.Event.OnActorEquip else vm.Event.OnActorUnequip)
    end

    for _, entry in event.Items do
        if not entry.Record then
            continue
        end
        if entry.SourceId == entry.DestinationId then
            if event.Action == 'Use' and not EquipmentSlots.Primary(entry.Record) then
                Dispatch(vm, Holder(vm, entry.SourceId), entry.ItemId, entry.Record, vm.Event.OnEquip)
            end
            continue
        end

        local previous = Holder(vm, entry.SourceId)
        local current = Holder(vm, entry.DestinationId)
        local id = if entry.ItemId ~= '' then entry.ItemId else entry.SourceItemId
        if previous then
            Dispatch(vm, previous, id, entry.Record, vm.Event.OnDrop)
        end
        if current then
            Dispatch(vm, current, id, entry.Record, vm.Event.OnAdd)
        end
    end
end

function InventoryScripts.Configure(vm, services)
    vm.ItemScripts = {}
    vm.Items = services.ItemService
    vm.Equipment = services.EquipmentService
    vm.Items:RegisterProperty(lockProperty, 'Boolean')
    vm.Inventory.TransactionCommitted:Connect(function(event)
        -- Keep Player bound to the initiating player when the recipient is a container or NPC.
        local player, action = vm.Player, vm.Action
        local actor = vm.World:GetObjectById(event.ActorId)
        if Form(actor) == 0x14 then
            vm.Player = actor
        end
        local ok, message = pcall(OnTransaction, vm, event)
        vm.Player, vm.Action = player, action
        if not ok then
            error(message, 0)
        end
    end)
end

-- Restore active item scripts without replaying acquisition or equipment events.
function InventoryScripts.Scan(vm, holder, active)
    local inventory = holder.Inventory
    if not inventory then
        return
    end
    for _, item in inventory:GetItems() do
        local ref = ItemScript(vm, item.Id, item.Record)
        if ref then
            active[ref] = true
        end
    end
end

local function Owner(vm, ref)
    local target = ref and ref.Form and vm:Resolve(ref.Form)
    local object = target and target.Object
    if object and object.Inventory then
        vm.Inventory:Resolve(object.Inventory)
        return object
    end
    return nil
end

local function SelectItems(holder, key, count)
    local selected = {}
    if count <= 0 then
        return selected
    end
    for _, item in holder.Inventory:GetItems() do
        if (not key and not item.Record.QuestItem) or (key and item.Record.RecordId == key.Id) then
            local units = math.min(count, item.Count)
            table.insert(selected, {Item = item, Count = units})
            count -= units
            if count <= 0 then
                break
            end
        end
    end
    return selected
end

function InventoryScripts.Register(vm, Register)
    local function Command(name, run)
        Register(name, function(ref, args)
            local owner = Owner(vm, ref)
            if not owner or run(owner, args) == false then
                vm:Warn('cannot execute ' .. name .. ' for ' .. tostring(ref.Id))
            end
        end)
    end

    Command('AddItem', function(owner, args)
        return vm.Inventory:CreateItem(owner, args[1].Id, args[2] or 1) ~= nil
    end)
    Command('RemoveItem', function(owner, args)
        local entries = SelectItems(owner, args[1], args[2] or 1)
        return #entries == 0 or vm.Inventory:TransferItems(owner, entries)
    end)
    Command('RemoveAllItems', function(owner, args)
        local recipient = Owner(vm, args[1])
        if args[1] and not recipient then
            return false
        end
        local entries = SelectItems(owner, nil, math.huge)
        for _, entry in entries do
            entry.Recipient = recipient and recipient.Inventory
        end
        return #entries == 0 or vm.Inventory:TransferItems(owner, entries)
    end)

    local function Drop(owner, item, count)
        return vm.Inventory:Execute(owner, 'Drop', item, count, nil, item.EquippedSlot)
    end

    Command('Drop', function(owner, args)
        for _, entry in SelectItems(owner, args[1], args[2] or 1) do
            if not Drop(owner, entry.Item, entry.Count) then
                return false
            end
        end
        return true
    end)

    local function CurrentItem(owner)
        local ref = vm.Owner
        if ref and ref.Id == owner.Id and ref.ItemId and ref.Object and ref.Object.IsValid then
            local item = ref.Object
            return item, item.Parent and Holder(vm, item.Parent.Id)
        end
        return nil, nil
    end

    Register('GetContainer', function(owner)
        local _, holder = CurrentItem(owner)
        return Form(holder)
    end)
    Register('DropMe', function(owner)
        local item, holder = CurrentItem(owner)
        if holder and not Drop(holder, item, 1) then
            vm:Warn('cannot drop ' .. owner.Id)
        end
    end)
    Register('RemoveMe', function(owner, args)
        local item, holder = CurrentItem(owner)
        local target = Owner(vm, args[1])
        if args[1] and not target then
            vm:Warn('unresolved RemoveMe destination')
        elseif holder then
            vm.Inventory:TransferItems(holder, {{Item = item, Count = 1, Recipient = target and target.Inventory}})
        end
    end)

    Command('EquipItem', function(owner, args)
        local first
        for _, entry in SelectItems(owner, args[1], math.huge) do
            if entry.Item.EquippedSlot then
                return true
            end
            first = first or entry.Item
        end
        local slot = first and EquipmentSlots.Primary(first.Record)
        if first and not slot then
            return vm.Inventory:Execute(owner, 'Use', first, 1)
        end
        if not slot or not vm.Equipment:Equip(owner, first, slot) then
            return false
        end
        if args[2] == 1 then
            vm.Items:SetProperty(first, lockProperty, true)
        end
        return true
    end)
    Command('UnequipItem', function(owner, args)
        for _, entry in SelectItems(owner, args[1], math.huge) do
            local item = entry.Item
            if item.EquippedSlot then
                local locked = vm.Items:GetProperty(item, lockProperty)
                if locked then
                    vm.Items:SetProperty(item, lockProperty, nil)
                end
                if not vm.Equipment:Unequip(owner, item) then
                    if locked then
                        vm.Items:SetProperty(item, lockProperty, true)
                    end
                    return false
                end
            end
        end
        return true
    end)
end

return InventoryScripts
