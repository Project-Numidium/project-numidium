local Operations, Crime, Barter, CellNames, ReplicationService = ...
local trainingCompleted = ReplicationService:CreateEvent('Numidium.TrainingCompleted')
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

function ServiceOffers:ListRepairs()
    local offers = {}
    local multiplier = Operations.Setting('frepairmult') or 1

    for _, item in self.Trade.Actor.Inventory:GetItems() do
        local maximum = self.Trade.RepairMaximum(item)

        if maximum then
            local ratio = math.max(1, math.floor(maximum / math.max(1, item.Record.Value)))
            local units = math.floor((maximum - item.Condition) / ratio)

            table.insert(offers, {
                Name = string.lower(item.Name),
                Id = item.Id,
                Item = item,
                Revision = item.Revision,
                BasePrice = math.max(1, math.floor(multiplier * units)),
            })
        end
    end

    table.sort(offers, ByName)
    return offers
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

function ServiceOffers:ListTraining()
    local skills, useBase = Operations.Training()
    local trainer = self.Trade.Merchant.Morrowind.Stats.Skills
    local player = self.Trade.Actor.Morrowind.Stats.Skills
    local multiplier = Operations.Setting('itrainingmod') or 10
    local offers = {}

    -- Insert ahead of strictly weaker skills so ties retain content file order.
    for _, id in skills do
        local skill = trainer[id]

        if not skill or not player[id] then
            continue
        end

        local level = if useBase then skill.Base else skill.Modified
        local index = 1

        while offers[index] and offers[index].Level >= level do
            index += 1
        end

        if index <= 3 then
            table.insert(offers, index, {
                Id = id,
                Level = level,
                BasePrice = math.floor(player[id].Base * multiplier),
            })
            offers[4] = nil
        end
    end

    return offers
end

function ServiceOffers:Train(index, quoted)
    local trade = self.Trade
    local actor = trade.Actor
    local native = Crime.Combat.Native

    trade:RefreshDisposition()
    local current = self:ListTraining()[index - 1]
    local difference = Barter.PriceDifference(trade) or 0

    if not current or current.Id ~= quoted.Id or Rules.ServicePrice(current.BasePrice, difference) ~= quoted.Price then
        return self:Page()
    end

    local skill = current.Id
    local stats = actor.Morrowind.Stats
    local level = stats.Skills[skill].Base
    local _, _, governing = native.Gain(actor, skill)
    local attribute = governing and stats.Attributes[governing]

    if level >= current.Level or level + 1 > 100 then
        return self:Page(false, 'sServiceTrainingWords')
    elseif not attribute or level >= attribute.Modified then
        return self:Page(false, 'sNotifyMessage17')
    end

    if not Operations.Exchange(actor, trade.Merchant, self.Revision, quoted.Price, 'Train', skill) then
        return self:Page()
    end

    Crime.Combat.Progression:CreditTraining(actor, skill)
    local advanced = native.TimeService:PassTime('Training', 2)
    local player = native.PlayerForActor(actor)

    if player then
        trainingCompleted:FireClient(player, skill, level + 1, stats.CanLevelUp == true, advanced)
    end

    return nil
end

local function Integer(value, minimum, maximum)
    local number = tonumber(value)

    if number and number % 1 == 0 and number >= minimum and number <= maximum then
        return number
    end
end

