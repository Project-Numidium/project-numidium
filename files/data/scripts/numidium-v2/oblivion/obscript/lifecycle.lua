-- One instance per quest or live placed reference. The C++ scheduler owns
-- elapsed time and dispatch. These rules decide what can run in this world.
local Lifecycle = {}
local defaultQuestDelay = 5
local raceMenu = 1036

function Lifecycle:SetControls(disabled)
    local actor = self.Player
    local blocked = disabled or actor.IsCreatingCharacter
    ObjectFields.Write(actor, ObjectFields.Actor.ControlsDisabled, blocked or nil)
end

function Lifecycle:ShowRaceMenu(actor)
    ObjectFields.Write(actor, ObjectFields.Actor.IsCreatingCharacter, true)
    ObjectFields.Write(actor, ObjectFields.Actor.ControlsDisabled, true)
    ObjectFields.Write(actor, ObjectFields.Actor.LookingDisabled, true)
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
        if not instance.Suspended and (not instance.PlayerContext or instance.PlayerContext == actor)
            and Handles(instance, self.Event.MenuMode) then
            self:Dispatch(instance, self.Event.MenuMode, menu)
        end
    end
    self.Player, self.Delta, self.Menu = previous, elapsed, nil
end

function Lifecycle:Interact(target, source, event)
    if target.Object and not target.Loaded then
        self:LoadReference(target, if source.Form == 0x14 then source.Object else self.Player)
    end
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
        if not ref.Suspended and not ref.Object.IsDisabled then
            for _, actor in self.Contacts:GetActorsInTrigger(ref.Object) do
                local form = tonumber(actor.Id)
                local source = if form then self:Resolve(form)
                    elseif actor.CharacterName then {Id = self.PlayerId, Form = 0x14, Object = actor}
                    else nil
                if source then
                    self:Interact(ref, source, self.Event.OnTrigger)
                    if ref.Object.IsDisabled then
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
    if not actor.IsCreatingCharacter then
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

function Lifecycle:ApplyDestroyed(object, destroyed)
    ObjectFields.Write(object, ObjectFields.Reference.IsDestroyed, if destroyed then true else nil)
    if object:IsA('Activator') then
        self.Animation:SetReleaseAfterSequence(object, destroyed)
    end
end

-- The server owns a single loaded lifetime per placement. Binding a script for
-- a remote variable read is not itself an activation. Bind the whole cell first.
function Lifecycle:LoadReference(ref, listener)
    local object = ref.Object
    if not object or not object.IsValid or object.IsDisabled then
        ref.Loaded = nil
        return
    end
    if ref.Loaded then
        return
    end
    ref.Loaded = true
    local previous = self.Player
    self.Player = listener
    local destroyed = if ref.Id then self.Pages:Get('World', nil, 'OBDestroyed', ref.Id) else nil
    if destroyed ~= nil then
        self:ApplyDestroyed(object, destroyed)
    end
    local enabled = if ref.Id then self.Pages:Get('World', nil, 'OBLinkedPoints', ref.Id) else nil
    if enabled ~= nil then
        self.Navigation:SetLinkedPathPointsEnabled(object, enabled)
    end
    if ref.Id and object:IsA('Actor') then
        local killer = self.Pages:Get('World', nil, 'OBPendingDeath', ref.Id)
        if killer ~= nil then
            self.Pages:Set('World', nil, 'OBPendingDeath', ref.Id, nil)
            if object.Life and object.Life.IsDead then
                self:Dispatch(ref, self.Event.OnDeath, if killer == '' then nil else killer)
            end
        end
    end
    if Handles(ref, self.Event.OnLoad) then
        self:Dispatch(ref, self.Event.OnLoad)
        -- Destroyed scenery retains its last route across reloads even when
        -- OnLoad repeats the initial intact object's path setup.
        if object.IsValid and object.IsDestroyed and enabled ~= nil
            and self.Pages:Get('World', nil, 'OBLinkedPoints', ref.Id) ~= enabled
            and self.Navigation:SetLinkedPathPointsEnabled(object, enabled) then
            self.Pages:Set('World', nil, 'OBLinkedPoints', ref.Id, enabled)
        end
    end
    self.Player = previous
