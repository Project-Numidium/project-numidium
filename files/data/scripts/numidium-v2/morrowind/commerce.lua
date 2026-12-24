local Operations, Crafting, Crime, CellNames, Records, Barter, SpellShop = ...
local Commerce = {}
Commerce.__index = Commerce

local function TradeSkill(actor)
    local skill = math.min(Operations.Stat(actor, 'Mercantile'), 100)
    local luck = math.min(Operations.Stat(actor, 'Luck') * 0.1, 10)
    local personality = math.min(Operations.Stat(actor, 'Personality') * 0.2, 10)

    return skill + luck + personality
end

local function IsAvailable(item)
    return item.IsValid and item.Record and string.lower(item.Record.RecordId) ~= 'gold_001'
        and not item.EquippedSlot and item.Script == '' and item.Faction == ''
        and (item.Owner == '' or item.Owner == 'player')
        and not item:GetAttribute('Bound') and not item:GetAttribute('Cursed')
end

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
    local self = setmetatable({}, Commerce)
    self.Actor = actor
    self.Tool = tool
    self.Action = 'Tools'
    self.Services = if tool.Soul ~= '' then {'Recharge', 'Enchant'}
        elseif tool:IsA('Repair') then {'Repair'} else {'Alchemy'}

    return self
end

function Commerce:Quote(value)
    if self.Merchant:IsA('Creature') or value == 0 then
        return value
    end

    local disposition = self.Disposition
    local difference = disposition - 50 + TradeSkill(self.Actor) - TradeSkill(self.Merchant)
    local multiplier = 100 - difference / 2

    return math.max(1, math.floor(value * multiplier / 100))
end

function Commerce:ItemPrice(item, action)
    if not IsAvailable(item) then
        return nil
    end

    local record = item.Record
    local value = record.Value
    local maximum = record.Health or record.Uses or -1

    if not value or value < 0 then
        return nil
    end

    if action == 'Repair' then
        if maximum <= 0 or item.Condition < 0 or item.Condition >= maximum or item.Count ~= 1 then
            return nil
        end

        local ratio = math.max(1, math.floor(maximum / math.max(1, value)))
        local cost = math.floor((maximum - item.Condition) / ratio)
        local multiplier = Operations.Setting('frepairmult') or 1

        value = math.max(1, math.floor(cost * multiplier))
    end

    return self:Quote(value)
end

function Commerce:ListTraining()
    local skills = {}

    for skill, attribute in Operations.Training(self.Merchant) do
        table.insert(skills, {
            Name = skill,
            Level = Operations.Stat(self.Merchant, skill),
            Attribute = attribute,
        })
    end

    table.sort(skills, function(a, b)
        if a.Level == b.Level then
            return a.Name < b.Name
        end

        return a.Level > b.Level
    end)

    for index = 1, math.min(3, #skills) do
        local skill = skills[index]
        local level = Operations.Stat(self.Actor, skill.Name)

        if level < skill.Level and level < Operations.Stat(self.Actor, skill.Attribute) then
            local cost = math.max(1, math.floor(level * (Operations.Setting('itrainingmod') or 10)))

            table.insert(self.Offers, {
                Name = skill.Name,
                Price = self:Quote(cost),
                Revision = self.Actor.Inventory.Revision,
            })
        end
    end
end

function Commerce:ListOffers(action)
    if action == 'Barter' then
        self.Barter = Barter.new(self)
        return self.Barter:Page()
    end

    self.Action = action

    if self.Tool or action == 'Enchant' or action == 'Spellmaking' then
        self.Craft = Crafting.new(self.Actor, self.Merchant, self.Tool, action)
        return self.Craft:List()
    end

    Operations.Prepare(self.Merchant)

    if action == 'Spells' then
        self.SpellShop = SpellShop.new(self)
        return self.SpellShop:Page()
    end

    self.Offers = {}
    self.Selected = nil
    self.Offset = 0

    if action == 'Train' then
        self:ListTraining()
    elseif action == 'Travel' then
        local multiplier = Operations.Setting('fmagesguildtravel') or 10
        local wilderness = Operations.Setting('sdefaultcellname') or 'Wilderness'

        for _, offer in Operations.Services(self.Actor, self.Merchant, action) do
            offer.Name = CellNames.GetDisplayName(offer.Id, Records, wilderness)
            offer.Price = self:Quote(math.max(1, math.floor(offer.Cost * multiplier)))
            offer.Revision = self.Actor.Inventory.Revision

            table.insert(self.Offers, offer)
        end
    else
        local inventory = self.Actor.Inventory

        for _, item in inventory:GetItems() do
            local price = self:ItemPrice(item, action)

            if price then
                table.insert(self.Offers, {Name = item.Name, Item = item, Price = price, Revision = item.Revision})
            end
        end
    end

    return self:ShowOffers()
end

function Commerce:ShowOffers()
    local options = { 'Back' }

    for index = self.Offset + 1, math.min(self.Offset + 60, #self.Offers) do
        local offer = self.Offers[index]

        table.insert(options, string.format('%s  (%d gold)', offer.Name, offer.Price))
    end

    if self.Offset + 60 < #self.Offers then
        table.insert(options, 'More')
    end

    return self.Action, options
end

function Commerce:Confirm(offer)
    self.Selected = offer

    local options = { 'Cancel', 'Accept' }
    local caption = string.format('%s %s for %d gold?', self.Action, offer.Name, offer.Price)

    return caption, options
end

function Commerce:Accept(offer)
    local price = offer.Price

    if offer.Item and (not offer.Item.IsValid or offer.Item.Revision ~= offer.Revision
        or self:ItemPrice(offer.Item, self.Action) ~= offer.Price) then
        return 'That offer is no longer available.'
    end

    if Operations.Exchange(self.Actor, self.Merchant, offer.Item, offer.Revision, price, self.Action, offer.Id or offer.Name) then
        return 'Accepted.'
    end

    return 'Transaction refused.'
end

function Commerce:Choose(index)
    if self.SpellShop then
        if index == 1 then
            self.SpellShop = nil
            self.Action = nil
            return nil
        end

        return self.SpellShop:Choose(index)
    end

    if self.Action == 'Tools' then
        return self:ListOffers(self.Services[index])
    end

    if self.Craft then
        local text, options = self.Craft:Choose(index)

        if not options then
            self.Craft = nil
            self.Action = nil
        end

        return text, options
    end

    if self.Selected then
        local offer = self.Selected
        self.Selected = nil

        if index == 1 then
            return self:ShowOffers()
        end

        self.ActionResult = self:Accept(offer)
        self.Action = nil
        return self.ActionResult
    end

    if index == 1 then
        self.Action = nil
        return nil
    end

    local offer = self.Offers[self.Offset + index - 1]

    if index == 62 then
        self.Offset += 60
        return self:ShowOffers()
    end

    return self:Confirm(offer)
end

return table.freeze(Commerce)
