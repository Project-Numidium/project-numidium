-- One instance per quest or live placed reference. The C++ scheduler owns
-- elapsed time and dispatch. These rules decide what can run in this world.
local Lifecycle = {}
local defaultQuestDelay = 5
local raceMenu = 1036

function Lifecycle:SetControls(disabled)
    local actor = self.Player
    local blocked = disabled or actor:GetAttribute('RaceMenu')
    actor:SetAttribute('PlayerControlsDisabled', blocked or nil, true)
    actor:SetAttribute('PlayerLookingDisabled', blocked or nil, true)
end

function Lifecycle:ShowRaceMenu(actor)
    actor:SetAttribute('RaceMenu', true, true)
    actor:SetAttribute('PlayerControlsDisabled', true, true)
    actor:SetAttribute('PlayerLookingDisabled', true, true)
end

local function Handles(ref, event, filter)
    for _, block in ref.Code or {} do
        if block.Event == event and (not filter or not block.Filter or block.Filter == filter) then
            return true
        end
    end
    return false
end

-- Menu scripts use the menu owner's context. Other players may still be
-- advancing the shared world, so never substitute a menu tick for their tick.
function Lifecycle:MenuTick(actor, menu, delta)
    local previous, elapsed = self.Player, self.Delta
    self.Player, self.Delta, self.Menu = actor, delta, menu
    for _, instance in self.Instances do
        if not instance.Suspended and Handles(instance, self.Event.MenuMode) then
            self:Dispatch(instance, self.Event.MenuMode, menu)
        end
    end
    self.Player, self.Delta, self.Menu = previous, elapsed, nil
end

function Lifecycle:Interact(target, source, event)
    if not Handles(target, event, source.Id) then
        return true
    end
    local action, owner, standard, listener = self.Action, self.ActionTarget, self.DefaultAction, self.Player
    self.Action, self.ActionTarget, self.DefaultAction = source.Form, target, false
    if source.Form == 0x14 then
        self.Player = source.Object
    end
    self:Dispatch(target, event, source.Id)
    local result = self.DefaultAction
    self.Action, self.ActionTarget, self.DefaultAction, self.Player = action, owner, standard, listener
    return result
end

function Lifecycle:Triggers()
    for _, ref in self.Sensors or {} do
        if not ref.Suspended and not ref.Object:GetAttribute('Disabled') then
            for _, actor in self.Simulation:GetActorsInTrigger(ref.Object) do
                local form = tonumber(actor.Id)
                local source = if form then self:Resolve(form)
                    elseif actor:GetAttribute('CharacterName') then {Id = self.PlayerId, Form = 0x14, Object = actor}
                    else nil
                if source then
                    self:Interact(ref, source, self.Event.OnTrigger)
                    if ref.Object:GetAttribute('Disabled') then
                        break
                    end
                end
            end
        end
    end
end

function Lifecycle:IsRunning(record)
    local quest = self.Quests[record.RecordId]
    if quest then
        return quest.Running
    end
    local state = self.Pages:Get('World', nil, 'OBQuestState', record.RecordId)
    if state then
        return state.Running
    end
    return bit32.btest(record.QuestFlags or 0, 1)
        or self.Pages:Get('World', nil, 'OBStages', record.RecordId) ~= nil
end

function Lifecycle:SetRunning(quest, running)
    if quest.Running ~= running then
        quest.Elapsed = 0
    end
    quest.Running = running
    quest.Suspended = not running
    self.Pages:Set('World', nil, 'OBQuestState', quest.Id, {
        Running = running, Completed = quest.Completed,
    })
end

function Lifecycle:Quest(id)
    if self.Quests[id] then
        return self.Quests[id]
    end
    local record = self.Records:GetRecord(id)
    if not record or not record:IsA('TES4QuestRecord') then
        return nil
    end

    local state = self.Pages:Get('World', nil, 'OBQuestState', id)
    local quest = self:Attach({Id = id}, record)
    quest.Stage = self.Pages:Get('World', nil, 'OBStages', id)
    quest.Done = self.Pages:Get('World', nil, 'OBStageHistory', id) or {}
    quest.Completed = state and state.Completed or false
    quest.Running = self:IsRunning(record)
    quest.Suspended = not quest.Running
    local slot = quest.Slots and quest.Slots.fquestdelaytime
    local delay = slot and self:Read(quest, slot)
    quest.Interval = if delay and delay > 0 then delay else defaultQuestDelay
    self.Quests[id] = quest
    return quest