end

local function CellsChanged(previous, cells)
    if not previous or #previous ~= #cells then
        return true
    end
    for i, cell in cells do
        if previous[i] ~= cell then
            return true
        end
    end
    return false
end

function Lifecycle:ScanCells(cells)
    local active = {}
    self.Actors.Active = {}
    self.Sensors = {}
    self.LoadedCells = cells
    for _, player in self.Players:GetPlayers() do
        InventoryScripts.Scan(self, player.Actor, active)
    end
    for _, cell in cells do
        for _, object in cell:GetChildren() do
            local form = tonumber(object.Id)
            if not form or not object.Record then
                continue
            end
            local actor = object:IsA('Actor')
            if actor or object:IsA('Container') then
                InventoryScripts.Scan(self, object, active)
            end
            local scripted = object.Record.ScriptId
            if not actor and not scripted then
                continue
            end
            local ref = if scripted then self:Bind(form, object) else self:Resolve(form)
            if ref then
                active[ref] = true
                if Handles(ref, self.Event.OnTrigger) then
                    table.insert(self.Sensors, ref)
                end
                if actor then
                    local instance = self.Actors:Resolve(ref)
                    instance:Observe()
                    table.insert(self.Actors.Active, instance)
                end
            end
        end
    end

    -- Drop stale handles at the tick boundary. Locals survive in OBScript
    -- pages keyed by reference, independent of the loaded object lifetime.
    for i = #self.Instances, 1, -1 do
        local ref = self.Instances[i]
        if (ref.Object or ref.ItemId) and not active[ref] then
            if ref.ItemId then
                self.ItemScripts[ref.ItemId] = nil
            end
            ref.Loaded = nil
            table.remove(self.Instances, i)
            if ref.Form and self.References[ref.Form] == ref then
                self.References[ref.Form] = nil
            end
        end
    end
end

function Lifecycle:Tick(delta, listener)
    local players = self.Players:GetPlayers()
    for _, participant in players do
        if participant.Actor.IsCreatingCharacter then
            self:MenuTick(participant.Actor, raceMenu, delta)
        end
    end
    if not listener then
        for _, participant in players do
            if participant.Actor.CharacterName and not participant.Actor.IsCreatingCharacter then
                listener = participant.Actor
                break
            end
        end
    end
    local cells = self.Simulation:GetActiveCells()
    if not listener then
        if self.LoadedCells and CellsChanged(self.LoadedCells, cells) then
            self:ScanCells(cells)
        end
        return
    end
    self.Player = listener
    self.Delta = delta
    self:StartWorld()
    local now = self.Clock:GetAttribute('Seconds') or 0
    if now >= (self.NextScan or 0) or CellsChanged(self.LoadedCells, cells) then
        self.NextScan = now + 1
        self:ScanCells(cells)
    end
    local listeners = {}
    for _, participant in players do
        local actor = participant.Actor
        if actor.Parent and actor.CharacterName and not actor.IsCreatingCharacter then
            listeners[actor.Parent.Id] = listeners[actor.Parent.Id] or actor
        end
    end
    for _, instance in self.Instances do
        local object = instance.Object
        if object then
            instance.Suspended = not object.IsValid or object.IsDisabled == true
            if instance.Suspended then
                instance.Loaded = nil
            elseif not instance.Loaded then
                local cell = object.Parent
                self:LoadReference(instance, (cell and listeners[cell.Id]) or listener)
                instance.Suspended = not object.IsValid or object.IsDisabled == true
            end
        end
    end
    self:ExpirePlayback()
    self:Step(delta, listener)
    self:Triggers()
end

return Lifecycle
