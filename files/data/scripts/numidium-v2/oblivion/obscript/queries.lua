-- Both the C++ VM and record conditions supply references as {Id, Form}.
-- Keep the subject distinct from the player whose journal is being queried.
local Queries = {}
local function Register(id, name, handler)
    Queries[id] = {Name = name, Run = handler}
end

-- These queries can run on an uninstantiated receiver. Do not request a live handle first.
local function Spatial(id, name, handler)
    Register(id, name, handler)
    Queries[id].Spatial = true
end

local function Base(ref)
    return ref and (ref.Record or (ref.Object and ref.Object.Record))
end

local function Actor(vm, ref)
    if not ref or ref.Object or ref.Record then
        return ref
    end

    local snapshot = vm:Snapshot(ref)
    if snapshot and snapshot.Dead ~= nil then
        return {Record = vm.Records:GetRecord(snapshot.RecordId), Snapshot = snapshot}
    end
    return ref
end

local function Attribute(ref, key)
    if ref and ref.Object then
        return ref.Object:GetAttribute(key)
    end
    return nil
end

local function Flag(key)
    return function(_, ref)
        if ref.Object then
            return Attribute(ref, key) == true
        end
    end
end

local function Race(ref)
    local record = Base(ref)
    return Appearance.RaceId(Attribute(ref, 'Race')) or (record and record.RaceId)
end

local function Sex(ref)
    local sex = Attribute(ref, 'Sex')
    if sex then
        return if sex == 'Female' then 1 else 0
    end
    local record = Base(ref)
    if record then
        return if record.IsFemale then 1 else 0
    end
end

local function Rank(ref, id)
    if not ref then
        return nil
    end
    local rank = Attribute(ref, 'FactionRank:' .. id)
    if rank ~= nil then
        return rank
    end
    local record = Base(ref)
    for _, membership in (record and record.Factions or {}) do
        if membership.Id == id then
            return membership.Rank
        end
    end
    return -1
end

local function Player(vm)
    return {Object = vm.Player, Form = 0x14, Id = 'player'}
end

local function Journal(vm, id)
    local quest = vm.Quests[id]
    if vm.Player and vm.Pages then
        local record = vm.Records:GetRecord(id)
        if record and record.EditorId then
            local page = vm.Pages:Get('CharacterWorld', vm.Player, 'Quests', record.EditorId)
            if page then
                return page
            end
        end
    end
    return quest
end

local function InCell(vm, ref, cell)
    local source = vm:Snapshot(ref)
    local record = vm.Records:GetRecord(cell.Id)
    if source and record then
        return source.CellId == 'cell:' .. (record.EditorId or cell.Id) or source.CellId == 'cell:' .. cell.Id
    end
end

local function Talked(vm, ref)
    if ref and vm.Player then
        return vm.Pages:Get('CharacterWorld', vm.Player, 'OBTalked', ref.Id) == true
    end
end

local calendar = {gamehour = 'Hour', gameday = 'Day', gamemonth = 'Month', gameyear = 'Year',
    gamedayspassed = 'DaysPassed', timescale = 'TimeScale'}
local function Global(vm, _, key)
    local record = vm.Records:GetRecord(key.Id)
    if record then
        local field = calendar[string.lower(record.EditorId or '')]
        if field then
            local value = vm.Clock:GetAttribute(field)
            return if field == 'Month' then value - 1 else value
        end
        return vm.Pages:Get('World', nil, 'OBGlobals', key.Id) or record.Value
    end
end

Spatial(1, 'GetDistance', function(vm, ref, other)
    local a, b = vm:Snapshot(ref), vm:Snapshot(other)
    if not a or not b then
        return nil, if not a then 'missing source' else 'missing destination'
    end
    -- Interiors have unrelated origins. Keep proximity checks false across spaces.
    return if a.SpaceId == b.SpaceId then (a.Position - b.Position).Magnitude else 3.4028234663852886e38
end)
Register(5, 'GetLocked', Flag('Locked'))
Register(12, 'GetSecondsPassed', function(vm) return vm.Delta end)
local actorValues = {
    [0] = 'Strength', 'Intelligence', 'Willpower', 'Agility', 'Speed', 'Endurance', 'Personality', 'Luck',
    'Health', 'Magicka', 'Fatigue', 'Encumbrance',
}
local function ActorValueName(index)
    return if index >= 12 then Skills.Names[index - 11] else actorValues[index]
