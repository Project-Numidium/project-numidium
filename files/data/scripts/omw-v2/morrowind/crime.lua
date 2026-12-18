local InventoryService, Native = ...

local Crime = {}
Crime.__index = Crime

local function RecordId(object)
    return if object and object.Record then string.lower(object.Record.RecordId) else ''
end

local function IsGuard(npc)
    return npc.Morrowind and string.lower(npc.Morrowind.ClassId or '') == 'guard'
end

local function Rank(actor, faction)
    local ranks = Native.Load(actor, 'FactionRanks')

    if ranks[faction] then
        return ranks[faction]
    end

    local data = actor.Morrowind
    if data and string.lower(data.FactionId or '') == faction then
        return data.FactionRank
    end

    return nil
end

local function LedgerKey(recordId)
    return 'Stolen/' .. string.lower(recordId)
end

local function SaveLedger(actor, key, entries)
    Native.Save(actor, key, if next(entries) then entries else nil, true)
end

function Crime.new()
    local self = setmetatable({}, Crime)
    self.Pursuits = {}
    self.Hostile = {}
    self.Settings = {}

    InventoryService.ItemTaken:Connect(function(event)
        self:OnTaken(event)
    end)

    return self
end

function Crime:Initialize(combat, simulation, settings)
    self.Combat = combat
    self.Simulation = simulation
    self.Settings = settings
end

function Crime:GetDisposition(actor, npc)
    return Native.Load(actor, 'CrimeDisposition')[npc.Id] or 0
end

function Crime:Ownership(actor, item, source, event)
    local owner = if event then event.Owner else item.Owner
    local faction = if event then event.Faction else item.Faction
    local rank = if event then event.OwnerRank else item:GetAttribute('OwnerRank')
    local global = if event then event.OwnerGlobal else item:GetAttribute('OwnerGlobal')

    if source then
        if source:IsA('Actor') then
            return nil
        end

        owner = source:GetAttribute('Owner') or ''
        faction = source:GetAttribute('Faction') or ''
        rank = source:GetAttribute('OwnerRank')
        global = source:GetAttribute('OwnerGlobal')

        if RecordId(source) == 'stolen_goods' then
            return 'Owner:stolen_goods'
        end
    end

    if global and Native.Global(actor, global) ~= 0 then
        return nil
    end

    owner = string.lower(owner)
    faction = string.lower(faction)

    if owner ~= '' and owner ~= 'player' then
        return 'Owner:' .. owner
    end

    if faction ~= '' then
        local membership = Rank(actor, faction)

        if not membership or membership < (rank or 0) or Native.Load(actor, 'Expelled')[faction] then
            return 'Faction:' .. faction
        end
    end

    return nil
end

function Crime:OnTaken(event)
    local actor = event.Actor
    if actor.ClassName ~= 'Actor' then
        return
    end

    local owner = self:Ownership(actor, event.Item, event.Source, event)
    if not owner then
        return
    end

    local record = RecordId(event.Item)
    local gold = record == 'gold_001'
    local value = event.Count * (if gold then 1 else Native.Value(event.Item))
    local victim = self:FindOwner(actor, owner)

    if not gold and not (victim and victim:GetAttribute('Dead')) then
        local key = LedgerKey(record)
        local entries = Native.Load(actor, key)

        entries[owner] = (entries[owner] or 0) + event.Count
        SaveLedger(actor, key, entries)
    end

    self:ReportTheft(actor, victim, owner, value)
end

function Crime:FindOwner(actor, owner)
    if not self.Combat or not owner:match('^Owner:') then
        return nil
    end

    local id = owner:sub(7)
    for _, npc in self.Combat.Native.Active() do
        if npc:IsA('NPC') and RecordId(npc) == id and self.Combat.Native.CanInteract(actor, npc) then
            return npc
        end
    end

    return nil
end

function Crime:CanReport(actor, npc, victim)
    return npc:IsA('NPC') and not npc:GetAttribute('KnockedDown')
        and (not victim or npc:GetAttribute('CombatTarget') ~= victim.Id)
        and self.Combat.Detection:CanObserve(npc, actor)
end

function Crime:StartPursuit(npc, actor)
    local current = self.Pursuits[npc]
    if current and current.IsValid then
        return
    end

    self.Combat.Native.InterruptPackage(npc)
    self.Pursuits[npc] = actor
    npc:SetAttribute('Pursuing', actor.Id)
