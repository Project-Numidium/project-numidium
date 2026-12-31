-- Charactergen, through the Blades' arrival in the first ambush room.
-- Server actions use the authenticated sender. Never accept a stage or a target from a client.
local Advance, clock, Simulation, Services, Vector3, Move, context = ...
local Players = Services.PlayerService
local Pages = Services.PersistenceService
local Request = Services.ReplicationService:CreateEvent('Oblivion.Opening')
FallDamage.Connect(Simulation, Services.RecordService)

local prison = 'ImperialDungeon01'
local cellId = 'cell:' .. prison
local function Inside(actor)
    return actor and actor.Parent and actor.Parent.Id == cellId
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

local vm = Quests.Configure(context, Services, clock, Simulation, prison)
vm.Vector3 = Vector3
local quest, tutorial

-- The game starts its character generation quest explicitly. Its GameMode
-- block chooses the first stage and its result requests the character menu.
local function StartCreation(actor)
    local previous = vm.Player
    vm.Player = actor
    if quest and not quest.Stage then
        vm:SetRunning(quest, true)
        vm.Delta = 0
        vm:Dispatch(quest, vm.Event.GameMode)
    else
        -- A new participant needs a private menu without replaying world scripts.
        vm:ShowRaceMenu(actor)
    end
    vm.Player = previous
end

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
    local session = conversations[actor.Id]
    if session then
        session.Speaker.Conversation = nil
    end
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

    Pages:Set('CharacterWorld', actor, 'OBConversations', session.Speaker.Id, {
        Info = info.RecordId, Package = session.Package and session.Package.RecordId,
    })
    session.Info = info
    session.Revision = (actor:GetAttribute('DialogueRevision') or 0) + 1
    conversations[actor.Id] = session
    actor:SetAttribute('DialogueSpeaker', session.Speaker.Form, true)
    actor:SetAttribute('DialogueInfo', info.RecordId, true)
    actor:SetAttribute('DialogueChoices', table.concat(links, '|'), true)
    actor:SetAttribute('DialogueHeard', table.concat(heard, '|'), true)
    actor:SetAttribute('DialogueRevision', session.Revision, true)
end

local function BeginDialogue(speaker, actor, package, topic)
    if conversations[actor.Id] or not vm:CanTalk(actor, speaker)
        or (speaker.Conversation and speaker.Conversation.IsValid) then
        return false
    end

    local listener = vm.Player
    vm.Player = actor
    local saved = Pages:Get('CharacterWorld', actor, 'OBConversations', speaker.Id)
    local resume = saved and saved.Package == (package and package.RecordId)
    local info = if topic then vm:Response(vm.Records:GetRecord(topic.Id), speaker)
        elseif resume then vm.Records:GetRecord(saved.Info) else vm:Greeting(speaker)
    if info then
        speaker.Conversation = actor
        Pages:Set('CharacterWorld', actor, 'OBTalked', speaker.Id, true)
        vm.Dialogue = Pages:Get('CharacterWorld', actor, 'OBDialogue', info.QuestId) or {}
        Present(actor, {Speaker = speaker, Package = package, Variables = vm.Dialogue}, info)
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
        Pages:Set('CharacterWorld', actor, 'OBConversations', speaker.Id, nil)
        if session.Package then
            Packages.Finish(vm, speaker, session.Package)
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
                break
            end
        end
        Present(actor, session, info)
    end
    vm.Dialogue = nil
    vm.Player = listener
end

Services.ActivationService:RegisterScriptHandler(function(actorId, targetId)
    local object = Services.WorldService:GetObjectById(targetId)
    if not object or not object:GetAttribute('Scripted') or not object.Record or not object.Record.ScriptId then
        return false
    end
    for _, player in Players:GetPlayers() do
        if player.Actor.Id == actorId then
            local source = {Form = 0x14, Id = vm.PlayerId, Object = player.Actor}
            return not vm:Interact(vm:Bind(tonumber(targetId), object), source, vm.Event.OnActivate)
        end
    end
    return true
end)

Services.ActivationService.Activated:Connect(function(event)
    if event.Action == 'Handled' and event.TargetType == 'NPC' then
        for _, player in Players:GetPlayers() do
            if player.Actor.Id == event.ActorId then
                BeginDialogue(vm:Bind(tonumber(event.TargetId)), player.Actor)
                return
            end
        end
    end
end)

