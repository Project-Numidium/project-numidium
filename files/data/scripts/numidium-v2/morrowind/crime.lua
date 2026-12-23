local InventoryService, Native, Ownership = ...
local ownership = Ownership.new(Native)

local Crime = {}
Crime.__index = Crime

local function RecordId(object)
    return if object and object.Record then string.lower(object.Record.RecordId) else ''
end

local function IsGuard(npc)
    return npc.Morrowind and string.lower(npc.Morrowind.ClassId or '') == 'guard'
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
    self.FineOffers = setmetatable({}, {__mode = 'k'})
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
    local modifier = Native.Load(actor, 'CrimeDisposition')[npc.Id] or 0
    return self.Disposition.GetDerived(actor, npc, self.Settings, modifier)
end

function Crime:ShouldAttack(actor, speaker, stats, disposition, knownWerewolf)
    local creature = speaker:IsA('Creature')

    if speaker:GetAttribute('CombatTarget') == actor.Id then
        return true
    end

    local calm = if creature then 'CalmCreature' else 'CalmHumanoid'

    if (speaker:GetAttribute(calm) or 0) > 0 or stats.Speed == 0 then
        return false
    end

    local settings = self.Settings
    local distance = (actor.Position - speaker.Position).Magnitude

    if creature then
        disposition = 50
    elseif not disposition then
        disposition = self:GetDisposition(actor, speaker)
    end

    local bias = (settings.ifightdistancebase or 0) - (settings.ffightdistancemultiplier or 0) * distance
    local fight = speaker:GetAttribute('Fight') or stats.Fight or 0

    bias += (50 - disposition) * (settings.ffightdispmult or 0)

    if not creature and (actor:GetAttribute('Werewolf') or knownWerewolf ~= 0) then
        fight += settings.iwerewolffightmod or 0
    end

    return fight + math.modf(bias) >= 100
end

function Crime:OnTaken(event)
    local actor = event.Actor
    if actor.ClassName ~= 'Actor' then
        return
    end

    local owner = ownership:GetOwner(actor, event.Item, event.Source, event)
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

    self:ReportPropertyCrime(actor, victim, owner, value)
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

function Crime:React(actor, witness, offense, disposition)
    local settings = self.Settings
    local npc = witness.NPC
    local alarm = witness.Alarm
    local victim = npc == offense.Victim
    local guard = IsGuard(npc)
    local pursue = guard and alarm >= 100
    local penalty = if victim then offense.VictimDisposition or offense.Disposition else offense.Disposition
    local fight = if victim then offense.VictimFight or offense.Fight else offense.Fight

    npc:SetAttribute('AlarmedBy', actor.Id)

    fight += (50 - penalty) * (settings.ffightdispmult or 1)
    fight += (settings.ifightdistancebase or 0) - witness.Distance * (settings.ffightdistancemultiplier or 0)

    local baseFight = npc:GetAttribute('Fight') or Native.Stats(npc).Fight or 0
    local hostile = not pursue and baseFight + math.max(0, fight * alarm / 100) >= 100
    local change = math.modf(penalty * alarm / 100)
    local permanent = false

    if offense.Kind == 'Assault' then
        permanent = victim and not pursue
        if alarm >= 100 or (victim and not guard) then
            change = math.modf(penalty)
        elseif not victim and not hostile then
            change = 0
        end
    elseif offense.Kind == 'Murder' then
        change = 0
    end

    if change ~= 0 then
        local temporary = disposition[npc.Id] or 0
        local current = self.Disposition.GetDerived(actor, npc, settings, temporary)
        local applied = math.clamp(change, -current, 100 - current)

        if permanent then
            local base = self.Disposition.GetBase(actor, npc)
            actor.Inventory:SetAttribute('Disposition:' .. npc.Id, base + applied)
        else
            disposition[npc.Id] = temporary + applied
        end
    end

    if pursue then
        self:StartPursuit(npc, actor)
    elseif hostile then
        self.Combat:Engage(npc, actor)
    end
