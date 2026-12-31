local Quests = {}
local playerForm = 0x14

function Quests.Configure(context, services, clock, simulation, cell)
    context.Records = services.RecordService
    context.Pages = services.PersistenceService
    context.Clock = clock
    context.Players = services.PlayerService
    context.Simulation = simulation
    context.Cell = cell
    context.Playback = {}
    context.Quests = {}
    context.References = {}
    context.Matches = Matches
    context.PickIdle = PickIdle
    for name, fn in Dialogue do
        context[name] = fn
    end
    setmetatable(context, {__index = Quests})
    RegisterCommands(services.OBScriptService, context)
    return context
end

function Quests:Resolve(form)
    if form == playerForm then
        return {Id = 'player', Form = form, Object = self.Player}
    end
    local ref = self.References[form]
    if not ref or not ref.Object.IsValid then
        ref = nil
        local object = self.Simulation:ResolvePlacement(tostring(form))
        if object then
            ref = {Form = form, Id = object:GetAttribute('ReferenceId'), Object = object}
            self.References[form] = ref
        end
    end
    return ref
end

function Quests:Position(ref)
    if not ref.Form then
        return nil
    end
    local actual = self:Resolve(ref.Form)
    if actual and actual.Object then
        return actual.Object.Position
    end
    local cell = self.Player and self.Player.Parent
    return self.Simulation:GetMarkerPlacement(if cell then cell.Id:sub(6) else self.Cell, ref.Id)
end

function Quests:ObserveActor(ref)
    if ref.Watching then
        return
    end
    ref.Watching = true
    local object = ref.Object
    object:GetAttributeChangedSignal('Dead'):Connect(function()
        if object:GetAttribute('Dead') and object.Record then
            local key = object.Record.RecordId
            local count = self.Pages:Get('World', nil, 'OBDeathCounts', key) or 0
            self.Pages:Set('World', nil, 'OBDeathCounts', key, count + 1)
        end
    end)
end

function Quests:UpdateTargets(player, record)
    local previous = self.Player
    self.Player = player
    local targets = {}
    for i, target in record.Targets or {} do
        if self:Matches(record, {Object = player, Id = 'player', Form = playerForm}, 0, i, self:Resolve(target.Form)) then
            table.insert(targets, target.Id)
        end
    end
    self.Player = previous
    local key = 'QuestTargets:' .. record.RecordId
    local value = table.concat(targets, ',')
    if player:GetAttribute(key) ~= value then
        player:SetAttribute(key, value, true)
    end
end

-- Refresh journal markers after a restore or a change to a condition
-- outside SetStage. Each listener gets their own condition context.
function Quests:RefreshTargets()
    local now = self.Clock:GetAttribute('Seconds') or 0
    if now < (self.NextTargets or 0) then
        return
    end
    self.NextTargets = now + 1
    self.Journals = self.Journals or setmetatable({}, {__mode = 'k'})
    for _, participant in self.Players:GetPlayers() do
        local actor = participant.Actor
        if not actor:GetAttribute('CharacterName') then
            continue
        end
        -- Discover active markers once on join. Journal writes invalidate
        -- this list, while changes to ordinary conditions only need a recheck.
        if not self.Journals[actor] then
            self.TargetQuests = self.TargetQuests or self.Records:GetAll('QUST')
            local active = {}
            for _, record in self.TargetQuests do
                if not record.Targets or not record.EditorId then
                    continue
                end
                local journal = self.Pages:Get('CharacterWorld', actor, 'Quests', record.EditorId)
                if journal and not journal.Completed then
                    active[record.RecordId] = record
                end
            end
            self.Journals[actor] = active
        end
        for _, record in self.Journals[actor] do
            self:UpdateTargets(actor, record)
        end
        for id, quest in self.Quests do
            if quest.Record.Targets and not self.Journals[actor][id] then
                self:UpdateTargets(actor, quest.Record)
            end
        end
    end
end

function Quests:Quest(id)
    if self.Quests[id] then
        return self.Quests[id]
    end
    local record = self.Records:GetRecord(id)
    if not record or not record:IsA('TES4QuestRecord') then
        return nil
    end
    local quest = self:Attach({Id = id}, record)
    quest.Stage = self.Pages:Get('World', nil, 'OBStages', id)
    quest.Done = self.Pages:Get('World', nil, 'OBStageHistory', id) or {}
    self.Quests[id] = quest
    return quest
end

function Quests:Bind(form)
    local ref = self:Resolve(form)
    if ref and ref.Object and not ref.Record then
        self:Attach(ref, ref.Object.Record)
    end
    return ref
end

-- Find the active cast through the placed NPCs and their package conditions.
-- No role, race, voice or actor FormID is needed to run the attached scripts.
function Quests:BindQuestActors(cell, quest)
    local actors = {}
    for _, object in cell:GetChildren() do
        if not tonumber(object.Id) or not object:IsA('Actor') then
            continue
        end
        local record = object.Record
        if not record then
            continue
        end
        for _, key in record.PackageIds or {} do
            local package = self.Records:GetRecord(key)
            local matches = false
            for _, condition in (package and package.TES4Conditions or {}) do
                if condition.FormId == quest.Id then
                    matches = true
                    break
                end
            end
            if matches then
                table.insert(actors, self:Bind(tonumber(object.Id)))
                break
            end
        end
    end
    return actors
end

function Quests:SetStage(quest, stage)
    if stage == quest.Stage then
        return
    end
    if quest.Stage then
        quest.Done[tostring(quest.Stage)] = true
    end
    quest.Stage = stage
    quest.Done[tostring(stage)] = true
    self.Pages:Set('World', nil, 'OBStageHistory', quest.Id, quest.Done)
    self.Pages:Set('World', nil, 'OBStages', quest.Id, stage)
    self:Dispatch(quest, self.Event.Result, nil, quest.Record, stage)
    if quest.Record.Targets then
        for _, player in self.Players:GetPlayers() do
            self:UpdateTargets(player.Actor, quest.Record)
        end
    end
    if self.OnStage then
        self.OnStage(quest, stage)
    end
end

return Quests
