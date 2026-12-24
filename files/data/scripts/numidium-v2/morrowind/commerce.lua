local Operations, Crafting, Crime, Barter, ServiceOffers = ...
local Commerce = {}
Commerce.__index = Commerce

Commerce.RepairMaximum = Crafting.RepairMaximum

function Commerce:RefreshDisposition()
    Crime.Disposition.ApplyPendingChanges(self.Actor, self.Merchant)
    self.Disposition = Crime:GetDisposition(self.Actor, self.Merchant, self.TemporaryDisposition)
end

function Commerce.new(actor, merchant)
    local self = setmetatable({}, Commerce)
    self.Actor = actor
    self.Merchant = merchant
    self.Flags = merchant.Morrowind.ServiceFlags
    self.Services = {}
    self:RefreshDisposition()

    if bit32.band(self.Flags, 0x37ff) ~= 0 then
        table.insert(self.Services, 'Barter')
    end

    if bit32.band(self.Flags, 0x20000) ~= 0 then
        table.insert(self.Services, 'Repair')
    end

    if bit32.band(self.Flags, 0x4000) ~= 0 then
        table.insert(self.Services, 'Train')
    end

    if bit32.band(self.Flags, 0x800) ~= 0 then
        table.insert(self.Services, 'Spells')
    end

    if bit32.band(self.Flags, 0x8000) ~= 0 then
        table.insert(self.Services, 'Spellmaking')
    end

    if bit32.band(self.Flags, 0x10000) ~= 0 then
        table.insert(self.Services, 'Enchant')
    end

    if merchant.Morrowind.OffersTravel and #Operations.Services(actor, merchant, 'Travel') > 0 then
        table.insert(self.Services, 'Travel')
    end

    return self
end

function Commerce.UseTool(actor, tool)
    if tool:IsA('Apparatus') then
        return Crafting.new(actor, nil, tool, 'Alchemy')
    elseif tool:IsA('Repair') then
        return Crafting.new(actor, nil, tool, 'Repair')
    end

    return Crafting.new(actor, nil, tool, 'Tools')
end

function Commerce:ListOffers(action)
    if action == 'Barter' then
        self.Barter = Barter.new(self)
        return self.Barter:Page()
    end

    self.Action = action

    if action == 'Enchant' then
        self.Craft = Crafting.new(self.Actor, self.Merchant, nil, action)
        self.Craft.Trade = self
        self.Craft.Difference = Barter.PriceDifference
        return self.Craft:EnchantPage()
    end

    Operations.Prepare(self.Merchant)

    self.ServiceOffers = ServiceOffers.new(self)
    return self.ServiceOffers:Page()
end

function Commerce:Choose(index, fields)
    if self.ServiceOffers then
        if index == 1 then
            self.ServiceOffers = nil
            self.Action = nil
            return nil
        end

        if self.Action == 'Spellmaking' then
            return self.ServiceOffers:CreateSpell(fields)
        end

        return self.ServiceOffers:Choose(index)
    end

    if self.Craft then
        local text, options, data = self.Craft:Choose(index, fields)

        if not options then
            self.Craft = nil
            self.Action = nil
        end

        return text, options, data
    end
end

return table.freeze(Commerce)
