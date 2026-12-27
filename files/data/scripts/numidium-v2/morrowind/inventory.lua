local Enum, Equipment, Placement, Vector3 = ...
local Inventory = {}
local handlers = {}

function Inventory.RegisterHandler(_, handler)
    assert(type(handler) == "function")
    assert(#handlers < 128, "Too many inventory handlers")
    table.insert(handlers, handler)
end

function Inventory.CalculateLoad(actor, strengthMultiplier, weight, baseStrength)
    local strength = tonumber(actor:GetAttribute("Strength")) or baseStrength or 40
    local feather = tonumber(actor:GetAttribute("Feather")) or 0
    local burden = tonumber(actor:GetAttribute("Burden")) or 0

    local capacity = math.clamp(strength * strengthMultiplier, 0, 1e9)

    return capacity, math.max(0, weight - feather + burden)
end

function Inventory.CanEquip(item, slot)
    if item.Count > 1 and not item:IsA("Weapon") then
        return false
    end

    if item.Condition == 0 and not item:IsA("Clothing") and not item:IsA("Light") then
        return false
    end

    return table.find(Equipment.GetSlots(item, Enum), slot) ~= nil
end

function Inventory.CanAccess(holder)
    if holder:GetAttribute("Disabled") then
        return false
    end

    if holder:GetAttribute("Locked") then
        return false, "Locked"
    end

    if holder:GetAttribute("Trapped") then
        return false
    end

    if holder:IsA("Actor") then
        return holder:GetAttribute("Dead") or holder:GetAttribute("Companion")
    end

    return holder:IsA("Container")
end

function Inventory.CanInteract(actor)
    -- Characters that skip the tutorial have no menu flag.
    return actor:GetAttribute("InventoryMenuEnabled") ~= false
end

function Inventory.Decide(actor, action, target, destination, slot, count, nativeItemUse, point, reach)
    -- Scripted grants and removals are independent of the player's menu access.
    if action ~= "Create" and action ~= "Destroy" and not Inventory.CanInteract(actor) then
        return false
    end

    if action == "CheckAccess" then
        return Inventory.CanAccess(target)
    end

    for _, handler in handlers do
        if handler(actor, action, target, destination, slot, count, point) == false then
            return false
        end
    end

    if action == "Open" then
        return Inventory.CanAccess(target)
    end

    -- Native use runs MWScript and the item's activation logic, including books and tools.
    if nativeItemUse and action == "Use" then
        return target.Parent == actor.Inventory
    end

    if target:GetAttribute("Cursed") or (target:GetAttribute("Bound") and action ~= "Destroy"
        and action ~= "Equip" and action ~= "Unequip") then
        return false
    end

    -- Clicking a world item with the inventory open requests the stack directly.
    -- Ordinary activation has no explicit destination and opens the reader first.
    if action == "Pickup" then
        if destination and destination ~= actor.Inventory then
            return false
        end

        if actor:GetAttribute("KnockedDown") or (actor:GetAttribute("Paralyze") or 0) > 0 then
            return false
        end
    end

    if (action == "Use" or (action == "Pickup" and not destination)) and target:IsA("Book") then
        if action == "Use" and actor:GetAttribute("InCombat") then
            return false
        end

        return "Read"
    end

    -- SERVER checks scripted pickup before committing the transfer.
    local receiving = action == "TakeAll" or (action == "Transfer" and destination == actor.Inventory)

    if action == "Drop" then
        return Placement.ResolveDrop(actor, point, Vector3, reach)
    end

    if action == "Unequip" then
        return true
    end

    if (action == "Equip" or action == "Use") and Inventory.CanEquip(target, slot) then
        if target.Count > 1 then
            local weaponType = target.Record.Type

            if weaponType ~= Enum.WeaponType.MarksmanThrown and weaponType ~= Enum.WeaponType.Arrow
                and weaponType ~= Enum.WeaponType.Bolt then
                return "EquipOne"
            end
        end

        return "Equip"
    end

    if target.Script ~= "" and not receiving and action ~= "Pickup" and action ~= "Destroy" then
        return false
    end

    if action == "Pickup" or action == "Transfer" or action == "TakeAll" then
        if target.Parent:IsA("Inventory") and target.Parent ~= actor.Inventory then
            local holder = target.Parent.Parent

            if target.EquippedSlot and not holder:GetAttribute("Dead") then
                return false
            end

            return Inventory.CanAccess(holder)
        end

        if destination and destination ~= actor.Inventory then
            local holder = destination.Parent

            return Inventory.CanAccess(holder) and not holder:GetAttribute("Organic")
        end
    elseif action == "Equip" then
        return false
    elseif action == "Use" then
        if count == 1 and (target:IsA("Repair") or target.Soul ~= ""
            or (target:IsA("Miscellaneous") and target.Record and string.lower(target.Record.RecordId):match("^misc_soulgem_"))
            or target:IsA("Apparatus")) then
            return "Craft"
        end

        return count == 1 and (target:IsA("Potion") or target:IsA("Ingredient"))
    end

    return true
end

return Inventory.RegisterHandler, Inventory.Decide, Inventory.CalculateLoad