local Speech = Services.ReplicationService:CreateEvent('Oblivion.Speech')
local function SyncTutorial(actor)
    if not tutorial or not tutorial.Stage then
        return
    end
    local previous = vm.Player
    vm.Player = actor
    for _, row in tutorial.Record.StageEntries do
        if row.Text and tutorial.Done[tostring(row.Stage)] then
            local entries = vm:Entries(tutorial.Record, row.Stage, tutorial)
            vm:Journal(actor, tutorial.Record, row.Stage, entries, false)
        end
    end
    vm.Player = previous
end

local function Initialize()
    local creationRecord = vm.Records:GetByEditorId('QUST', 'Charactergen')
    local tutorialRecord = vm.Records:GetByEditorId('QUST', 'MQ01')
    quest = creationRecord and vm:Quest(creationRecord.RecordId)
    tutorial = tutorialRecord and vm:Quest(tutorialRecord.RecordId)
    vm.OnStage = function(owner, stage)
        if owner == tutorial then
            for _, participant in Players:GetPlayers() do
                local actor = participant.Actor
                if actor ~= vm.Player and actor:GetAttribute('CharacterName') then
                    SyncTutorial(actor)
                end
            end
        end
        if owner == quest then
            SetStage(stage)
        end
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
end

Players.PlayerAdded:Connect(function(player)
    local actor = player.Actor
    local profile = Pages:Get('Character', actor, 'Profile', 'Identity')

    if not quest then
        Initialize()
    end
    if profile then
        Apply(actor, profile)
    elseif Inside(actor) then
        StartCreation(actor)
    end
    actor:SetAttribute('DialogueSpeaker', nil, true)
end)

Request.OnServerEvent:Connect(function(player, action, name, race, sex, payload)
    local actor = player.Actor

    if action == 'Answer' and type(name) == 'string' then
        Answer(actor, name, race)
        return
    end
    if type(name) ~= 'string' then
        return
    end
    if not actor:GetAttribute('RaceMenu') then
        if action == 'LineFinished' then
            vm:Complete(tonumber(name), actor)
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
    actor:SetAttribute('RaceMenu', nil, true)
    actor:SetAttribute('PlayerControlsDisabled', nil, true)
    actor:SetAttribute('PlayerLookingDisabled', nil, true)
    SyncTutorial(actor)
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
local function Walk(actor, marker, delta, point, radius, moving)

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
        route = {Marker = marker, Position = actor.Position, Wait = 0, Pathgrid = not moving}
        routes[actor.Id] = route
    end

    route.Wait += delta
    route.Probe = (route.Probe or 0) - delta
    if route.Probe <= 0 then
        route.Probe = 0.25
        local door, traveled = Packages.OpenDoor(vm, actor, point, Vector3)
        if traveled then
            routes[actor.Id] = nil
            return false
        end
        route.Door = door
    end
    if route.Door and route.Door.IsValid and route.Door.IsMoving then
        return false
    end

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
        local moved = Move(actor, point, delta, speed, false, speed, 3, 6, route.Pathgrid, restart)
        -- A drop between two disconnected walkable surfaces may end an authored
        -- path just above its goal. Walk off the edge only toward supported ground.
        local drop = actor.Position.Z - point.Z
        if moved == nil and distance < 512 and drop > 32 and drop < 256 then
            local lift = Vector3.new(0, 0, 48)
            local ground = actor.Parent.Physics:Raycast(point + lift, point - lift)
            local angle = Simulation:TurnTowards(actor, point, delta, 180)
            if ground and angle and angle < 0.25 then
                Simulation:MoveRelative(actor, Vector3.new(0, speed, 0), delta)
            end
        end
    end
    return false
end

return function(delta)
    Advance(delta)
    for _, participant in Players:GetPlayers() do
        local actor = participant.Actor
        local session = conversations[actor.Id]
        if session and (not vm:CanTalk(actor, session.Speaker)
            or (actor.Position - session.Speaker.Object.Position).Magnitude > 280
            or (session.Package and session.Speaker.Package ~= session.Package)) then
            CloseDialogue(actor)
        end
    end
    vm:Tick(delta)
    Packages.Update(vm, Players, Walk, delta)
    Combat.Update(vm, Walk, delta)
    vm:RefreshTargets()
end
