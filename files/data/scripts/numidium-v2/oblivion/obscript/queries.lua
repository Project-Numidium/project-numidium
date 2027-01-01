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

local function Flag(key, component)
    return function(_, ref)
        if ref.Object then
            local source = if component then ref.Object[component] else ref.Object
            return source ~= nil and source[key] == true
        end
    end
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
local function ActorValue(vm, ref, index, base)
    local actor = vm.Actors:Resolve(ref)
    local name = ActorValueName(index)
    if actor and name then
        if index >= 12 then
            return if base then actor.Skills:GetBaseLevel(name) else actor.Skills:GetLevel(name)
        end
        return actor.Attributes:Get(name, base)
    end
end

Register(14, 'GetActorValue', function(vm, ref, index) return ActorValue(vm, ref, index, false) end)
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
    local actor, target = vm.Actors:Resolve(ref), vm.Actors:Resolve(other)
    return actor and target and actor.Factions:SharesWith(target)
end)
Register(43, 'SameRace', function(vm, ref, other)
    local actor, target = vm.Actors:Resolve(ref), vm.Actors:Resolve(other)
    local race = actor and actor.Attributes:Race()
    return race and target and race == target.Attributes:Race()
end)
Register(44, 'SameSex', function(vm, ref, other)
    local actor, target = vm.Actors:Resolve(ref), vm.Actors:Resolve(other)
    local sex = actor and actor.Attributes:Sex()
    return sex and target and sex == target.Attributes:Sex()
end)
Spatial(46, 'GetDead', function(vm, ref)
    return ActorLife.ReadDead(vm.Actors, ref)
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
    local actor = vm.Actors:Resolve(ref)
    local target = vm.Actors:Resolve(if other and other.Form ~= 0 then other else Player(vm))
    return actor and target and actor.Factions:GetRank(key.Id) - target.Factions:GetRank(key.Id)
end)
Register(64, 'GetIsCreature', function(vm, ref)
    local actor = vm.Actors:Resolve(ref)
    return actor and actor.Record and actor.Record:IsA('TES4CreatureRecord')
end)
Spatial(67, 'GetInCell', InCell)
Register(68, 'GetIsClass', function(vm, ref, key)
    local actor = vm.Actors:Resolve(ref)
    return actor and actor.Attributes:Get('ClassId') == key.Id
end)
Register(69, 'GetIsRace', function(vm, ref, key)
    local actor = vm.Actors:Resolve(ref)
    local race = actor and actor.Attributes:Race()
    return race and race == key.Id
end)
Register(70, 'GetIsSex', function(vm, ref, sex)
    local actor = vm.Actors:Resolve(ref)
    local actual = actor and actor.Attributes:Sex()
    return actual and actual == sex
end)
Register(71, 'GetInFaction', function(vm, ref, key)
    local actor = vm.Actors:Resolve(ref)
    return actor and actor.Factions:GetRank(key.Id) >= 0
end)
Spatial(72, 'GetIsID', function(vm, ref, key)
    local record = Base(ref) or vm:Snapshot(ref)
    return record and record.RecordId == key.Id
end)
Register(73, 'GetFactionRank', function(vm, ref, key)
    local actor = vm.Actors:Resolve(ref)
    return actor and actor.Factions:GetRank(key.Id)
end)
Register(74, 'GetGlobalValue', Global)
Register(76, 'GetDisposition', function(vm, ref, other)
    if not other or other.Form == 0 then
        other = Player(vm)
    end
    local actor = vm.Actors:Resolve(ref)
    if actor and actor.Id and other.Id then
        return actor.Factions:GetDisposition(other)
    end
end)
Register(77, 'GetRandomPercent', function() return math.random(0, 99) end)
Register(79, 'GetQuestVariable', function(vm, _, key, slot) return vm:Read(vm.Quests[key.Id] or key, slot) end)
Register(80, 'GetLevel', function(vm, ref)
    local actor = vm.Actors:Resolve(ref)
    return actor and actor.Attributes:Level(vm.Player)
end)
Register(84, 'GetDeadCount', function(vm, _, key)
    return ActorLife.DeathCount(vm.Actors, key.Id)
end)
Register(91, 'GetIsAlerted', Flag('IsAlerted', 'AI'))
Register(98, 'GetPlayerControlsDisabled', function(vm)
    return vm.Player ~= nil and vm.Player.ControlsDisabled
end)
Register(101, 'IsWeaponOut', function(_, ref)
    return ref.Object ~= nil and ref.Object.Movement ~= nil and ref.Object.Movement.Stance == 'Weapon'
end)
Register(107, 'GetKnockedState', Flag('IsKnockedDown', 'Life'))
Register(110, 'GetCurrentAIPackage', function(vm, ref)
    local actor = vm.Actors:Resolve(ref)
    return if actor and actor.AI.Package then actor.AI.Package.PackageType else -1
end)
Register(125, 'IsGuard', function(vm, ref)
    local record = Base(ref)
    local class = record and record.ClassId and vm.Records:GetRecord(record.ClassId)
    return (ref.Object and ref.Object.AI and ref.Object.AI.IsGuard) == true
        or (class ~= nil and string.lower(class.EditorId or '') == 'guard')
end)
Register(128, 'GetFatiguePercentage', function(_, ref)
    local maximum = ref.Object and ref.Object.Life and ref.Object.Life.MaxFatigue
    if maximum and maximum > 0 then
        return (ref.Object.Life.Fatigue or maximum) / maximum
    end
end)
Register(136, 'GetIsReference', function(_, ref, other) return ref.Form == other.Form end)
Register(157, 'GetOpenState', function(_, ref)
    local object = ref.Object
    if object then
        return if object.IsOpen then (if object.IsMoving then 2 else 1) elseif object.IsMoving then 4 else 3
    end
end)
Register(161, 'GetIsCurrentPackage', function(vm, ref, key)
    local actor = vm.Actors:Resolve(ref)
    return actor ~= nil and actor.AI.Package ~= nil and actor.AI.Package.RecordId == key.Id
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
Register(185, 'IsSwimming', Flag('IsSwimming', 'Movement'))
Register(172, 'GetTalkedToPCParam', function(vm, _, other) return Talked(vm, vm:Resolve(other.Form)) end)
Spatial(203, 'GetDestroyed', function(vm, ref)
    return vm.Pages:Get('World', nil, 'OBDestroyed', ref.Id) == true
end)
Spatial(230, 'GetInCellParam', function(vm, _, cell, other) return InCell(vm, other, cell) end)
Register(254, 'GetIsPlayableRace', function(vm, ref)
    local actor = vm.Actors:Resolve(ref)
    local id = actor and actor.Attributes:Race()
    local race = id and vm.Records:GetRecord(id)
    return race and bit32.band(race.RaceFlags, 1) ~= 0
end)
Register(277, 'GetBaseActorValue', function(vm, ref, index) return ActorValue(vm, ref, index, true) end)
Register(286, 'IsSneaking', Flag('IsSneaking', 'Movement'))
Register(287, 'IsRunning', Flag('IsRunning', 'Movement'))
Register(354, 'IsEssential', function(vm, ref)
    local actor = vm.Actors:Resolve(ref)
    return actor and actor.Life:IsEssential()
end)
Register(289, 'IsInCombat', Flag('IsInCombat', 'Combat'))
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
        return ref.Object.LockLevel or 0
    end
end)
Register(237, 'GetIsGhost', Flag('IsGhost', 'Life'))
Register(242, 'GetUnconscious', Flag('IsUnconscious', 'AI'))
Register(338, 'GetIgnoreFriendlyHits', Flag('IgnoresFriendlyHits', 'Combat'))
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
