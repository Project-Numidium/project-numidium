-- Charactergen, through the Blades' arrival in the first ambush room.
-- Server actions use the authenticated sender. Never accept a stage or a target from a client.
local Advance, clock, Simulation, Services, Vector3, Move = ...
local Players = Services.PlayerService
local Pages = Services.PersistenceService
local Request = Services.ReplicationService:CreateEvent('Oblivion.Opening')
local QuestChanged = Services.ReplicationService:CreateEvent('Oblivion.QuestChanged')
FallDamage.Connect(Simulation, Services.RecordService)

-- Journal entries belong to this character in this world. Only server scripts advance them.
local function SetQuestStage(player, id, stage, completed)
    local actor = player.Actor
    local previous = Pages:Get('CharacterWorld', actor, 'Quests', id)

    if previous and (previous.Completed or (previous.Stage == stage and not completed)) then
        return
    end

    local status = if completed then 'completed' elseif previous then 'updated' else 'added'
    local entry = {
        Stage = stage, Completed = completed == true,
        Day = clock:GetAttribute('Day'), Month = clock:GetAttribute('Month'), Year = clock:GetAttribute('Year'),
    }

    Pages:Set('CharacterWorld', actor, 'Quests', id, entry)
    QuestChanged:FireClient(player, id, stage, status, entry.Day, entry.Month, entry.Year)
end

local prison = 'ImperialDungeon01'
local cellId = 'cell:' .. prison
local cast = {
    Renote = 0x32a15,
    Glenroy = 0x32a16,
    Baurus = 0x32a17,
    Emperor = 0x32a18,
}
local function Find(id)
    return Simulation:ResolvePlacement(tostring(id))
end

local function Inside(actor)
    return actor and actor.Parent and actor.Parent.Id == cellId
end

local function Stage()
    return clock:GetAttribute('Charactergen') or 5
end

local function SetStage(stage)
    clock:SetAttribute('Charactergen', stage, true)
    clock:SetAttribute('StageStarted', clock:GetAttribute('Seconds') or 0)
end

local function InitializeLoadout(actor, profile)
    local race = Services.RecordService:GetRecord(Appearance.RaceId(profile.Race))
    if race then
        local values = if profile.Sex == 'Female' then race.FemaleAttributes else race.MaleAttributes
        local strength, intelligence, willpower, agility, endurance = values[1], values[2], values[3], values[4], values[6]
        local bonus = if profile.Race == 'High Elf' then 100 elseif profile.Race == 'Breton' then 50 else 0
        local maxima = {
            Health = 2 * endurance,
            Magicka = 2 * intelligence + bonus,
            Fatigue = strength + willpower + agility + endurance,
        }

        for stat, base in maxima do
            local maximum = actor:GetAttribute('Max' .. stat) or base
            actor:SetAttribute('Max' .. stat, maximum, true)
            actor:SetAttribute(stat, actor:GetAttribute(stat) or maximum, true)
        end
    end

    local player = actor.Record
    if actor:GetAttribute('Acrobatics') == nil then
        local base = if player then player.Acrobatics else 5
        actor:SetAttribute('Acrobatics', base + (if race then race.AcrobaticsBonus else 0), true)
    end
    if actor:GetAttribute('SelectedSpellId') == nil and player and player.SpellIds then
        actor:SetAttribute('SelectedSpellId', player.SpellIds[1] or '', true)
    end
end

local function Apply(actor, profile)
    InitializeLoadout(actor, profile)
    actor:SetAttribute('CharacterName', profile.Name, true)
    actor:SetAttribute('Race', profile.Race, true)
    actor:SetAttribute('Sex', profile.Sex, true)
    if profile.Appearance then
        for key, value in profile.Appearance do
            actor:SetAttribute(key, value, true)
        end
    end
end

Players.PlayerAdded:Connect(function(player)
    local actor = player.Actor
    local profile = Pages:Get('Character', actor, 'Profile', 'Identity')

    if profile then
        Apply(actor, profile)
    elseif Inside(actor) then
        actor:SetAttribute('PlayerControlsDisabled', true, true)
        actor:SetAttribute('PlayerLookingDisabled', true, true)
    end
    actor:SetAttribute('Audience', Pages:Get('CharacterWorld', actor, 'Oblivion', 'Audience') or 0, true)
end)

local responses = {
    [0] = {Events = 0x53261, Identity = 0x2ad13, Prison = 0x2ad14},
    [0x53261] = {Identity = 0x2ad13, Prison = 0x2ad14},
    [0x2ad13] = {Events = 0x53261, Prison = 0x2ad14},
    [0x2ad14] = {Goodbye = 0x2ad1b},
    [0x2ad1b] = {Finish = 1},
}

local function Answer(actor, choice)
    local emperor = Find(cast.Emperor)
    if Stage() ~= 17 or not emperor or (actor.Position - emperor.Position).Magnitude > 280 then
        return
    end

    local options = responses[actor:GetAttribute('Audience') or 0]
    local answer = options and options[choice]

    if answer then
        Pages:Set('CharacterWorld', actor, 'Oblivion', 'Audience', answer)
        actor:SetAttribute('Audience', answer, true)
        if answer == 1 then
            SetStage(18)
        end
    end
end

