local Operations, Crime, InventoryService, Records, Stock, MagicRules = ...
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

local Barter = {}
Barter.__index = Barter

local options = {'Cancel', 'Buy', 'Sell', 'Offer'}
local maxGold = 2147483647

local function Modified(stat)
    return if stat then stat.Modified else 0
end

local function Rating(actor, disposition, capped)
    local stats = actor.Morrowind.Stats
    local skill = Modified(stats.Skills.Mercantile)
    local luck = Modified(stats.Attributes.Luck) * 0.1
    local personality = Modified(stats.Attributes.Personality) * 0.2

    if capped then
        skill = math.min(skill, 100)
        luck = math.min(luck, 10)
        personality = math.min(personality, 10)
    end

    return (disposition + skill + luck + personality) * Crime.Combat.FatigueTerm(actor)
end

local function Price(item, count, difference)
    local record = item.Record
    local maximum = record.Health or record.Uses or -1
    local value = record.Value

    if item:IsA('Potion') then
        value = MagicRules.PotionValue(Records, record)
    elseif item.Soul ~= '' then
        local creature = Records.Creatures:Get(item.Soul)

        if creature then
            value *= creature.Soul or 1
        end
    end

    if maximum > 0 and item.Condition >= 0 then
        value *= item.Condition / maximum
    end

    local base = math.floor(value * math.abs(count))
    local cap = math.max(1, math.floor(base * 0.75))

    -- Positive quantities are purchases. Positive balances pay the player.
    if count > 0 then
        local price = if difference then math.floor(base * (100 - difference * 0.5) / 100) else base
        return -math.max(cap, price)
    elseif not difference or base == 0 then
        return base
    end

    return math.clamp(math.floor(base * (50 + difference * 0.5) / 100), 1, cap)
end

function Barter.PriceDifference(trade)
    if trade.Merchant:IsA('NPC') then
        return Rating(trade.Actor, trade.Disposition - 50, true) - Rating(trade.Merchant, 0, true)
    end
end

function Barter:Quote()
    local difference = Barter.PriceDifference(self.Trade)
    local total = 0

    for item, count in self.Pending do
        total += Price(item, count, difference)
    end

    return total
end

local function Haggle(trade, offer, quote)
    if offer <= quote then
        return true, 0
    elseif not trade.Merchant:IsA('NPC') or (quote < 0 and offer > 0) then
        return false
    end

    local settings = Operations.Setting
    local percent = math.floor(100 * (offer - quote) / math.max(offer, -quote))
    local disposition = (settings('fdispositionmod') or 1) * (trade.Disposition - 50)
    local difference = Rating(trade.Actor, disposition, false) - Rating(trade.Merchant, 0, false)
    local chance = (settings('fbargainoffermulti') or -4) * percent
        + (settings('fbargainofferbase') or 50) + math.modf(difference)

    return math.random(1, 100) <= chance, percent
end

local function Accepts(item, flags)
    local record = item.Record

    if not record or not record.Value or record.Value < 0 or Stock.IsGold(item)
        or item:GetAttribute('Bound') or item:GetAttribute('Cursed') or record.IsKey then
        return false
    end

    local mask = categories[item.ClassName] or 0

    if record.EnchantmentId and record.EnchantmentId ~= '' then
        mask = bit32.bor(mask, 0x1000)
    end

    return bit32.band(flags, mask) ~= 0
end

function Barter.new(trade)
    local self = setmetatable({}, Barter)
    self.Trade = trade
    self.Pending = {}
    self.Stock = {}
    self.Sources = {}
    self.MerchantGold = Operations.Prepare(trade.Merchant) or 0

    local merchant = trade.Merchant
    local owner = string.lower(merchant.Record.RecordId)

    self:AddInventory(merchant.Inventory)

    for _, object in merchant.Parent:GetChildren() do
        if (object:IsA('Container') or object:IsA('Item')) and string.lower(object.Owner or '') == owner
            and not object:GetAttribute('Disabled') then
            if object:IsA('Container') and object.Inventory then
                InventoryService:Resolve(object.Inventory, trade.Actor.Morrowind.Stats.Level)
                self:AddInventory(object.Inventory)
            elseif object:IsA('Item') then
                self:AddStock(object)
            end
        end
    end

    self.Groups = {}

    for _, group in Stock.Group(self.Stock) do
        self.Groups[group.First] = group
    end

    return self
end

function Barter:AddInventory(inventory)
    for _, item in inventory:GetItems() do
        self:AddStock(item)
    end
end

function Barter:AddStock(item)
    if not item.EquippedSlot and Accepts(item, self.Trade.Flags) then
        self.Stock[item.Id] = item
        self.Sources[item] = {Parent = item.Parent, Revision = item.Revision}
    end
end

