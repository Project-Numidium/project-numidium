-- Server actions use the authenticated sender. Never accept a stage or a target from a client.
local Advance, clock, Simulation, Services, Vector3, Move, context, actions = ...
local Players = Services.PlayerService
local Pages = Services.PersistenceService
local Request = Services.ReplicationService:CreateEvent('Oblivion.Interaction')
local vm = Quests.Configure(context, Services, clock, Simulation, Move, Vector3)
vm.Vector3 = Vector3
ActorActions.Bind(actions, vm.Actors)
FallDamage.Connect(Services.ActorMovementService, Services.RecordService, vm.Actors)

local function InitializeLoadout(actor, profile)
    local race = Services.RecordService:GetRecord(Appearance.RaceId(profile.Race))
    local instance = vm.Actors:Player(actor)
    instance.Attributes:InitializePlayer(race, profile)
    instance.Skills:Initialize(race)
    local player = actor.Record
    if actor.SelectedSpellId == nil and player and player.SpellIds then
        ObjectFields.Write(actor, ObjectFields.Actor.SelectedSpellId, player.SpellIds[1] or '')
    end
end

local function Apply(actor, profile)
    InitializeLoadout(actor, profile)
    ObjectFields.Write(actor, ObjectFields.Actor.CharacterName, profile.Name)
    ObjectFields.Write(actor, ObjectFields.Attributes.Race, profile.Race)
    ObjectFields.Write(actor, ObjectFields.Attributes.Sex, profile.Sex)
    if profile.Appearance then
        for key, value in profile.Appearance do
            actor:SetAttribute(key, value, true)
        end
    end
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
    ObjectFields.Write(actor, ObjectFields.Dialogue.SpeakerFormId, nil)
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
    session.Revision = (actor.Dialogue.Revision or 0) + 1
    conversations[actor.Id] = session
    ObjectFields.Write(actor, ObjectFields.Dialogue.SpeakerFormId, session.Speaker.Form)
    ObjectFields.Write(actor, ObjectFields.Dialogue.InfoId, info.RecordId)
    ObjectFields.Write(actor, ObjectFields.Dialogue.Choices, table.concat(links, '|'))
    ObjectFields.Write(actor, ObjectFields.Dialogue.Heard, table.concat(heard, '|'))
    ObjectFields.Write(actor, ObjectFields.Dialogue.Revision, session.Revision)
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
            local participant = vm.Actors:Resolve(speaker)
            if participant and participant.Object then
                participant.AI:Finish(session.Package)
            end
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
    if not object or not object.IsScripted or not object.Record or not object.Record.ScriptId then
        return false
    end
    for _, player in Players:GetPlayers() do
        if player.Actor.Id == actorId then
            local source = {Form = 0x14, Id = vm.PlayerId, Object = player.Actor}
            return not vm:Interact(vm:Bind(tonumber(targetId), object), source, vm.Event.OnActivate)
        end
    end
    local source = vm:Resolve(tonumber(actorId))
    if source and source.Object and source.Object:IsA('Actor') then
        return not vm:Interact(vm:Bind(tonumber(targetId), object), source, vm.Event.OnActivate)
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

Players.PlayerAdded:Connect(function(player)
    local actor = player.Actor
    local profile = Pages:Get('Character', actor, 'Profile', 'Identity')

    if profile then
        Apply(actor, profile)
        vm:SyncJournal(actor)
    else
        vm:BeginCharacter(actor, Session.InitialQuest)
    end
    ObjectFields.Write(actor, ObjectFields.Dialogue.SpeakerFormId, nil)
end)

Request.OnServerEvent:Connect(function(player, action, name, race, sex, payload)
    local actor = player.Actor

    if action == 'Attack' then
        if not actor.IsCreatingCharacter and not actor.ControlsDisabled and not conversations[actor.Id] then
            vm.Actors:Player(actor).Combat:Attack()
        end
        return
    end
    if action == 'Answer' and type(name) == 'string' then
        Answer(actor, name, race)
        return
    end
    if type(name) ~= 'string' then
        return
    end
    if not actor.IsCreatingCharacter then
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
    ObjectFields.Write(actor, ObjectFields.Actor.IsCreatingCharacter, nil)
    ObjectFields.Write(actor, ObjectFields.Actor.ControlsDisabled, nil)
    ObjectFields.Write(actor, ObjectFields.Actor.LookingDisabled, nil)
    vm:SyncJournal(actor)
end)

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
    vm.Actors:Update(delta)
    vm:RefreshTargets()
end