end

function Lifecycle:OnAssignment(ref, index, value)
    local quest = self.Quests[ref.Id]
    if quest and quest.Slots and index == quest.Slots.fquestdelaytime then
        quest.Interval = if value > 0 then value else defaultQuestDelay
    end
    self:TrackSpeech(ref, index, value)
end

-- Run the initial quest once for the world. Later characters need their
-- own identity without replaying shared quest fragments.
function Lifecycle:BeginCharacter(actor, id)
    local previous = self.Player
    self.Player = actor
    local quest = id and self:Quest(id)
    if quest and not self.Pages:Get('World', nil, 'OBQuestState', id) and not quest.Stage then
        self:SetRunning(quest, true)
        self.Delta = 0
        self:Dispatch(quest, self.Event.GameMode)
    end
    if not actor:GetAttribute('RaceMenu') then
        self:ShowRaceMenu(actor)
    end
    self.Player = previous
end

function Lifecycle:StartWorld()
    if self.Started then
        return
    end
    self.Started = true
    local records = table.clone(self.Records:GetAll('QUST'))
    table.sort(records, function(a, b)
        if a.Priority == b.Priority then
            return a.RecordId < b.RecordId
        end
        return (a.Priority or 0) > (b.Priority or 0)
    end)
    for _, record in records do
        if self:IsRunning(record) then
            self:Quest(record.RecordId)
        end
    end
end

function Lifecycle:ScanCells(players)
    local visited, active = {}, {}
    self.Active = {}
    self.Sensors = {}
    for _, participant in players do
        local player = participant.Actor
        local cell = player.Parent
        if not cell or visited[cell.Id] or not player:GetAttribute('CharacterName') then
            continue
        end
        visited[cell.Id] = true
        for _, object in cell:GetChildren() do
            local form = tonumber(object.Id)
            if not form or not object.Record then
                continue
            end
            local actor = object:IsA('Actor')
            local scripted = object.Record.ScriptId
            if not actor and not scripted then
                continue
            end
            local ref = if scripted then self:Bind(form) else self:Resolve(form)
            if ref then
                active[ref] = true
                if Handles(ref, self.Event.OnTrigger) then
                    table.insert(self.Sensors, ref)
                end
                if actor then
                    self:ObserveActor(ref)
                    table.insert(self.Active, ref)
                end
            end
        end
    end

    -- Drop stale handles at the tick boundary. Locals survive in OBScript
    -- pages keyed by reference, independent of the loaded object lifetime.
    for i = #self.Instances, 1, -1 do
        local ref = self.Instances[i]
        if ref.Object and not active[ref] then
            table.remove(self.Instances, i)
            if self.References[ref.Form] == ref then
                self.References[ref.Form] = nil
            end
        end
    end
end

function Lifecycle:Tick(delta, listener)
    local players = self.Players:GetPlayers()
    for _, participant in players do
        if participant.Actor:GetAttribute('RaceMenu') then
            self:MenuTick(participant.Actor, raceMenu, delta)
        end
    end
    if not listener then
        for _, participant in players do
            if participant.Actor:GetAttribute('CharacterName') and not participant.Actor:GetAttribute('RaceMenu') then
                listener = participant.Actor
                break
            end
        end
    end
    if not listener then
        return
    end
    self.Player = listener
    self:StartWorld()
    local now = self.Clock:GetAttribute('Seconds') or 0
    if now >= (self.NextScan or 0) or listener.Parent ~= self.LastCell then
        self.NextScan = now + 1
        self.LastCell = listener.Parent
        self:ScanCells(players)
    end
    for _, instance in self.Instances do
        local object = instance.Object
        if object then
            instance.Suspended = not object.IsValid or object:GetAttribute('Disabled') == true
        end
    end
    self:ExpirePlayback()
    self:Step(delta, listener)
    self:Triggers()
end

return Lifecycle