end

function Crime:UseBed(actor, bed)
    local owner = ownership:GetOwner(actor, bed)

    if owner then
        return not self:ReportPropertyCrime(actor, self:FindOwner(actor, owner), owner, 0, true)
    end

    return true
end

function Crime:ReportPropertyCrime(actor, victim, owner, value, sleeping)
    local settings = self.Settings

    return self:Report(actor, {
        Kind = if sleeping then 'Trespass' else 'Theft',
        Victim = victim,
        Faction = owner:match('^Faction:(.+)'),
        Fine = if sleeping then settings.icrimetresspass or 5
            else math.max(1, math.floor(value * (settings.fcrimestealing or 1))),
        Disposition = if sleeping then settings.idisptresspass or -5 else (settings.fdispstealing or -0.5) * value,
        Fight = if sleeping then settings.ifighttrespass or 5 else (settings.ffightstealing or 1) * value,
    })
end

function Crime:ReportAssault(actor, victim)
    if self.Pursuits[victim] or victim:GetAttribute('InCombat') or victim:GetAttribute('Werewolf')
        or (victim:GetAttribute('Vampirism') or 0) > 0
        or self:ShouldAttack(actor, victim, Native.Stats(victim), nil, Native.Global(actor, 'pcknownwerewolf')) then
        return
    end

    victim:SetAttribute('AssaultedBy', self.Combat.Native.Identity(actor))
    self:Report(actor, {
        Kind = 'Assault',
        Victim = victim,
        Fine = self.Settings.icrimeattack or 40,
        Disposition = self.Settings.idispattackmod or -50,
        VictimDisposition = self.Settings.fdispattacking or -10,
        Fight = self.Settings.ifightattacking or 50,
        VictimFight = self.Settings.ifightattack or 100,
    })
end

function Crime:ReportMurder(actor, victim)
    self:Report(actor, {
        Kind = 'Murder',
        Victim = victim,
        Fine = self.Settings.icrimekilling or 1000,
        Disposition = self.Settings.idispkilling or -50,
        Fight = self.Settings.ifightkilling or 50,
    })
end

function Crime:ReportUnlock(actor, target)
    if actor.ClassName ~= 'Actor' then
        return
    end

    for _, witness in self.Combat.Actors do
        if witness ~= target and witness:IsA('NPC') and not witness:GetAttribute('Dead')
            and self.Combat:InRange(witness, actor, 1024)
            and self.Combat.Detection:IsAware(witness, actor, self.Combat.Distance(witness, actor)) then
            self:SetBounty(actor, (actor:GetAttribute('Bounty') or 0) + (self.Settings.icrimeattack or 40))
            return
        end
    end
end

function Crime:Report(actor, offense)
    if not self.Combat then
        return
    end

    self.Combat:Initialize(actor)
    local victim = offense.Victim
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

        local alarm = npc:GetAttribute('Alarm') or Native.Stats(npc).Alarm or 0
        table.insert(neighbors, {NPC = npc, Distance = distance, Alarm = alarm})
        reported = reported or alarm >= 100

        -- An assault alerts its victim even from behind. Nearby witnesses can hear a killing.
        if offense.Kind == 'Murder' or (offense.Kind == 'Assault' and npc == victim)
            or self.Combat.Detection:CanSee(npc, actor, distance) then
            seen = true
            if offense.Kind == 'Theft' then
                self.Combat.Native.Say(npc, actor, 'thief')
            end
        end
    end

    if not seen then
        return
    end

    -- A witness raises the alarm. A different nearby NPC can report it.
    local disposition = Native.Load(actor, 'CrimeDisposition')
    for _, entry in neighbors do
        self:React(actor, entry, offense, disposition)
    end

    Native.Save(actor, 'CrimeDisposition', disposition, true)
    if not reported then
        return true
    end

    self:SetBounty(actor, (actor:GetAttribute('Bounty') or 0) + offense.Fine)

    local faction = if victim and victim.Morrowind then victim.Morrowind.FactionId else offense.Faction
    if faction and ownership:GetFactionRank(actor, faction) then
        self:SetExpelled(actor, faction, true)
    end

    return true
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

