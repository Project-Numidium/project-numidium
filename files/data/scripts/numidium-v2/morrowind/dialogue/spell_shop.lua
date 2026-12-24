local Operations, Crime, Barter = ...
local Records = Operations.Records
local Rules = Operations.MagicRules
local SpellShop = {}
SpellShop.__index = SpellShop

-- Leave room for OK and navigation in the 64-option interaction payload.
local pageSize = 60

function SpellShop.new(trade)
    return setmetatable({Trade = trade, Offset = 0}, SpellShop)
end

local function ByName(a, b)
    if a.Name == b.Name then
        return a.Id < b.Id
    end

    return a.Name < b.Name
end

function SpellShop:ListOffers()
    local trade = self.Trade
    local offers = {}
    local inherited = Rules.Inherited(Records, trade.Merchant)
    local multiplier = Operations.Setting('fspellvaluemult') or 1
    local difference = Barter.PriceDifference(trade) or 0

    for _, offer in Operations.Services(trade.Actor, trade.Merchant, 'Spells') do
        local spell = Records.Spells:Get(offer.Id)

        if spell and spell.Type == Operations.Enum.SpellType.Spell and not inherited[string.lower(offer.Id)] then
            local base = math.max(1, math.floor(Rules.SpellCost(Records, spell) * multiplier))

            offer.Price = math.max(1, math.floor(base * (100 - 0.5 * difference) / 100))
            offer.Name = string.lower(spell.Name)
            table.insert(offers, offer)
        end
    end

    table.sort(offers, ByName)
    return offers
end

function SpellShop:Page(purchased)
    local actor = self.Trade.Actor
    local offers = self:ListOffers()
    local lastOffset = math.floor(math.max(0, #offers - 1) / pageSize) * pageSize

    self.Offset = math.clamp(self.Offset, 0, lastOffset)
    self.Revision = actor.Inventory.Revision
    self.Shown = {}

    local options = {'OK'}
    local data = {
        SpellShop = true,
        CanClose = false,
        Gold = Crime.CountGold(actor),
        Purchased = purchased == true,
        Offset = self.Offset,
    }

    for i = self.Offset + 1, math.min(self.Offset + pageSize, #offers) do
        local offer = offers[i]

        table.insert(options, offer.Id)
        self.Shown[#options] = offer
        data['Price' .. #options] = offer.Price
    end

    data.LastSpell = #options

    if self.Offset > 0 then
        table.insert(options, 'Previous')
        data.Previous = #options
    end

    if self.Offset < lastOffset then
        table.insert(options, 'Next')
        data.Next = #options
    end

    self.Previous = data.Previous
    self.Next = data.Next
    return '', options, data
end

function SpellShop:Choose(index)
    local offer = self.Shown[index]
    local trade = self.Trade

    if index == self.Previous then
        self.Offset -= pageSize
    elseif index == self.Next then
        self.Offset += pageSize
    elseif offer and offer.Price <= Crime.CountGold(trade.Actor) then
        local purchased = Operations.Exchange(trade.Actor, trade.Merchant, nil, self.Revision,
            offer.Price, 'Spells', offer.Id)

        return self:Page(purchased)
    end

    return self:Page()
end

return table.freeze(SpellShop)
