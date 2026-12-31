-- Charactergen, through the Blades' arrival in the first ambush room.
-- Server actions use the authenticated sender. Never accept a stage or a target from a client.
local Advance, clock, Simulation, Services, Vector3, Move, context = ...
local Players = Services.PlayerService
local Pages = Services.PersistenceService
local Request = Services.ReplicationService:CreateEvent('Oblivion.Opening')
local QuestChanged = Services.ReplicationService:CreateEvent('Oblivion.QuestChanged')
FallDamage.Connect(Simulation, Services.RecordService)

-- Journal entries belong to this character in this world. Only server scripts advance them.
local vm
local function SetQuestStage(player, id, stage, completed)
    local actor = player.Actor
    local previous = Pages:Get('CharacterWorld', actor, 'Quests', id)

    if previous and (previous.Completed or (previous.Stage == stage and not completed)) then
        return
    end

    -- Stages can branch or be skipped. GetStageDone checks membership, not order.
    local done = if previous then previous.Done or {[tostring(previous.Stage)] = true} else {}
    done[tostring(stage)] = true
    local status = if completed then 'completed' elseif previous then 'updated' else 'added'
    local entry = {
        Stage = stage, Done = done, Completed = completed == true,
        Day = clock:GetAttribute('Day'), Month = clock:GetAttribute('Month'), Year = clock:GetAttribute('Year'),
    }

    Pages:Set('CharacterWorld', actor, 'Quests', id, entry)
    if vm.Journals then
        vm.Journals[actor] = nil
    end
    local record = Services.RecordService:GetByEditorId('QUST', id)
    if record then
        if completed then
            actor:SetAttribute('QuestTargets:' .. record.RecordId, nil, true)
        else
            vm:UpdateTargets(actor, record)
        end
    end
    QuestChanged:FireClient(player, id, stage, status, entry.Day, entry.Month, entry.Year)
end

local prison = 'ImperialDungeon01'
local cellId = 'cell:' .. prison
local emperorForm = 0x32a18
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

        actor:SetAttribute('Speed', actor:GetAttribute('Speed') or values[5], true)
        actor:SetAttribute('Strength', actor:GetAttribute('Strength') or strength, true)
    end

    local player = actor.Record
    Skills.InitializePlayer(actor, race)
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
    actor:SetAttribute('DialogueSpeaker', nil, true)
    actor:SetAttribute('Audience', Pages:Get('CharacterWorld', actor, 'Oblivion', 'Audience') or 0, true)
end)

vm = Quests.Configure(context, Services, clock, Simulation, prison)
local quest, escorts

-- The server owns the speaker and response. Only a topic and the revision
-- displayed to this listener can be submitted by a client.
local conversations = {}
Players.PlayerRemoved:Connect(function()
    for id in conversations do
        if not Services.WorldService:GetObjectById(id) then
            conversations[id] = nil
        end
    end
end)

local function CloseDialogue(actor)
    conversations[actor.Id] = nil
    actor:SetAttribute('DialogueSpeaker', nil, true)
end

local function Present(actor, session, info)
    local links, heard = {}, {}
    for _, option in vm:Choices(info, session.Speaker) do
        table.insert(links, option.Topic.RecordId)
        if option.Heard then
            table.insert(heard, option.Topic.RecordId)
        end
    end

    session.Info = info
    session.Revision = (actor:GetAttribute('DialogueRevision') or 0) + 1
    conversations[actor.Id] = session
    actor:SetAttribute('DialogueSpeaker', session.Speaker.Form, true)
    actor:SetAttribute('DialogueInfo', info.RecordId, true)
    actor:SetAttribute('DialogueChoices', table.concat(links, '|'), true)
    actor:SetAttribute('DialogueHeard', table.concat(heard, '|'), true)
    actor:SetAttribute('DialogueRevision', session.Revision, true)
end