local function CountGold(actor)
    local gold = 0
    for _, item in actor.Inventory:GetItems() do
        if RecordId(item) == 'gold_001' then
            gold += item.Count
        end
    end

    return gold
end

function Crime:PrepareDialogue(actor)
    if not self.ScriptService then
        return
    end

    local gold = CountGold(actor)
    local bounty = actor:GetAttribute('Bounty') or 0
    local minimum = if bounty > 0 then 1 else 0
    local turnIn = math.max(minimum, math.floor(bounty * (self.Settings.fcrimegoldturninmult or 1)))
    local discount = math.max(minimum, math.floor(bounty * (self.Settings.fcrimegolddiscountmult or 1)))

    self.ScriptService:SetCharacterGlobal(actor, 'CrimeGoldTurnIn', turnIn)
    self.ScriptService:SetCharacterGlobal(actor, 'CrimeGoldDiscount', discount)
    self.ScriptService:SetCharacterGlobal(actor, 'PCHasCrimeGold', if gold >= bounty then 1 else 0)
    self.ScriptService:SetCharacterGlobal(actor, 'PCHasTurnIn', if gold >= turnIn then 1 else 0)
    self.ScriptService:SetCharacterGlobal(actor, 'PCHasGoldDiscount', if gold >= discount then 1 else 0)

    return gold >= bounty, gold >= turnIn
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
        self:ReportPropertyCrime(actor, merchant, owner, Native.Value(item))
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
    self.FineOffers[actor] = nil
    self:SetBounty(actor, 0)
    Native.Save(actor, 'CrimeDisposition', nil, true)

    local identity = self.Combat.Native.Identity(actor)
    for _, npc in self.Combat.Actors do
        if npc.IsValid and npc:GetAttribute('AlarmedBy') == actor.Id then
            npc:SetAttribute('AlarmedBy', nil)
        end

        if npc.IsValid and npc:GetAttribute('AssaultedBy') == identity then
            npc:SetAttribute('AssaultedBy', nil)
            npc:SetAttribute('Attacked', nil)
        end

        -- Victims can retaliate directly, without going through the alarm response.
        if npc.IsValid and npc:IsA('NPC') then
            if self.Combat.Engaged[npc] == actor then
                npc:SetAttribute('Attacked', nil)
            end

            self.Combat:Disengage(npc, actor)
            self.Combat:Disengage(actor, npc)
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
            self.Combat:Engage(pursuer, actor)
        end
    end
end

function Crime:Arrest(actor, guard, choice)
    local bounty = actor:GetAttribute('Bounty')
    local offer = self.FineOffers[actor]
    local action = offer and offer[choice]

    if action == 'Jail' then
        if self:GoToJail(actor) then
            return nil
        end
    elseif action == 'Resist' then
        self.FineOffers[actor] = nil
        self:StartCombat(guard, actor)

        return nil
    elseif action == 'Pay' and self:Settle(actor, bounty, 0) then
        return nil
    end

    if CountGold(actor) >= bounty then
        self.FineOffers[actor] = {'Pay', 'Jail', 'Resist'}
        return 'You have committed a crime.', {string.format('Pay fine (%d gold)', bounty), 'Go to jail', 'Resist arrest'}
    end

    self.FineOffers[actor] = {'Jail', 'Resist'}
    return 'You do not have enough gold.', {'Go to jail', 'Resist arrest'}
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
    return ownership:WouldSteal(actor, item, holder)
end

function Public.IsExpelled(actor, faction)
    return ownership:IsExpelled(actor, faction)
end

function Public.GetFactionRank(actor, faction)
    return ownership:GetFactionRank(actor, faction)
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
