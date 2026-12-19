local Operations, Crafting, Crime, CellNames, Records = ...
local categories = {
    Weapon = 0x001,
    Armor = 0x002,
    Clothing = 0x004,
    Book = 0x008,
    Ingredient = 0x010,
    Lockpick = 0x020,
    Probe = 0x040,
    Light = 0x080,
    Apparatus = 0x100,
    Repair = 0x200,
    Miscellaneous = 0x400,
    Potion = 0x2000,
}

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
    local actor, merchant = self.Actor, self.Merchant
    local value = actor.Inventory:GetAttribute('Disposition:' .. merchant.Id) or merchant.Morrowind.BaseDisposition
    if merchant.Record then
        local pending = 'Disposition:mod:' .. string.lower(merchant.Record.RecordId)
        local modifier = actor.Inventory:GetAttribute(pending)

        if modifier then
            value = math.clamp(value + modifier, 0, 100)
            actor.Inventory:SetAttribute('Disposition:' .. merchant.Id, value)
            actor.Inventory:SetAttribute(pending, nil)
        end
    end

    local race = actor:GetAttribute('Race') or (actor.Morrowind and actor.Morrowind.RaceId)

    if race and race ~= '' and string.lower(race) == string.lower(merchant.Morrowind.RaceId or '') then
        value += Operations.Setting('fdispracemod') or 0
    end

    local personality = Operations.Stat(actor, 'Personality')
    value += (Operations.Setting('fdisppersonalitymult') or 0) * (personality - (Operations.Setting('fdisppersonalitybase') or 0))
    value -= (Operations.Setting('fdispcrimemod') or 0) * (actor:GetAttribute('Bounty') or 0)

    self.Disposition = math.clamp(math.floor(value + Crime:GetDisposition(actor, merchant)), 0, 100)
end

function Commerce.new(actor, merchant)
    local self = setmetatable({}, Commerce)
    self.Actor = actor
    self.Merchant = merchant
    self.Flags = merchant.Morrowind.ServiceFlags
    self.Services = {}
    self:RefreshDisposition()

    if bit32.band(self.Flags, 0x27ff) ~= 0 then
        table.insert(self.Services, 'Buy')
        table.insert(self.Services, 'Sell')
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

local function PersuasionRating(actor, skill)
    local personality = Operations.Stat(actor, 'Personality') / math.max(1, Operations.Setting('fpersonalitymod') or 5)
    local luck = Operations.Stat(actor, 'Luck') / math.max(1, Operations.Setting('fluckmod') or 10)

    return Operations.Stat(actor, skill) + luck + personality
end

function Commerce:Persuade(action, price)
    Operations.Prepare(self.Merchant)

    local skill = if price > 0 then 'Mercantile' else 'Speechcraft'
    local difference = PersuasionRating(self.Actor, skill) - PersuasionRating(self.Merchant, skill)
    local chance = (1 - math.abs(self.Disposition - 50) * 0.02) * (difference + 50)

    if price > 0 then
        chance += Operations.Setting('fbribe' .. price .. 'mod') or 0
    end

    local margin = math.max(Operations.Setting('iperminchance') or 5, chance) - math.random(0, 99)
    local change = math.floor((Operations.Setting('fperdierollmult') or 0.1) * margin)

    if margin >= 0 then
        change = math.max(Operations.Setting('iperminchange') or 1, change)
    end

    if action == 'Taunt' or action == 'Intimidate' then
        change = -math.abs(change)
    end

    local disposition = math.clamp(self.Disposition + change, 0, 100)
    local revision = self.Actor.Inventory.Revision

    if not Operations.Exchange(self.Actor, self.Merchant, nil, revision, price, 'Persuade', tostring(disposition)) then
        return 'Transaction refused.'
    end

    self.Disposition = disposition
    local topic = if price > 0 then 'Bribe' else action
    local result = if margin >= 0 then 'Success' else 'Fail'

    return string.format('%s - %d/100', result, disposition), topic .. ' ' .. result
