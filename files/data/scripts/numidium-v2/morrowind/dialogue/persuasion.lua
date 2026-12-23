local InventoryService, Crime, Records = ...

local Persuasion = {}
local options = {'Back', 'Admire', 'Intimidate', 'Taunt', 'Bribe 10 Gold', 'Bribe 100 Gold', 'Bribe 1000 Gold'}
local prices = {[5] = 10, [6] = 100, [7] = 1000}
local bribeBonuses = {[10] = 35, [100] = 75, [1000] = 150}

function Persuasion.Open(actor)
    local gold = Crime.CountGold(actor)
    local lastEnabled = #options

    while prices[lastEnabled] and prices[lastEnabled] > gold do
        lastEnabled -= 1
    end

    return '', options, {
        Dialogue = true,
        Persuading = true,
        CanClose = false,
        Gold = gold,
        LastEnabled = lastEnabled,
    }
end

local function Modified(stat)
    return if stat then stat.Modified else 0
end

local function Rating(actor, action, reputation, player)
    local settings = Crime.Settings
    local stats = actor.Morrowind.Stats
    local personality = Modified(stats.Attributes.Personality) / (settings.fpersonalitymod or 5)
    local luck = Modified(stats.Attributes.Luck) / (settings.fluckmod or 10)
    local fatigue = Crime.Combat.FatigueTerm(actor)
    local fame = reputation * (settings.freputationmod or 1)

    if action == 'Bribe' then
        local trading = Modified(stats.Skills.Mercantile) + luck + personality
        return (trading + (if player then 0 else fame)) * fatigue
    end

    local speech = Modified(stats.Skills.Speechcraft) + luck + personality + fame

    if action == 'Intimidate' then
        -- Only the player's level bonus bypasses the fatigue multiplier.
        local level = (stats.Level or 1) * (settings.flevelmod or 5)
        return if player then speech * fatigue + level else (speech + level) * fatigue
    end

    return speech * fatigue
end

local function Roll(trade, action, price, reputation)
    local actor, npc = trade.Actor, trade.Merchant
    local playerRating = Rating(actor, action, reputation(actor), true)
    local npcRating = Rating(npc, action, reputation(npc), false)
    local distance = math.abs(trade.Disposition - 50)
    local chance = (1 - distance * 0.02) * (playerRating - npcRating + 50)
    local settings = Crime.Settings

    if price then
        chance += settings['fbribe' .. price .. 'mod'] or bribeBonuses[price]
    end

    return math.max(settings.iperminchance or 5, chance) - math.random(0, 99)
end

local function AdjustAggression(npc, change)
    local stats = Crime.Combat.Native.Stats(npc)
    local fight = npc:GetAttribute('Fight') or stats.Fight or 0
    local flee = npc:GetAttribute('Flee') or stats.Flee or 0

    npc:SetAttribute('Fight', math.clamp(fight + change, 0, 100))
    npc:SetAttribute('Flee', math.clamp(flee - change, 0, 100))
end

local function CalculateChanges(trade, action, margin)
    local settings = Crime.Settings
    local minimum = settings.iperminchange or 10
    local multiplier = settings.fperdierollmult or 0.3
    local scale = settings.fpertempmult or 1
    local success = margin >= 0
    local change = math.floor(margin * multiplier)
    local temporary

    if action == 'Intimidate' then
        local difference = if margin == 0 then 1 else math.floor(margin)
        change = -math.abs(math.floor(difference * multiplier))

        if success then
            local reduction = math.max(minimum, math.floor(difference * multiplier * scale))

            AdjustAggression(trade.Merchant, -reduction)
            temporary = if -change < minimum then minimum else -math.floor(change * scale)
        else
            temporary = math.floor(change * scale)
        end
    elseif action == 'Taunt' then
        local difference = math.abs(math.floor(margin))
        change = math.floor(-difference * multiplier)

        if success then
            local increase = math.max(minimum, math.floor(difference * multiplier * scale))

            AdjustAggression(trade.Merchant, increase)
            change = math.min(-minimum, change)
        end

        temporary = math.modf(change * scale)
    else
        if success then
            change = math.max(minimum, change)
        end

        temporary = math.modf(change * scale)
    end

    temporary = math.clamp(temporary, -trade.Disposition, 100 - trade.Disposition)
    local permanent = if scale == 0 then 0 else math.modf(temporary / scale)

    if action == 'Intimidate' then
        permanent = if success then -permanent else change
    end

    return temporary, permanent
end

local function ApplyDisposition(trade, temporary, permanent)
    local actor, npc = trade.Actor, trade.Merchant
    local base = Crime.Disposition.GetBase(actor, npc)
    local modifier = Crime.GetCrimeModifier(actor, npc)
    local derived = Crime.Disposition.Unclamped(actor, npc, Crime.Settings, modifier)
    local offset = math.modf(derived - base)

    -- Save only the lasting change. The difference belongs to this conversation,
    -- so even an interrupted dialogue cannot save intimidation as a permanent bonus.
    local saved = math.clamp(base + permanent, -offset, 100 - offset)

    actor.Inventory:SetAttribute('Disposition:' .. npc.Id, saved)
    trade.TemporaryDisposition = (trade.TemporaryDisposition or 0) + temporary - (saved - base)
    trade:RefreshDisposition()
end

local function PayBribe(actor, npc, price)
    local transfers = {}

    for _, item in actor.Inventory:GetItems() do
        if item.Record and string.lower(item.Record.RecordId) == 'gold_001' then
            local count = math.min(item.Count, price)

            table.insert(transfers, {Item = item, Recipient = npc.Inventory, Count = count})
            price -= count

            if price == 0 then
                return InventoryService:TransferItems(actor, transfers)
            end
        end
    end

    return false
end

function Persuasion.Attempt(trade, index, reputation)
    local actor, npc = trade.Actor, trade.Merchant
    local price = prices[index]
    local action = if price then 'Bribe' else options[index]

    if not action or index == 1 or not npc:IsA('NPC') or (price and Crime.CountGold(actor) < price) then
        return nil
    end

    trade:RefreshDisposition()
    local margin = Roll(trade, action, price, reputation)
    local success = margin >= 0

    if success and price and not PayBribe(actor, npc, price) then
        return nil
    end

    local temporary, permanent = CalculateChanges(trade, action, margin)
    ApplyDisposition(trade, temporary, permanent)

    local skill = Records.Skills:Get('Speechcraft')
    local usage = if success then 1 else 2
    local useValue = if skill then skill.UseValues[usage] else nil

    if success or (useValue and useValue > 0) then
        Crime.Combat.Progression:Use(actor, 'Speechcraft', 1, false, useValue)
    end

    return action .. (if success then ' Success' else ' Fail')
end

return table.freeze(Persuasion)