Request.OnServerEvent:Connect(function(player, action, name, race, sex, payload)
    local actor = player.Actor

    if not Inside(actor) or type(name) ~= 'string' then
        return
    end
    if actor:GetAttribute('CharacterName') then
        if action == 'TauntsFinished' and Stage() == 6 and actor.Id == clock:GetAttribute('TauntListener') then
            SetStage(9)
        elseif action == 'Answer' then
            Answer(actor, name)
        end
        return
    end

    if action ~= 'Create' or not Appearance.RaceId(race) or (sex ~= 'Male' and sex ~= 'Female') then
        return
    end
    name = string.match(name, '^%s*(.-)%s*$')
    if name == '' or #name > 64 or string.find(name, '%c') or not utf8.len(name) then
        return
    end

    local appearance = Appearance.Validate(payload, Appearance.Options(race, sex, Services.RecordService))
    if not appearance then
        return
    end

    local profile = {Name = name, Race = race, Sex = sex, Appearance = appearance}
    Pages:Set('Character', actor, 'Profile', 'Identity', profile)
    Apply(actor, profile)
    actor:SetAttribute('PlayerControlsDisabled', nil, true)
    actor:SetAttribute('PlayerLookingDisabled', nil, true)
    SetQuestStage(player, 'MQ01', 10, false)
    if Stage() == 5 then
        clock:SetAttribute('TauntListener', actor.Id)
        SetStage(6)
    end
end)

-- Follow authored paths first. If progress stops, discard stale corners and retry
-- against the live navigation mesh. A blocked actor must never skip a locked gate.
local routes = {}
local function Walk(actor, marker, delta, speed)
    local point = Simulation:GetMarkerPlacement(prison, marker)

    if not point then
        return false
    end

    local distance = (actor.Position - point).Magnitude

    if distance < 46 then
        routes[actor.Id] = nil
        return true
    end

    local route = routes[actor.Id]
    local restart = not route or route.Marker ~= marker

    if restart then
        route = {Marker = marker, Position = actor.Position, Wait = 0, Pathgrid = true}
        routes[actor.Id] = route
    end

    route.Wait += delta

    if (actor.Position - route.Position).Magnitude > 48 then
        route.Position = actor.Position
        route.Wait = 0
    elseif route.Wait >= 2 then
        route.Wait = 0
        route.Pathgrid = not route.Pathgrid
        restart = true
    end

    -- The escort packages walk even when their travel speeds differ.
    if actor:GetAttribute('Running') == nil then
        actor:SetAttribute('Running', false, true)
    end

    Move(actor, point, delta, speed, false, speed, 3, 6, route.Pathgrid, restart)
    return false
end

local function Escort(group, delta, speed)
    local ready = true
    for role, id in cast do
        local actor = Find(id)
        if actor and (group ~= 'B' or role ~= 'Baurus') then
            local marker = 'CGMarker' .. group .. role
            if not Walk(actor, marker, delta, speed) then
                ready = false
            end
        end
    end
    return ready
end

local function Nearest(origin)
    local closest, distance = nil, math.huge
    for _, player in Players:GetPlayers() do
        local actor = player.Actor
        if Inside(actor) and actor:GetAttribute('CharacterName') then
            local range = (actor.Position - origin).Magnitude
            if range < distance then
                closest = actor
                distance = range
            end
        end
    end
    return closest, distance
end

local function Update(delta, stage)
    local gate = Find(0x1fc44)
    local switch = Find(0x4e90d)
    local emperor = Find(cast.Emperor)
    if not gate or not switch or not emperor or not Nearest(gate.Position) then
        return
    end

    local elapsed = clock:GetAttribute('Seconds') - (clock:GetAttribute('StageStarted') or 0)
    if stage == 6 then
        local dreth = Find(0x1fc43)
        if dreth then
            Walk(dreth, 'CGValenDrethTauntMarker', delta, 95)
        end
        -- A headless session or departed listener cannot acknowledge playback.
        -- The longest stock three-line sequence runs just under 39 seconds.
        if elapsed >= 44 then
            SetStage(9)
        end
    elseif stage == 9 and elapsed >= 6 then
        SetStage(10)
    elseif stage == 10 then
        if Escort('A', delta, 150) then
            SetStage(12)
        end
    elseif stage == 12 and elapsed >= 9 then
        SetStage(13)
    elseif stage == 13 then
        local _, distance = Nearest(gate.Position)
        if elapsed >= 3 and distance > 200 then
            SetStage(14)
        end
    elseif stage == 14 then
        gate:SetAttribute('Locked', false, true)
        gate:SetAttribute('LockLevel', 0, true)
        gate.IsOpen = true
        if not gate.IsMoving then
            SetStage(15)
        end
    elseif stage == 15 then
        if Escort('B', delta, 112) then
            SetStage(16)
        end
    elseif stage == 16 and elapsed >= 3 then
        SetStage(17)
    elseif stage == 17 then
        local actor = Nearest(emperor.Position)
        Simulation:TurnTowards(emperor, actor.Position, delta, 90)
    elseif stage == 18 then
        local captain = Find(cast.Renote)
        if captain and Walk(captain, 'CGMarkerBRenote', delta, 96)
            and (captain.Position - switch.Position).Magnitude <= 192 then
            if not switch.IsOpen and not switch.IsMoving then
                switch.IsOpen = true
            elseif switch.IsOpen and not switch.IsMoving then
                SetStage(19)
            end
        end
    elseif stage == 19 then
        if Escort('C', delta, 165) then
            SetStage(20)
        end
    end
end

return function(delta)
    Advance(delta)
    local stage = Stage()
    if stage > 5 and stage < 20 then
        Update(delta, stage)
    end
end