end

function Crime:React(actor, npc, value, distance, alarm, disposition)
    local settings = self.Settings
    local penalty = (settings.fdispstealing or -0.5) * value
    local change = math.modf(penalty * alarm / 100)

    if change ~= 0 then
        local base = actor.Inventory:GetAttribute('Disposition:' .. npc.Id)
            or (npc.Morrowind and npc.Morrowind.BaseDisposition) or 50
        disposition[npc.Id] = math.clamp((disposition[npc.Id] or 0) + change, -base, 100 - base)
    end

    if alarm >= 100 and IsGuard(npc) then
        self:StartPursuit(npc, actor)
        return
    end

    local fight = (settings.ffightstealing or 1) * value
    fight += (50 - penalty) * (settings.ffightdispmult or 1)
    fight += (settings.ifightdistancebase or 0) - distance * (settings.ffightdistancemultiplier or 0)

    if (npc:GetAttribute('Fight') or Native.Stats(npc).Fight or 0) + math.max(0, fight * alarm / 100) >= 100 then
        self.Hostile[npc] = actor
        self.Combat:Engage(npc, actor)
    end
end

function Crime:ReportTheft(actor, victim, owner, value)
    if not self.Combat then
        return
    end

    self.Combat:Initialize(actor)
    local neighbors = {}
    local seen = false
    local reported = false

    for _, npc in self.Combat.Native.Active() do
        if not self:CanReport(actor, npc, victim) then
            continue
        end

        local distance = self.Combat.Distance(actor, npc)
        if npc ~= victim and distance > (self.Settings.falarmradius or 2000) then
            continue
        end

        local alarm = Native.Stats(npc).Alarm or 0
        table.insert(neighbors, {NPC = npc, Distance = distance, Alarm = alarm})
        reported = reported or alarm >= 100

        if self.Combat.Detection:CanSee(npc, actor, distance) then
            seen = true
            if self.ScriptService then
                self.ScriptService:SetCharacterGlobal(actor, 'Random100', math.random(0, 99))
            end

            local voice = Native.Voice(npc, actor, 'thief')

            if voice then
                self.Simulation:PlayVoice(npc, voice)
            end
        end
    end

    if not seen then
        return
    end

    -- A witness raises the alarm. A different nearby NPC can report it.
    local disposition = Native.Load(actor, 'CrimeDisposition')
    for _, entry in neighbors do
        self:React(actor, entry.NPC, value, entry.Distance, entry.Alarm, disposition)
    end

    Native.Save(actor, 'CrimeDisposition', disposition, true)
    if not reported then
        return
    end

    local fine = math.max(1, math.floor(value * (self.Settings.fcrimestealing or 1)))
    self:SetBounty(actor, (actor:GetAttribute('Bounty') or 0) + fine)

    local faction = if victim and victim.Morrowind then victim.Morrowind.FactionId else owner:match('^Faction:(.+)')
    if faction and Rank(actor, string.lower(faction)) then
        self:SetExpelled(actor, faction, true)
    end
end

function Crime:SetExpelled(actor, faction, value)
    local expelled = Native.Load(actor, 'Expelled')
    expelled[string.lower(faction)] = if value then true else nil

    Native.Save(actor, 'Expelled', expelled, true)
end

function Crime:SetBounty(actor, value)
    self.Combat:Initialize(actor)
    actor:SetAttribute('Bounty', math.clamp(math.floor(value), 0, 2147483647), true)
    self.Combat:SaveVitals(actor, true)
end

function Crime:PrepareDialogue(actor)
    if not self.ScriptService then
        return
    end

    local gold = 0
    for _, item in actor.Inventory:GetItems() do
        if RecordId(item) == 'gold_001' then
            gold += item.Count
        end
    end

    local bounty = actor:GetAttribute('Bounty') or 0
    local minimum = if bounty > 0 then 1 else 0
    local turnIn = math.max(minimum, math.floor(bounty * (self.Settings.fcrimegoldturninmult or 1)))
    local discount = math.max(minimum, math.floor(bounty * (self.Settings.fcrimegolddiscountmult or 1)))

    self.ScriptService:SetCharacterGlobal(actor, 'CrimeGoldTurnIn', turnIn)
    self.ScriptService:SetCharacterGlobal(actor, 'CrimeGoldDiscount', discount)
    self.ScriptService:SetCharacterGlobal(actor, 'PCHasCrimeGold', if gold >= bounty then 1 else 0)
    self.ScriptService:SetCharacterGlobal(actor, 'PCHasTurnIn', if gold >= turnIn then 1 else 0)
    self.ScriptService:SetCharacterGlobal(actor, 'PCHasGoldDiscount', if gold >= discount then 1 else 0)