local function ReadEffects(fields, trade)
    local known = {}
    local effects = {}

    for _, spell in Operations.Services(trade.Actor, trade.Merchant, 'Known') do
        table.insert(known, spell.Id)
    end

    local available = Rules.SpellmakingEffects(Records, known)
    local stats = trade.Actor.Morrowind.Stats

    for index = 3, #fields do
        local parts = string.split(fields[index], '|')
        local id = parts[1]
        local data = available[id]

        if #parts ~= 8 or not data or not Rules.CanAddEffect(effects, id, data.Flags) then
            return
        end

        local range = Integer(parts[2], 0, 2)
        local limit = if bit32.btest(data.Flags, 8) then 1 else 100
        local minimum = Integer(parts[3], 1, limit)
        local maximum = Integer(parts[4], minimum or 1, limit)
        local duration = Integer(parts[5], 1, if bit32.btest(data.Flags, 4) then 1 else 1440)
        local area = Integer(parts[6], 0, if range == 0 then 0 else 50)
        local skill, attribute = parts[7], parts[8]

        if not range or not Rules.AllowsRange(data.Flags, range) or not minimum or not maximum or not duration or not area
            or bit32.btest(data.Flags, 1) ~= (skill ~= '') or bit32.btest(data.Flags, 2) ~= (attribute ~= '')
            or (skill ~= '' and not Records.Skills:Get(skill)) or (attribute ~= '' and not stats.Attributes[attribute]) then
            return
        end

        table.insert(effects, {
            EffectId = id, Range = range, Min = minimum, Max = maximum, Duration = duration,
            Area = area, SkillId = skill, AttributeId = attribute,
        })
    end

    return effects
end

function ServiceOffers:CreateSpell(fields)
    local trade = self.Trade
    local actor = trade.Actor
    local name = fields and fields[1]

    if not name or #name > 240 or not name:find('%S') or name:find('%c') or not utf8.len(name)
        or #fields < 3 or #fields > 10 or self.Revision ~= actor.Inventory.Revision then
        return self:Page(false, 'sNotifyMessage30')
    end

    local effects = ReadEffects(fields, trade)

    if not effects then
        return self:Page(false, 'sNotifyMessage30')
    end

    local difference = Barter.PriceDifference(trade) or 0
    local cost, _, price = Rules.SpellmakingQuote(Records, effects, actor.Morrowind.Stats, difference)

    if price ~= tonumber(fields[2]) or price > Crime.CountGold(actor) or price > 2147483647 or cost > 100000000 then
        return self:Page(false, 'sNotifyMessage18')
    end

    local draft = Records.Spells:CreateDraft()
    draft.Name = name
    draft.Type = Operations.Enum.SpellType.Spell
    draft.Cost = cost

    for _, effect in effects do
        table.insert(draft.Effects, effect)
    end

    if not Operations.Craft('Spellmaking', actor, trade.Merchant, nil, nil, '', self.Revision, price, 0, draft, nil, false) then
        return self:Page(false, 'sNotifyMessage18')
    end

    trade.ServiceOffers = nil
    trade.Action = nil
    return nil, nil, {SpellCreated = true}
end

function ServiceOffers:Page(purchased, refusal)
    if self.Trade.Action == 'Spellmaking' then
        self.Revision = self.Trade.Actor.Inventory.Revision
        return '', {'Cancel', 'Buy'}, {
            Spellmaking = true, CanClose = false, Refusal = refusal,
            Gold = Crime.CountGold(self.Trade.Actor), Difference = Barter.PriceDifference(self.Trade) or 0,
        }
    end

    local actor = self.Trade.Actor
    local travel = self.Trade.Action == 'Travel'
    local offers = if travel then self:ListDestinations()
        elseif self.Trade.Action == 'Repair' then self:ListRepairs()
        elseif self.Trade.Action == 'Train' then self:ListTraining() else self:ListSpells()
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
        Refusal = refusal,
        Offset = self.Offset,
    }

    for i = self.Offset + 1, math.min(self.Offset + pageSize, #offers) do
        local offer = offers[i]

        offer.Price = Rules.ServicePrice(offer.BasePrice, difference)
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
        if trade.Action == 'Train' then
            return self:Train(index, offer)
        elseif trade.Action == 'Repair' then
            local item = offer.Item

            if not item.IsValid or item.Revision ~= offer.Revision or trade.Actor.Inventory.Revision ~= self.Revision
                or not trade.RepairMaximum(item) then
                return self:Page()
            end

            local paid = Operations.Craft('Condition', trade.Actor, trade.Merchant, nil, item, '',
                self.Revision, offer.Price, item.Record.Health - item.Condition)
            return self:Page(paid)
        end

        local purchased = Operations.Exchange(trade.Actor, trade.Merchant, self.Revision,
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