end

function Commerce:Quote(value, action)
    if self.Merchant:IsA('Creature') or value == 0 then
        return value
    end

    local disposition = self.Disposition
    local difference = disposition - 50 + TradeSkill(self.Actor) - TradeSkill(self.Merchant)
    local multiplier = if action == 'Sell' then 50 + difference / 2 else 100 - difference / 2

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
    else
        if bit32.band(self.Flags, categories[item.ClassName] or 0) == 0 then
            return nil
        end

        if maximum > 0 and item.Condition >= 0 then
            value = math.floor(value * item.Condition / maximum)
        end
    end

    return self:Quote(value, action)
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
                Price = self:Quote(cost, 'Train'),
                Revision = self.Actor.Inventory.Revision,
            })
        end
    end
end

function Commerce:ListOffers(action)
    self.Action = action

    if self.Tool or action == 'Enchant' or action == 'Spellmaking' then
        self.Craft = Crafting.new(self.Actor, self.Merchant, self.Tool, action)
        return self.Craft:List()
    end

    Operations.Prepare(self.Merchant)

    self.Offers = {}
    self.Selected = nil
    self.Offset = 0

    if action == 'Train' then
        self:ListTraining()
    elseif action == 'Travel' or action == 'Spells' then
        local multiplier = if action == 'Travel' then Operations.Setting('fmagesguildtravel') or 10
            else Operations.Setting('fspellvaluemult') or 1

        local wilderness = Operations.Setting('sdefaultcellname') or 'Wilderness'

        for _, offer in Operations.Services(self.Actor, self.Merchant, action) do
            if action == 'Travel' then
                offer.Name = CellNames.GetDisplayName(offer.Id, Records, wilderness)
            end

            offer.Price = self:Quote(math.max(1, math.floor(offer.Cost * multiplier)), action)
            offer.Revision = self.Actor.Inventory.Revision

            table.insert(self.Offers, offer)
        end
    else
        local inventory = if action == 'Buy' then self.Merchant.Inventory else self.Actor.Inventory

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

    if (self.Action == 'Buy' or self.Action == 'Sell') and offer.Price >= 10 and self.Merchant:IsA('NPC') then
        local change = math.floor(offer.Price / 10)
        offer.Counter = if self.Action == 'Buy' then offer.Price - change else offer.Price + change

        table.insert(options, string.format('Offer %d gold', offer.Counter))
    end

    return caption, options
end

function Commerce:Accept(offer, counter)
    local price = offer.Price

    if offer.Item and (not offer.Item.IsValid or offer.Item.Revision ~= offer.Revision
        or self:ItemPrice(offer.Item, self.Action) ~= offer.Price) then
        return 'That offer is no longer available.'
    end

    if self.Action == 'Sell' and Crime:Reclaim(self.Actor, self.Merchant, offer.Item) then
        self.Confiscated = true
        local message = Operations.Setting('snotifymessage49') or 'That belongs to me!'
        return (message:gsub('%%s', function()
            return offer.Name
        end))
    end

    if counter then
        local difference = math.floor(100 * math.abs(price - offer.Counter) / math.max(price, offer.Counter))
        local disposition = self.Disposition - 50
        local chance = (Operations.Setting('fbargainoffermulti') or -1) * difference
            + (Operations.Setting('fbargainofferbase') or 0) + TradeSkill(self.Actor) - TradeSkill(self.Merchant)
            + (Operations.Setting('fdispositionmod') or 1) * disposition

        if math.random(1, 100) > chance then
            return 'Offer refused.'
        end

        price = offer.Counter
    end

    if Operations.Exchange(self.Actor, self.Merchant, offer.Item, offer.Revision, price, self.Action, offer.Id or offer.Name) then
        return 'Accepted.'
    end

    return 'Transaction refused.'
end

function Commerce:Choose(index)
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

        self.ActionResult = self:Accept(offer, index == 3)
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