end
Register(14, 'GetActorValue', function(vm, ref, index)
    local name = ActorValueName(index)
    if name and not ref.Object then
        local actor = Actor(vm, ref)
        if name == 'Health' and actor.Snapshot then
            if actor.Snapshot.Dead then
                return 0
            end
            return actor.Snapshot.Health or (actor.Record and actor.Record.BaseHealth)
        end
        return actor.Record and actor.Record[name]
    end
    if name and ref.Object then
        if index >= 12 then
            return Skills.GetLevel(ref.Object, name)
        elseif name == 'Encumbrance' and ref.Object.Inventory then
            return ref.Object.Inventory.TotalWeight
        end
        return Attribute(ref, name) or (Base(ref) and Base(ref)[name])
    end
end)
Register(18, 'GetCurrentTime', function(vm) return vm.Clock:GetAttribute('Hour') end)
Spatial(32, 'GetInSameCell', function(vm, ref, other)
    local a, b = vm:Snapshot(ref), vm:Snapshot(other)
    return a and b and a.CellId == b.CellId
end)
Spatial(35, 'GetDisabled', function(vm, ref)
    local source = vm:Snapshot(ref)
    return source and source.Disabled
end)
Register(36, 'MenuMode', function(vm, _, menu)
    return vm.Menu ~= nil and (not menu or menu == 0 or menu == vm.Menu)
end)
Register(42, 'SameFaction', function(vm, ref, other)
    local target = Actor(vm, vm:Resolve(other.Form) or other)
    ref = Actor(vm, ref)
    local record = Base(ref)
    if Base(target) and record then
        for _, membership in record.Factions or {} do
            if Rank(ref, membership.Id) >= 0 and Rank(target, membership.Id) >= 0 then
                return true
            end
        end
        return false
    end
end)
Register(43, 'SameRace', function(vm, ref, other)
    local race = Race(Actor(vm, vm:Resolve(other.Form) or other))
    local own = Race(Actor(vm, ref))
    return race and own and own == race
end)
Register(44, 'SameSex', function(vm, ref, other)
    local sex = Sex(Actor(vm, vm:Resolve(other.Form) or other))
    local own = Sex(Actor(vm, ref))
    return sex and own and own == sex
end)
Spatial(46, 'GetDead', function(vm, ref)
    local snapshot = vm:Snapshot(ref)
    return snapshot and snapshot.Dead
end)
Register(47, 'GetItemCount', function(vm, ref, item)
    local count = 0
    if ref.Object and ref.Object.Inventory then
        if not ref.Object.Inventory.IsResolved then
            vm.Inventory:Resolve(ref.Object.Inventory)
        end
        for _, stack in ref.Object.Inventory:GetItems() do
            if stack.Record.RecordId == item.Id then
                count += stack.Count
            end
        end
    else
        -- An unvisited reference has no live inventory. Read authored contents without
        -- spawning its cell or rolling a leveled list as a side effect of a condition.
        local record = Base(ref)
        if not record then
            local snapshot = vm:Snapshot(ref)
            record = snapshot and vm.Records:GetRecord(snapshot.RecordId)
        end
        if not record or not record.Contents then
            return nil
        end
        for _, stack in record.Contents do
            if stack.RecordId == item.Id then
                count += math.abs(stack.Count)
            end
        end
    end
    return count
end)
Register(50, 'GetTalkedToPC', Talked)
Register(53, 'GetScriptVariable', function(vm, _, ref, slot) return vm:Read(ref, slot) end)
Register(56, 'GetQuestRunning', function(vm, _, key)
    local record = vm.Records:GetRecord(key.Id)
    return record and vm:IsRunning(record)
end)
Register(58, 'GetStage', function(vm, _, key)
    local quest = Journal(vm, key.Id)
    return if quest then quest.Stage or 0 else vm.Pages:Get('World', nil, 'OBStages', key.Id) or 0
end)
Register(59, 'GetStageDone', function(vm, _, key, stage)
    local quest = Journal(vm, key.Id)
    local history = if quest then quest.Done or {} else vm.Pages:Get('World', nil, 'OBStageHistory', key.Id) or {}
    return (quest and quest.Stage == stage) or history[tostring(stage)] == true
end)
Register(60, 'GetFactionRankDifference', function(vm, ref, key, other)
    local target = if other and other.Form ~= 0 then Actor(vm, vm:Resolve(other.Form) or other) else Player(vm)
    local rank = Rank(target, key.Id)
    return rank and Rank(Actor(vm, ref), key.Id) - rank
end)
Register(64, 'GetIsCreature', function(vm, ref)
    local record = Base(Actor(vm, ref))
    return record and record:IsA('TES4CreatureRecord')
end)
Register(65, 'GetLockLevel', function(_, ref) return Attribute(ref, 'LockLevel') or 0 end)
Spatial(67, 'GetInCell', InCell)
Register(68, 'GetIsClass', function(vm, ref, key)
    ref = Actor(vm, ref)
    local record = Base(ref)
    return (Attribute(ref, 'ClassId') or (record and record.ClassId)) == key.Id
end)
Register(69, 'GetIsRace', function(vm, ref, key)
    ref = Actor(vm, ref)
    local race = Race(ref)
    return race and race == key.Id
end)
Register(70, 'GetIsSex', function(vm, ref, sex)
    ref = Actor(vm, ref)
    local actual = Sex(ref)
    return actual and actual == sex
end)
Register(71, 'GetInFaction', function(vm, ref, key) return Rank(Actor(vm, ref), key.Id) >= 0 end)
Spatial(72, 'GetIsID', function(vm, ref, key)
    local record = Base(ref) or vm:Snapshot(ref)
    return record and record.RecordId == key.Id
end)
Register(73, 'GetFactionRank', function(vm, ref, key) return Rank(Actor(vm, ref), key.Id) end)
Register(74, 'GetGlobalValue', Global)
Register(76, 'GetDisposition', function(vm, ref, other)
    if not other or other.Form == 0 then
        other = Player(vm)
    end
    local record = Base(ref)
    -- Neutral fallback until the actor system supplies derived disposition.
    local base = Attribute(ref, 'Disposition') or (record and 50)
    if base then
        local modifier = Attribute(ref, 'Disposition:' .. other.Id) or 0
        if other.Form == 0x14 and vm.Player then
            modifier += vm.Pages:Get('CharacterWorld', vm.Player, 'OBDisposition', ref.Id) or 0
        elseif other.Id and ref.Id then
            modifier += vm.Pages:Get('World', nil, 'OBDisposition', ref.Id .. '/' .. other.Id) or 0
        end
        return math.clamp(base + modifier, 0, 100)
    end
end)
Register(77, 'GetRandomPercent', function() return math.random(0, 99) end)
Register(79, 'GetQuestVariable', function(vm, _, key, slot) return vm:Read(vm.Quests[key.Id] or key, slot) end)
Register(80, 'GetLevel', function(vm, ref)
    local record = Base(ref)
    local level = Attribute(ref, 'Level')
    if not level and record and record.LevelOffset then
        level = math.max(record.MinLevel, record.Level + (Attribute(Player(vm), 'Level') or 1))
        if record.MaxLevel > 0 then
            level = math.min(level, record.MaxLevel)
        end
    end
    return level or (record and record.Level)
end)
Register(84, 'GetDeadCount', function(vm, _, key)
    return vm.Pages:Get('World', nil, 'OBDeathCounts', key.Id) or 0
end)
Register(91, 'GetIsAlerted', Flag('Alerted'))
Register(98, 'GetPlayerControlsDisabled', function(vm)
    return Attribute(Player(vm), 'PlayerControlsDisabled') == true
end)
Register(101, 'IsWeaponOut', function(_, ref) return Attribute(ref, 'Stance') == 'Weapon' end)
Register(107, 'GetKnockedState', Flag('KnockedDown'))
Register(110, 'GetCurrentAIPackage', function(_, ref) return if ref.Package then ref.Package.PackageType else -1 end)
Register(125, 'IsGuard', function(vm, ref)
    local record = Base(ref)
    local class = record and record.ClassId and vm.Records:GetRecord(record.ClassId)
    return Attribute(ref, 'Guard') == true or (class ~= nil and string.lower(class.EditorId or '') == 'guard')
end)
Register(128, 'GetFatiguePercentage', function(_, ref)
    local maximum = Attribute(ref, 'MaxFatigue')
    if maximum and maximum > 0 then
        return (Attribute(ref, 'Fatigue') or maximum) / maximum
    end
end)
Register(136, 'GetIsReference', function(_, ref, other) return ref.Form == other.Form end)
Register(157, 'GetOpenState', function(_, ref)
    local object = ref.Object
    if object then
        return if object.IsOpen then (if object.IsMoving then 2 else 1) elseif object.IsMoving then 4 else 3
    end
end)
Register(161, 'GetIsCurrentPackage', function(_, ref, key)
    return ref.Package ~= nil and ref.Package.RecordId == key.Id
end)
Register(170, 'GetDayOfWeek', function(vm) return (vm.Clock:GetAttribute('DaysPassed') - 1) % 7 end)
Register(182, 'GetEquipped', function(_, ref, key)
    if ref.Object and ref.Object.Equipment then
        for _, record in ref.Object.Equipment:GetRecords() do
            if record.RecordId == key.Id then
                return true
            end
        end
        return false
    end
end)
Register(185, 'IsSwimming', Flag('Swimming'))
Register(172, 'GetTalkedToPCParam', function(vm, _, other) return Talked(vm, vm:Resolve(other.Form)) end)
Spatial(230, 'GetInCellParam', function(vm, _, cell, other) return InCell(vm, other, cell) end)
Register(254, 'GetIsPlayableRace', function(vm, ref)
    local id = Race(ref)
    local race = id and vm.Records:GetRecord(id)
    return race and bit32.band(race.RaceFlags, 1) ~= 0
end)
Register(277, 'GetBaseActorValue', function(_, ref, index)
    local name = ActorValueName(index)
    if name and ref.Object then
        if index >= 12 then
            return Skills.GetBaseLevel(ref.Object, name)
        elseif name == 'Encumbrance' and ref.Object.Inventory then
            return ref.Object.Inventory.Capacity
        end
        return Attribute(ref, 'Max' .. name) or (Base(ref) and Base(ref)[name])
    end
end)
Register(286, 'IsSneaking', Flag('Sneaking'))
Register(287, 'IsRunning', Flag('Running'))
Register(354, 'IsEssential', function(vm, ref)
    ref = Actor(vm, ref)
    local record = Base(ref)
    if record then
        local override = vm.Pages:Get('World', nil, 'OBEssential', record.RecordId)
        return if override == nil then record.Essential else override
    end
end)
Register(289, 'IsInCombat', Flag('InCombat'))
Spatial(300, 'IsInInterior', function(vm, ref)
    local source = vm:Snapshot(ref)
    return source and source.CellId == source.SpaceId
end)
-- TES4's IsXbox tests the platform, independent of controller bindings.
Register(309, 'IsXBox', function() return false end)
Spatial(310, 'GetInWorldspace', function(vm, ref, world)
    local source = vm:Snapshot(ref)
    return source and source.SpaceId == 'world:' .. world.Id
end)
Register(65, 'GetLockLevel', function(_, ref)
    if ref.Object then
        return Attribute(ref, 'LockLevel') or 0
    end
end)
Register(237, 'GetIsGhost', Flag('Ghost'))
Register(242, 'GetUnconscious', Flag('Unconscious'))
Register(338, 'GetIgnoreFriendlyHits', Flag('IgnoreFriendlyHits'))
Register(353, 'IsActor', function(_, ref)
    if ref.Object then
        return ref.Object:IsA('Actor')
    end
end)
Register(365, 'GetPlayerInSEWorld', function(vm)
    if vm.Player then
        return vm.Pages:Get('CharacterWorld', vm.Player, 'OBPlayer', 'InSEWorld') == true
    end
end)

for id, source in {[129] = 68, [130] = 69, [131] = 70, [132] = 71} do
    Register(id, 'GetPC' .. Queries[source].Name:sub(4), function(vm, _, key)
        return Queries[source].Run(vm, Player(vm), key)
    end)
end
for id, source in {[133] = 42, [134] = 43, [135] = 44} do
    Register(id, Queries[source].Name .. 'AsPC', function(vm, ref)
        return Queries[source].Run(vm, ref, Player(vm))
    end)
end

return table.freeze(Queries)