function Barter:Page(message)
    local items = {}

    for _, item in self.Stock do
        items[item] = 0
    end

    for item, count in self.Pending do
        items[item] = count
    end

    return message or '', options, {
        Barter = true,
        CanClose = false,
        Gold = Crime.CountGold(self.Trade.Actor),
        MerchantGold = self.MerchantGold,
        Balance = self:Quote(),
        Items = items,
    }
end

function Barter:IsCurrent()
    for item, source in self.Sources do
        if not item.IsValid or item.Parent ~= source.Parent or item.Revision ~= source.Revision then
            return false
        end
    end

    return true
end

function Barter:Stage(input, direction)
    local id, amount = string.match(input, '^(.+) (%d+)$')
    local count = tonumber(amount)
    local actor = self.Trade.Actor
    local item = self.Stock[id]
    local buying = item ~= nil

    if not buying then
        for _, candidate in actor.Inventory:GetItems() do
            if candidate.Id == id then
                item = candidate
                break
            end
        end
    end

    if not item or not count or count < 1 or count > maxGold then
        return self:Page()
    end

    if item:GetAttribute('Bound') then
        return self:Page(Operations.Setting('sbarterdialog9') or 'You cannot sell summoned items!')
    elseif not Accepts(item, self.Trade.Flags) then
        return self:Page(Operations.Setting('sbarterdialog4') or 'I do not buy this item.')
    end

    local nextCount = (self.Pending[item] or 0) + direction * count
    local moved = if buying then nextCount else -nextCount

    local group = self.Groups[item]

    if moved < 0 or (buying and not group) or moved > (if group then group.Count else item.Count) then
        return self:Page()
    end

    if not buying then
        self.Sources[item] = if moved > 0 then {Parent = item.Parent, Revision = item.Revision} else nil
    end

    self.Pending[item] = if moved == 0 then nil else nextCount
    return self:Page()
end

function Barter:AdjustDisposition(accepted)
    local trade = self.Trade

    if trade.Merchant:IsA('NPC') then
        local delta = if accepted then Operations.Setting('ibartersuccessdisposition') or 1
            else Operations.Setting('ibarterfaildisposition') or -1

        trade.TemporaryDisposition = (trade.TemporaryDisposition or 0) + delta
        trade:RefreshDisposition()
    end
end

-- Prefer the merchant's own inventory, then containers, then loose stock.
local function SourcePriority(item, merchant)
    if item.Parent == merchant.Inventory then
        return 1
    end

    return if item.Parent:IsA('Inventory') then 2 else 3
end

function Barter:Transfers()
    local result = {}
    local merchant = self.Trade.Merchant

    for item, count in self.Pending do
        if count < 0 then
            result[item] = count
        else
            local sources = self.Groups[item].Items

            table.sort(sources, function(left, right)
                local a, b = SourcePriority(left, merchant), SourcePriority(right, merchant)
                return if a == b then left.Id < right.Id else a < b
            end)

            local remaining = count

            for _, source in sources do
                local amount = math.min(remaining, source.Count)

                result[source] = amount
                remaining -= amount

                if remaining == 0 then
                    break
                end
            end
        end
    end

    return result
end

function Barter:Offer(offer)
    local trade = self.Trade
    local actor, merchant = trade.Actor, trade.Merchant

    if not next(self.Pending) then
        return self:Page(Operations.Setting('sbarterdialog11') or 'There are no items being traded.')
    elseif not offer or not (math.abs(offer) <= maxGold and offer == math.floor(offer)) then
        return self:Page()
    elseif -offer > Crime.CountGold(actor) then
        return self:Page(Operations.Setting('sbarterdialog1') or 'You do not have enough gold.')
    elseif offer > self.MerchantGold then
        return self:Page(Operations.Setting('sbarterdialog2') or 'The merchant does not have enough gold.')
    end

    for item, count in self.Pending do
        if count < 0 and Crime:Reclaim(actor, merchant, item, -count) then
            self.Confiscated = true
            local message = Operations.Setting('snotifymessage49') or 'That belongs to me!'
            return (message:gsub('%%s', function() return item.Name end))
        end
    end

    local accepted, gain = Haggle(trade, offer, self:Quote())

    if not accepted then
        self:AdjustDisposition(false)
        return self:Page(Operations.Setting('snotifymessage9') or 'Your offer is refused.')
    end

    if not Operations.Settle(actor, merchant, self:Transfers(), -offer) then
        return 'That offer is no longer available.'
    end

    self.Accepted = true
    self:AdjustDisposition(true)

    if gain > 0 then
        local skill = Records.Skills:Get('Mercantile')
        Crime.Combat.Progression:Use(actor, 'Mercantile', gain, false, if skill then skill.UseValues[1] else nil)
    end

    return nil
end

function Barter:Choose(index, input)
    if index == 1 then
        return nil
    elseif not self:IsCurrent() then
        return 'That offer is no longer available.'
    elseif index == 4 then
        return self:Offer(tonumber(input))
    end

    return self:Stage(input, if index == 2 then 1 else -1)
end

return table.freeze(Barter)
