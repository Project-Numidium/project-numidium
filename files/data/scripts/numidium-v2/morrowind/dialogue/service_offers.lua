local Operations, Crime, Barter, CellNames = ...
local Records = Operations.Records
local Rules = Operations.MagicRules
local ServiceOffers = {}
ServiceOffers.__index = ServiceOffers

-- Leave room for dismissal and navigation in the 64-option interaction payload.
local pageSize = 60

function ServiceOffers.new(trade)
    return setmetatable({Trade = trade, Offset = 0}, ServiceOffers)
end

local function ByName(a, b)
    if a.Name == b.Name then
        return a.Id < b.Id
    end

    return a.Name < b.Name
end

function ServiceOffers:ListSpells()
    local trade = self.Trade
    local offers = {}
    local inherited = Rules.Inherited(Records, trade.Merchant)
    local multiplier = Operations.Setting('fspellvaluemult') or 1

    for _, offer in Operations.Services(trade.Actor, trade.Merchant, 'Spells') do
        local spell = Records.Spells:Get(offer.Id)

        if spell and spell.Type == Operations.Enum.SpellType.Spell and not inherited[string.lower(offer.Id)] then
            offer.BasePrice = math.floor(Rules.SpellCost(Records, spell) * multiplier)
            offer.Name = string.lower(spell.Name)
            table.insert(offers, offer)
        end
    end

    table.sort(offers, ByName)
    return offers
end

function ServiceOffers:ListDestinations()
    local trade = self.Trade
    local actor = trade.Actor
    local routes = Operations.Services(actor, trade.Merchant, 'Travel')
    local passengers = 1 + #Crime.Combat.Native.GetTravelFollowers(actor, actor.Parent, actor.Position)
    local wilderness = Operations.Setting('sdefaultcellname') or 'Wilderness'
    local fareDivisor = Operations.Setting('ftravelmult') or 4000
    local timeDivisor = Operations.Setting('ftraveltimemult') or 16000
    local exterior = trade.Merchant.Parent:GetAttribute('GridX') ~= nil

    for _, route in routes do
        local fare = Operations.Setting('fmagesguildtravel') or 10

        if exterior then
            -- The fare includes elevation, but journey time uses horizontal distance.
            local offset = route.Position - actor.Position
            local distance = math.sqrt(offset.X * offset.X + offset.Y * offset.Y)

            fare = math.floor(offset.Magnitude / (if fareDivisor > 0 then fareDivisor else 1))
            route.Hours = if timeDivisor > 0 then math.floor(distance / timeDivisor) else 0
        end

        route.Name = CellNames.GetDisplayName(route.CellId, Records, wilderness)
        route.BasePrice = fare * passengers
    end

    return routes
end

function ServiceOffers:Page(purchased)
    local actor = self.Trade.Actor
    local travel = self.Trade.Action == 'Travel'
    local offers = if travel then self:ListDestinations() else self:ListSpells()
    local difference = Barter.PriceDifference(self.Trade) or 0
    local lastOffset = math.floor(math.max(0, #offers - 1) / pageSize) * pageSize

    self.Offset = math.clamp(self.Offset, 0, lastOffset)
    self.Revision = actor.Inventory.Revision
    self.Shown = {}

    local options = {if travel then 'Cancel' else 'OK'}
    local data = {
        ServiceList = self.Trade.Action,
        CanClose = false,
        Gold = Crime.CountGold(actor),
        Purchased = purchased == true,
        Offset = self.Offset,
    }

    for i = self.Offset + 1, math.min(self.Offset + pageSize, #offers) do
        local offer = offers[i]
        local base = math.max(1, offer.BasePrice)

        offer.Price = math.max(1, math.floor(base * (100 - 0.5 * difference) / 100))
        table.insert(options, if travel then offer.Name else offer.Id)
        self.Shown[#options] = offer
        data['Price' .. #options] = offer.Price
    end

    data.LastOffer = #options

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

function ServiceOffers:Choose(index)
    local offer = self.Shown[index]
    local trade = self.Trade

    if index == self.Previous then
        self.Offset -= pageSize
    elseif index == self.Next then
        self.Offset += pageSize
    elseif offer and offer.Price <= Crime.CountGold(trade.Actor) then
        local purchased = Operations.Exchange(trade.Actor, trade.Merchant, nil, self.Revision,
            offer.Price, trade.Action, offer.Id)

        if purchased and trade.Action == 'Travel' then
            if not offer.Hours then
                Crime.Simulation:PlaySound3D(trade.Actor, 'mysticism cast')
            elseif offer.Hours > 0 then
                Crime.Combat.Native.TimeService:PassTime('Travel', math.min(offer.Hours, 24 * 365))
            end

            return nil
        end

        return self:Page(purchased)
    end

    return self:Page()
end

return table.freeze(ServiceOffers)