end

function Crime:Reclaim(actor, merchant, item)
    local key = LedgerKey(RecordId(item))
    local entries = Native.Load(actor, key)
    local owner = 'Owner:' .. RecordId(merchant)

    if not entries[owner] then
        owner = 'Faction:' .. string.lower(merchant.Morrowind.FactionId or '')
    end

    if not entries[owner] then
        return false
    end

    -- Commerce offers one item per transaction.
    local transfer = {Item = item, Recipient = merchant.Inventory, Count = 1}
    if InventoryService:TransferItems(actor, {transfer}) then
        entries[owner] = if entries[owner] > 1 then entries[owner] - 1 else nil
        SaveLedger(actor, key, entries)
        self:ReportTheft(actor, merchant, owner, Native.Value(item))
    end

    return true
end

function Crime:IsArresting(guard, actor)
    return self.Pursuits[guard] == actor and (actor:GetAttribute('Bounty') or 0) > 0
end

function Crime:StopPursuit(guard)
    self.Pursuits[guard] = nil
    if guard.IsValid then
        guard:SetAttribute('Pursuing', nil)
        self.Combat.Native.StopMoving(guard)
    end
end

function Crime:Update(delta, think)
    if think then
        for _, guard in self.Combat.Actors do
            if guard:GetAttribute('Pursuing') and not self.Pursuits[guard] then
                self:StopPursuit(guard)
            end
        end

        for npc, actor in self.Hostile do
            if not actor.IsValid or not npc.IsValid or self.Combat.Engaged[npc] ~= actor then
                self.Hostile[npc] = nil
            end
        end

        local threshold = self.Settings.icrimethreshold or 1000
        for _, actor in self.Combat.Players do
            local bounty = actor:GetAttribute('Bounty') or 0
            if bounty < threshold or actor:GetAttribute('Dead') then
                continue
            end

            for _, guard in self.Combat.Actors do
                if guard:IsA('NPC') and IsGuard(guard) and not guard:GetAttribute('InCombat')
                    and not self.Pursuits[guard] and self:CanReport(actor, guard)
                    and self.Combat.Distance(guard, actor) < (self.Settings.falarmradius or 2000)
                    and self.Combat.Detection:CanSee(guard, actor, self.Combat.Distance(guard, actor)) then
                    if bounty >= threshold * (self.Settings.icrimethresholdmultiplier or 5) then
                        self.Combat:Engage(guard, actor)
                    else
                        self:StartPursuit(guard, actor)
                    end
                end
            end
        end
    end

    for guard, actor in self.Pursuits do
        if not guard.IsValid or not actor.IsValid or not self:IsArresting(guard, actor)
            or actor:GetAttribute('Dead') or guard:GetAttribute('InCombat') or not self:CanReport(actor, guard) then
            self:StopPursuit(guard)
        elseif guard:GetAttribute('ConversationTarget') or self.Combat.Detection:LostTarget(guard, actor) then
            self.Combat.Native.StopMoving(guard)
        elseif self.Combat.Distance(guard, actor) <= 100 and self.Combat.HasLineOfSight(guard, actor) then
            self.Combat.Native.StopMoving(guard)
            Native.RequestConversation(actor, guard)
        else
            self.Combat.Native.RunTo(guard, actor.Position, delta)
        end
    end
end

local function Confiscate(actor, items, evidence, transfers)
    local ledgers = {}

    for _, item in items do
        local key = LedgerKey(RecordId(item))
        local entries = ledgers[key]
        if not entries then
            entries = Native.Load(actor, key)
            ledgers[key] = entries
        end

        local count = 0
        for owner, stolen in entries do
            local amount = math.min(item.Count - count, stolen)
            count += amount
            entries[owner] = if stolen > amount then stolen - amount else nil
            if count == item.Count then
                break
            end
        end

        if count > 0 then
            table.insert(transfers, {Item = item, Count = count, Recipient = evidence.Inventory})
        end
    end

    return ledgers
