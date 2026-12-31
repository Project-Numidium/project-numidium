local Quests = {}
local playerForm = 0x14

function Quests.Configure(context, services, clock, simulation, cell)
    context.Records = services.RecordService
    context.Pages = services.PersistenceService
    context.Clock = clock
    context.Simulation = simulation
    context.Cell = cell
    context.Playback = {}
    context.Quests = {}
    context.References = {}
    context.Matches = Matches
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
    local actual = self:Resolve(ref.Form)
    if actual then
        return actual.Object.Position
    end
    return self.Simulation:GetMarkerPlacement(self.Cell, ref.Id)
end

function Quests:Quest(id)
    local record = self.Records:GetRecord(id)
    local quest = self:Attach({Id = id}, record)
    quest.Stage = self.Pages:Get('World', nil, 'OBStages', id)
    quest.Done = self.Pages:Get('World', nil, 'OBStageHistory', id) or {}
    self.Quests[id] = quest
    return quest
end

function Quests:Bind(form)
    local ref = self:Resolve(form)
    if ref and not ref.Record then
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
    if self.OnStage then
        self.OnStage(quest, stage)
    end
end

return Quests
