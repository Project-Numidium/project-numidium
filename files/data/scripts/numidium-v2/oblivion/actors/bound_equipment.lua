-- Only constant abilities are active just from knowing the spell.
local ability = 4
local bound = 'TES4.Bound'
local displaced = 'TES4.Displaced'
local BoundEquipment = {}

function BoundEquipment.Register(items)
    items:RegisterProperty(bound, 'Boolean')
    items:RegisterProperty(displaced, 'Boolean')
end

local function Equip(actor, id)
    local owner = actor.Object
    local services = actor.World.Services
    local inventory = services.InventoryService
    local items = services.ItemService
    local record = services.RecordService:GetRecord(id)
    local slot = record and EquipmentSlots.Primary(record)
    if not slot or not owner.Inventory then
        return
    end
    inventory:Resolve(owner.Inventory)
    local current = owner.Inventory:GetItems()
    for _, item in current do
        if item.Record.RecordId == id and items:GetProperty(item, bound) then
            return
        end
    end
    local summoned = inventory:CreateItem(owner, id, 1, {[bound] = true})
    if not summoned then
        return
    end
    local worn = {}
    for _, item in current do
        if item.EquippedSlot then
            table.insert(worn, item)
        end
    end
    if not services.EquipmentService:Equip(owner, summoned, slot) then
        inventory:TransferItems(owner, {{Item = summoned, Count = 1}})
        return
    end
    for _, item in worn do
        if item.IsValid and not item.EquippedSlot and not items:GetProperty(item, bound) then
            items:SetProperty(item, displaced, true)
        end
    end
end

function BoundEquipment.Apply(actor)
    for _, id in actor.Record.SpellIds or {} do
        local spell = actor.World.Services.RecordService:GetRecord(id)
        if spell and spell.SpellType == ability then
            for _, effect in spell.Effects do
                if effect.AssociatedItemId and effect.AssociatedItemId ~= '' then
                    Equip(actor, effect.AssociatedItemId)
                end
            end
        end
    end
end

function BoundEquipment.Remove(actor)
    local owner = actor.Object
    if not owner.Inventory or not owner.Inventory.IsResolved then
        return
    end
    local services = actor.World.Services
    local items = services.ItemService
    local remove, restore = {}, {}
    for _, item in owner.Inventory:GetItems() do
        if items:GetProperty(item, bound) then
            table.insert(remove, {Item = item, Count = item.Count})
        elseif items:GetProperty(item, displaced) then
            table.insert(restore, item)
        end
    end
    if #remove > 0 then
        services.InventoryService:TransferItems(owner, remove)
    end
    for _, item in restore do
        items:SetProperty(item, displaced, nil)
        services.EquipmentService:Equip(owner, item, EquipmentSlots.Primary(item.Record))
    end
end

return table.freeze(BoundEquipment)