end

function Crime:Settle(actor, fee, days)
    local items = actor.Inventory:GetItems()
    local transfers = {}

    for _, item in items do
        if fee > 0 and RecordId(item) == 'gold_001' then
            local count = math.min(fee, item.Count)
            table.insert(transfers, {Item = item, Count = count})
            fee -= count
        end
    end

    if fee > 0 then
        return false
    end

    local evidence = Native.FindContainer(actor, 'prisonmarker', 'stolen_goods', days > 0)
    local ledgers = if evidence then Confiscate(actor, items, evidence, transfers) else {}

    if #transfers > 0 and not InventoryService:TransferItems(actor, transfers) then
        return false
    end

    for key, entries in ledgers do
        SaveLedger(actor, key, entries)
    end

    if evidence then
        evidence:SetAttribute('LockLevel', 50, true)
        evidence:SetAttribute('Locked', true, true)
    end

    if days > 0 then
        self.Combat.Progression:ServeJail(actor, days)
        self.Combat.Native.TimeService:PassTime('Jail', days * 24)
    end

    self:ClearCharges(actor)
    return true
end

function Crime:ClearCharges(actor)
    self:SetBounty(actor, 0)
    Native.Save(actor, 'CrimeDisposition', nil, true)

    for npc, offender in self.Hostile do
        if offender == actor then
            self.Hostile[npc] = nil
            self.Combat:Disengage(npc, actor)
        end
    end

    for guard, offender in self.Pursuits do
        if offender == actor then
            self:StopPursuit(guard)
        end
    end
end

function Crime:GoToJail(actor)
    local bounty = actor:GetAttribute('Bounty') or 0
    local days = math.clamp(math.floor(bounty / math.max(1, self.Settings.idaysinprisonmod or 100)), 1, 365)

    return self:Settle(actor, 0, days)
end

function Crime:StartCombat(npc, actor)
    if not self:IsArresting(npc, actor) then
        self.Combat:Engage(npc, actor)
        return
    end

    for pursuer, offender in self.Pursuits do
        if offender == actor then
            self:StopPursuit(pursuer)
            self.Hostile[pursuer] = actor
            self.Combat:Engage(pursuer, actor)
        end
    end
end

function Crime:Arrest(actor, guard, choice)
    local bounty = actor:GetAttribute('Bounty')

    if choice == 2 then
        if self:GoToJail(actor) then
            return nil
        end
    elseif choice == 3 then
        self:StartCombat(guard, actor)

        return nil
    elseif choice == 1 and self:Settle(actor, bounty, 0) then
        return nil
    end

    local message = if choice == 1 then 'You do not have enough gold.' else 'You have committed a crime.'
    return message, {string.format('Pay fine (%d gold)', bounty), 'Go to jail', 'Resist arrest'}
end

local crime = Crime.new()

local Public = {}

function Public.GetStolenCount(actor, recordId, owner, faction)
    local entries = Native.Load(actor, LedgerKey(recordId))

    if owner then
        local prefix = if faction then 'Faction:' else 'Owner:'
        return entries[prefix .. string.lower(owner)] or 0
    end

    local total = 0
    for _, count in entries do
        total += count
    end

    return total
end

function Public.IsTheft(actor, item, holder)
    return crime:Ownership(actor, item, holder) ~= nil
end

function Public.IsExpelled(actor, faction)
    return Native.Load(actor, 'Expelled')[string.lower(faction)] == true
end

function Public.GetFactionRank(actor, faction)
    return Rank(actor, string.lower(faction))
end

function Public.SetFactionRank(actor, faction, rank)
    assert(actor.ClassName == 'Actor' and #faction > 0 and #faction <= 128)
    assert(rank == nil or (rank >= 0 and rank <= 9 and rank % 1 == 0))

    local ranks = Native.Load(actor, 'FactionRanks')
    ranks[string.lower(faction)] = rank
    Native.Save(actor, 'FactionRanks', ranks, true)
end

crime.Public = table.freeze(Public)
return crime