local function BeginDialogue(speaker, actor, package)
    if conversations[actor.Id] or not vm:CanTalk(actor, speaker) then
        return false
    end

    local audience = quest and quest.Stage == 17 and speaker.Form == emperorForm
    local previous = actor:GetAttribute('Audience') or 0
    if audience and previous == 1 then
        return false
    end

    local listener = vm.Player
    vm.Player = actor
    local key = audience and Pages:Get('CharacterWorld', actor, 'OBDialogue', 'Response')
    if audience and not key and previous ~= 0 then
        key = string.format('oblivion.esm:0x%x', previous)
    end

    local info = if key then Services.RecordService:GetRecord(key) else vm:Greeting(speaker)
    if info then
        Pages:Set('CharacterWorld', actor, 'OBTalked', speaker.Id, true)
        vm.Dialogue = Pages:Get('CharacterWorld', actor, 'OBDialogue', info.QuestId) or {}
        Present(actor, {Speaker = speaker, Audience = audience, Package = package, Variables = vm.Dialogue}, info)
        vm.Dialogue = nil
    end
    vm.Player = listener
    return info ~= nil
end
vm.OnGreeting = BeginDialogue

local function Answer(actor, choice, revision)
    local session = conversations[actor.Id]
    if not session or session.Revision ~= revision then
        return
    end

    local speaker, info = session.Speaker, session.Info
    if not vm:CanTalk(actor, speaker) or (actor.Position - speaker.Object.Position).Magnitude > 280 then
        CloseDialogue(actor)
        return
    end

    local listener = vm.Player
    vm.Player = actor
    vm.Dialogue = session.Variables
    local choices = vm:Choices(info, speaker)
    if choice == 'Finish' and #choices == 0 then
        CloseDialogue(actor)
        vm.Dialogue = nil
        vm:Dispatch(speaker, vm.Event.Result, nil, info)
        if session.Audience then
            Pages:Set('CharacterWorld', actor, 'Oblivion', 'Audience', 1)
            actor:SetAttribute('Audience', 1, true)
        end
        if session.Package then
            vm.Pages:Set('World', nil, 'OBPackages', speaker.Id, session.Package.RecordId)
            vm:Dispatch(speaker, vm.Event.OnPackageDone, session.Package.RecordId)
        end
    else
        for _, option in choices do
            if option.Topic.RecordId == choice then
                info = option.Info
                local key = info.RecordId
                Pages:Set('CharacterWorld', actor, 'OBHeard', key, true)
                if info.ChoiceTopicIds then
                    vm:Dispatch(speaker, vm.Event.Result, nil, info)
                    Pages:Set('CharacterWorld', actor, 'OBDialogue', info.QuestId, vm.Dialogue)
                end
                if session.Audience then
                    local answer = tonumber(key:match(':0x(%x+)$'), 16)
                    Pages:Set('CharacterWorld', actor, 'OBDialogue', 'Response', key)
                    Pages:Set('CharacterWorld', actor, 'Oblivion', 'Audience', answer)
                    actor:SetAttribute('Audience', answer, true)
                end
                break
            end
        end
        Present(actor, session, info)
    end
    vm.Dialogue = nil
    vm.Player = listener
end

Services.ActivationService.Activated:Connect(function(event)
    if event.TargetType ~= 'NPC' or event.Action ~= 'Handled' then
        return
    end
    for _, player in Players:GetPlayers() do
        if player.Actor.Id == event.ActorId then
            BeginDialogue(vm:Bind(tonumber(event.TargetId)), player.Actor)
            return
        end
    end
end)

