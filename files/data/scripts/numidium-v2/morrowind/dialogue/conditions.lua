local Native, Crime, Records, CellNames, State = ...

local Conditions = {}
Conditions.__index = Conditions
Conditions.State = State

function Conditions.Resolve(reference)
    return if type(reference) == 'string' then Records.DialogueInfos:Get(reference) else reference
end

local function Key(value)
    return string.lower(value or '')
end

local function StartsWith(name, prefix)
    return string.sub(Key(name), 1, #prefix) == Key(prefix)
end

local function DisplayName(actor)
    return CellNames.GetDisplayName(actor.Parent and actor.Parent.Id, Records, Native.Wilderness or '')
end

function Conditions.new(actor, speaker)
    local self = setmetatable({}, Conditions)
    local data = speaker.Morrowind

    self.Actor = actor
    self.Speaker = speaker
    self.SpeakerId = Key(Native.RecordId(speaker))
    self.Creature = speaker:IsA('Creature')
    self.Race = Key(data.RaceId)
    self.Class = Key(data.ClassId)
    self.Faction = Key(data.FactionId)
    self.Rank = data.FactionRank or -1
    self.Ranks = Native.Load(actor, 'FactionRanks')
    self.SpeakerStats = Native.Stats(speaker)
    self.Female = self.SpeakerStats.Female == true
    self.Cell = DisplayName(actor)
    self.Values = {}

    return self
end

function Conditions:MatchesSpeaker(info)
    if info.ActorId ~= '' and Key(info.ActorId) ~= self.SpeakerId then
        return false
    end

    if self.Creature then
        return info.ActorId ~= ''
    end

    if info.RaceId ~= '' and Key(info.RaceId) ~= self.Race then
        return false
    end

    if info.ClassId ~= '' and Key(info.ClassId) ~= self.Class then
        return false
    end

    if info.FactionLess then
        if self.Faction ~= '' then
            return false
        end
    elseif info.FactionId ~= '' and Key(info.FactionId) ~= self.Faction then
        return false
    end

    return self.Rank >= info.Rank and (info.Gender == -1 or self.Female == (info.Gender == 1))
end

function Conditions:MatchesPlayer(info)
    if info.PlayerFactionId ~= '' or info.PlayerRank ~= -1 then
        local faction = if info.PlayerFactionId == '' then self.Faction else Key(info.PlayerFactionId)
        local rank = self.Ranks[faction]

        if not rank or rank < info.PlayerRank then
            return false
        end
    end

    return info.Cell == '' or StartsWith(self.Cell, info.Cell)
end

function Conditions:MeetsDisposition(info)
    if self.Creature or info.Disposition == 0 then
        return true
    end

    if self.ServiceRefusal then
        return self.Disposition < info.Disposition
    end

    return self.Disposition >= info.Disposition
end

function Conditions:FactionReaction(extreme)
    if self.Faction == '' then
        return 0
    end

    local faction = Records.Factions:Get(self.Faction)
    local changes = Native.Load(Native.Clock, 'FactionReaction/' .. self.Faction)
    local result = 0

    for id in self.Ranks do
        result = extreme(result, State.Reaction(faction, id, changes))
    end

    return result
end

local function Stat(stats, id, field)
    local stat = stats[id]
    return if stat then math.floor(stat[field] or 0) else 0
end

local function Qualified(stats, faction, rank)
    for index, id in faction.Attributes do
        if id ~= '' and Stat(stats.Attributes, id, 'Base') < rank['Attribute' .. index] then
            return false
        end
    end

    local skills = {}

    for _, id in faction.Skills do
        if id ~= '' then
            table.insert(skills, Stat(stats.Skills, id, 'Base'))
        end
    end

    table.sort(skills)

    for i = 1, math.min(#skills, 3) do
        local required = if i == 1 then rank.PrimarySkill else rank.FavouredSkill

        if skills[#skills - i + 1] < required then
            return false
        end
    end

    return true
end

function Conditions:RankRequirement()
    local current = self.Ranks[self.Faction] or -1

    if self.Faction == '' or current >= 9 then
        return 0
    end

    local faction = Records.Factions:Get(self.Faction)
    local nextRank = faction and faction.RankRequirements[current + 2]

    if not nextRank or not self.Actor.Morrowind then
        return 0
    end

    local reputation = Native.Load(self.Actor, 'FactionReputation')[self.Faction] or 0
    local result = if Qualified(self.Actor.Morrowind.Stats, faction, nextRank) then 1 else 0

    return if reputation >= nextRank.Reputation then result + 2 else result
end

function Conditions:HasDisease(kind)
    for _, id in Native.Spellbook(self.Actor) do
        local spell = Records.Spells:Get(id)

        if spell and spell.Type == kind then
            return true
        end
    end

    return false
end

function Conditions:HasEffect(name)
    if (self.Actor:GetAttribute(name) or 0) > 0 then
        return true
    end

    for _, id in Native.Spellbook(self.Actor) do
        local spell = Records.Spells:Get(id)

        if spell and (spell.Type == 1 or spell.Type == 2 or spell.Type == 3 or spell.Type == 5) then
            for _, effect in spell.Effects do
                if Key(effect.EffectId) == Key(name) then
                    return true
                end
            end
        end
    end

    return false
end

function Conditions:ItemCount(id)
    if not self.Items then
        self.Items = {}

        for _, item in self.Actor.Inventory:GetItems() do
            local key = Key(Native.RecordId(item))
            self.Items[key] = (self.Items[key] or 0) + item.Count
        end
    end

    return self.Items[id] or 0
end

function Conditions:ClothingValue()
    local total = 0

    for _, item in self.Actor.Inventory:GetItems() do
        local slot = item.EquippedSlot

        if slot and slot ~= 'CarriedLeft' and slot ~= 'CarriedRight' and slot ~= 'Ammunition' and item.Record then
            total += item.Record.Value
        end
    end

    return total
end

function Conditions:Weather()
    local cell = self.Actor.Parent

    if not cell then
        return nil
    end

    local id = cell.Id:gsub('^cell:', '')
    local record = Records.Cells:Get(id)

    if record and record.IsInterior and not record.IsQuasiExterior then
        return nil
    end

    return cell:GetAttribute('Weather') or (if record then 0 else nil)
end

function Conditions:CreatureTarget()
    local target = Crime.Combat and Crime.Combat.Engaged[self.Speaker]

    if not target or not target.IsValid then
        return 0
    end

    if target:GetAttribute('Werewolf') then
        return 2
    end

    return if target:IsA('Creature') then 1 else 0
end

function Conditions:ShouldAttack()
    local speaker = self.Speaker

    if speaker:GetAttribute('CombatTarget') == self.Actor.Id then
        return true
    end

    local calm = if self.Creature then 'CalmCreature' else 'CalmHumanoid'

    if (speaker:GetAttribute(calm) or 0) > 0 or self.SpeakerStats.Speed == 0 then
        return false
    end

    local settings = if Crime.Combat then Crime.Combat.Native.Settings else {}
    local distance = (self.Actor.Position - speaker.Position).Magnitude
    local disposition = if self.Creature then 50 else self.Disposition
    local bias = (settings.ifightdistancebase or 0) - (settings.ffightdistancemultiplier or 0) * distance
    local fight = speaker:GetAttribute('Fight') or self.SpeakerStats.Fight or 0

    bias += (50 - disposition) * (settings.ffightdispmult or 0)

    if not self.Creature and (self.Actor:GetAttribute('Werewolf') or (State.Bridge and State.Bridge.Global(self.Actor, 'pcknownwerewolf') or 0) ~= 0) then
        fight += settings.iwerewolffightmod or 0
    end

    return fight + math.modf(bias) >= 100
end

local function HealthPercent(actor)
    local maximum = actor:GetAttribute('MaxHealth') or 0

    if maximum <= 0 then
        return 0
    end

    return math.floor(100 * (actor:GetAttribute('Health') or 0) / maximum)
end

local playerStats = {}

for _, id in {'Strength', 'Intelligence', 'Willpower', 'Agility', 'Speed', 'Endurance', 'Personality', 'Luck'} do
    playerStats['Pc' .. id] = 'Attributes'
end

for _, id in {
    'Block', 'Armorer', 'MediumArmor', 'HeavyArmor', 'BluntWeapon', 'LongBlade', 'Axe', 'Spear', 'Athletics',
    'Enchant', 'Destruction', 'Alteration', 'Illusion', 'Conjuration', 'Mysticism', 'Restoration', 'Alchemy',
    'Unarmored', 'Security', 'Sneak', 'Acrobatics', 'LightArmor', 'ShortBlade', 'Marksman', 'Mercantile',
    'Speechcraft', 'HandToHand',
} do
    playerStats['Pc' .. id] = 'Skills'
end

function Conditions:Value(name)
    local actor, speaker = self.Actor, self.Speaker
    local group = playerStats[name]

    if group then
        return actor.Morrowind and Stat(actor.Morrowind.Stats[group], name:sub(3), 'Modified')
    elseif name == 'PcHealth' or name == 'PcMagicka' or name == 'PcFatigue' then
        return actor:GetAttribute(name:sub(3)) or 0
    elseif name == 'Fight' or name == 'Hello' or name == 'Alarm' or name == 'Flee' then
        return speaker:GetAttribute(name) or self.SpeakerStats[name] or 0
    elseif name == 'Level' then
        return speaker.Morrowind.Stats.Level or self.SpeakerStats.Level or 1
    elseif name == 'PcLevel' then
        return actor.Morrowind and actor.Morrowind.Stats.Level or 1
    elseif name == 'Health_Percent' then
        return HealthPercent(speaker)
    elseif name == 'PcHealthPercent' then
        return HealthPercent(actor)
    elseif name == 'Reputation' then
        return State.Reputation(speaker)
    elseif name == 'PcReputation' then
        return State.Reputation(actor)
    elseif name == 'PcCrimeLevel' then
        return actor:GetAttribute('Bounty') or 0
    elseif name == 'PcGender' then
        return if Native.Load(actor, 'MWProfile').Female then 1 else 0
    elseif name == 'PcClothingModifier' then
        return self:ClothingValue()
    elseif name == 'SameSex' then
        return not self.Creature and self.Female == (self:Value('PcGender') == 1)
    elseif name == 'SameRace' then
        return not self.Creature and self.Race == Key(actor:GetAttribute('Race') or (actor.Morrowind and actor.Morrowind.RaceId))
    elseif name == 'SameFaction' then
        return self.Ranks[self.Faction] ~= nil
    elseif name == 'PcExpelled' then
        return Native.Load(actor, 'Expelled')[self.Faction] == true
    elseif name == 'RankRequirement' then
        return self:RankRequirement()
    elseif name == 'FactionRankDifference' then
        return if self.Faction == '' then 0 else (self.Ranks[self.Faction] or -1) - self.Rank
    elseif name == 'FacReactionLowest' then
        return self:FactionReaction(math.min)
    elseif name == 'FacReactionHighest' then
        return self:FactionReaction(math.max)
    elseif name == 'PcCommonDisease' or name == 'PcBlightDisease' then
        return self:HasDisease(if name == 'PcBlightDisease' then 2 else 3)
    elseif name == 'PcCorprus' then
        return self:HasEffect('Corprus')
    elseif name == 'PcVampire' then
        return self:HasEffect('Vampirism')
    elseif name == 'PcWerewolfKills' then
        return Native.Load(actor, 'Werewolf').Kills or 0
    elseif name == 'Werewolf' then
        return speaker:GetAttribute('Werewolf') == true
    elseif name == 'Weather' then
        return self:Weather()
    elseif name == 'TalkedToPc' then
        return self.TalkedTo
    elseif name == 'Choice' then
        return self.Answer
    elseif name == 'CreatureTarget' then
        return self:CreatureTarget()
    elseif name == 'FriendHit' then
        return math.min(speaker:GetAttribute('FriendHit') or 0, 4)
    elseif name == 'Detected' then
        return Crime.Combat and Crime.Combat.Detection:IsAware(speaker, actor, Crime.Combat.Distance(speaker, actor))
    elseif name == 'Alarmed' then
        return speaker:GetAttribute('AlarmedBy') == actor.Id or speaker:GetAttribute('Pursuing') == actor.Id
    elseif name == 'Attacked' then
        return speaker:GetAttribute('Attacked') == true
    elseif name == 'ShouldAttack' then
        return self:ShouldAttack()
    end

    return nil
end

local function Compare(actual, condition)
    if actual == nil then
        return false
    end

    if type(actual) == 'boolean' then
        actual = if actual then 1 else 0
    end

    local comparison = condition.Comparison
    local expected = condition.Value

    if comparison == 0 then
        return actual == expected
    elseif comparison == 1 then
        return actual ~= expected
    elseif comparison == 2 then
        return actual > expected
    elseif comparison == 3 then
        return actual >= expected
    elseif comparison == 4 then
        return actual < expected
    elseif comparison == 5 then
        return actual <= expected
    end

    return false
end

function Conditions:Test(condition)
    local name = condition.Function
    local id = Key(condition.Variable)

    if name == 'Global' then
        if self.Roll and id == 'random100' then
            return Compare(self.Roll, condition)
        end

        local value = State.Bridge and State.Bridge.Global(self.Actor, id)
        return value == nil or Compare(value, condition)
    elseif name == 'Local' or name == 'NotLocal' then
        local value = State.ScriptService and State.ScriptService:GetObjectLocal(self.Actor, self.Speaker, id)
        local matched = Compare(value, condition)

        return if name == 'Local' then matched else not matched
    elseif name == 'Journal' then
        self.Journal = self.Journal or Native.Load(self.Actor, 'MWJournal')
        return Compare(self.Journal[id] or 0, condition)
    elseif name == 'Item' then
        return Compare(self:ItemCount(id), condition)
    elseif name == 'Dead' then
        self.Deaths = self.Deaths or Native.Load(Native.Clock, 'Deaths')
        return Compare(self.Deaths[id] or 0, condition)
    elseif name == 'NotId' then
        return self.SpeakerId ~= id
    elseif name == 'NotFaction' then
        return self.Faction ~= id
    elseif name == 'NotClass' then
        return self.Creature or self.Class ~= id
    elseif name == 'NotRace' then
        return self.Creature or self.Race ~= id
    elseif name == 'NotCell' then
        return not StartsWith(DisplayName(self.Speaker), id)
    end

    -- Reuse computed values (including the detection roll) only within this query.
    if self.Values[name] == nil then
        self.Values[name] = self:Value(name)
    end

    return Compare(self.Values[name], condition)
end

function Conditions:Matches(info)
    if not self:MatchesSpeaker(info) or not self:MatchesPlayer(info) then
        return false
    end

    if info.ResultScript ~= '' and not State.Bridge and not self.Roll then
        return false
    end

    if self.Roll then
        if info.Sound == '' then
            return false
        end
    elseif info.Response == '' or #info.Response > 2048 then
        return false
    end

    local conditions = info.Conditions

    for _, condition in conditions do
        if not self:Test(condition) then
            return false
        end
    end

    return true
end

return Conditions