local Speech = Services.ReplicationService:CreateEvent('Oblivion.Speech')
local managed = {[0x1fc43] = true}
local function Initialize(cell)
    quest = vm:Quest(Services.RecordService:GetByEditorId('QUST', 'Charactergen').RecordId)
    vm.OnStage = function(owner, stage)
        if owner == quest then
            SetStage(stage)
        end
    end
    -- Keep an arrival fragment from replacing the conversation counter mid-exchange.
    vm.DeferCompletion = function()
        -- At the current opening checkpoint allow travel but defer the ambush fragments.
        return quest.Stage == 20 or (quest.Stage == 10 and vm:Read(quest, quest.Slots.speaker) ~= 0)
    end
    vm.OnSpeech = function(speaker, target, topic, info)
        local serial = (clock:GetAttribute('SpeechSerial') or 0) + 1
        local duration = 0
        for _, text in info.Responses do
            duration += math.clamp(#text / 10 + 1.2, 1, 22)
        end
        clock:SetAttribute('SpeechSerial', serial)
        Speech:FireAllClients(speaker.Form, if target then target.Form else 0, topic.RecordId, info.RecordId, serial)
        return duration, serial
    end
    vm:Bind(0x1fc43)
    escorts = vm:BindQuestActors(cell, quest)
    for _, ref in escorts do
        managed[ref.Form] = true
    end
end

Request.OnServerEvent:Connect(function(player, action, name, race, sex, payload)
    local actor = player.Actor

    if action == 'Answer' and type(name) == 'string' then
        Answer(actor, name, race)
        return
    end
    if not Inside(actor) or type(name) ~= 'string' then
        return
    end
    if actor:GetAttribute('CharacterName') then
        if action == 'LineFinished' and quest and actor.Id == clock:GetAttribute('TauntListener') then
            vm:Complete(tonumber(name))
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
local movementSpeed = MovementSpeed.Create(setmetatable({}, {
    __index = function(_, name)
        local setting = Services.RecordService:GetRecord(name)
        return setting and setting.Value
    end,
}))
local routes = {}
local function Walk(actor, marker, delta, target, radius)
    local point = target or Simulation:GetMarkerPlacement(actor.Parent.Id:sub(6), marker)

    if not point then
        return false
    end

    local distance = (actor.Position - point).Magnitude

    if distance < (radius or 46) then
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

    -- A package walks unless the actor explicitly requests a run.
    if actor:GetAttribute('Running') == nil then
        actor:SetAttribute('Running', false, true)
    end

    local record = actor.Record
    local creature = record:IsA('TES4CreatureRecord')
    local speed = movementSpeed({
        Creature = creature,
        Speed = actor:GetAttribute('Speed') or record.Speed,
        SkillSource = actor,
        Equipment = actor.Equipment and actor.Equipment:GetRecords(),
        Encumbrance = actor:GetAttribute('Encumbrance'),
    }, actor:GetAttribute('Running'), actor:GetAttribute('Sneaking'), actor:GetAttribute('Stance') == 'Weapon',
        actor:GetAttribute('Swimming'))
    if speed > 0 then
        Move(actor, point, delta, speed, false, speed, 3, 6, route.Pathgrid, restart)
    end
    return false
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
    local emperor = Find(emperorForm)
    local player = gate and Nearest(gate.Position)
    if not player or not emperor then
        return
    end

    if not quest then
        Initialize(gate.Parent)
    end
    vm.Player = player
    if quest.Stage ~= stage then
        vm:SetStage(quest, stage)
    end
    vm:ExpirePlayback()
    if stage < 20 then
        vm:Step(delta, player)
    end
    if Stage() ~= stage then
        return
    end

    if stage == 6 then
        local dreth = Find(0x1fc43)
        if dreth then
            Walk(dreth, 'CGValenDrethTauntMarker', delta)
        end
        return
    end
    if stage == 13 and (player.Position - gate.Position).Magnitude > 200 then
        local trigger = vm:Bind(0x97a3b)
        if trigger then
            vm:Dispatch(trigger, vm.Event.OnTrigger, 'oblivion.esm:0x14')
        end
    elseif stage == 14 then
        if vm:Read(quest, quest.Slots.speaker) ~= 0 or vm:Read(quest, quest.Slots.convtimer) > 0 then
            return
        end
        gate:SetAttribute('Locked', false, true)
        gate:SetAttribute('LockLevel', 0, true)
        gate.IsOpen = true
        if gate.IsMoving then
            return
        end
    end

    if stage < 10 or stage == 13 or stage == 16 then
        return
    end
    for _, ref in escorts do
        local package = Packages.Select(vm, ref, quest)
        if package and (stage ~= 17 or Packages.IsGreeting(package)) then
            Packages.Advance(vm, ref, package, Walk, delta)
            if Stage() ~= stage then
                break
            end
        end
    end
end

return function(delta)
    Advance(delta)
    for _, participant in Players:GetPlayers() do
        local actor = participant.Actor
        local session = conversations[actor.Id]
        if session and (not vm:CanTalk(actor, session.Speaker)
            or (actor.Position - session.Speaker.Object.Position).Magnitude > 280
            or (session.Audience and Stage() ~= 17)) then
            CloseDialogue(actor)
        end
    end
    local stage = Stage()
    -- The leader can reach the ambush room before the rear guard has cleared the doorway.
    if stage > 5 and stage <= 20 then
        Update(delta, stage)
    end
    Packages.Update(vm, Players, Walk, delta, managed)
    vm:RefreshTargets()
end
