local Quests = {}
local playerForm = 0x14

function Quests.Configure(context, services, clock, simulation)
    context.PlayerId = 'oblivion.esm:0x14'
    context.OBScript = services.OblivionServices.OBScriptService
    context.ReferenceService = services.ReferenceService
    context.Navigation = services.NavigationService
    context.Contacts = services.ContactService
    context.Movement = services.ActorMovementService
    context.Records = services.RecordService
    context.Pages = services.PersistenceService
    context.World = services.WorldService
    context.Inventory = services.InventoryService
    context.Clock = clock
    context.Players = services.PlayerService
    context.Simulation = simulation
    context.QuestChanged = services.ReplicationService:CreateEvent('Oblivion.QuestChanged')
    context.Active = {}
    context.Playback = {}
    for name, fn in Lifecycle do
        context[name] = fn
    end
    context.Quests = {}
    context.References = {}
    context.Matches = Matches
    context.PickIdle = PickIdle
    for name, fn in Dialogue do
        context[name] = fn
    end
    setmetatable(context, {__index = Quests})
    InventoryScripts.Configure(context, services)
    RegisterCommands(context.OBScript, context)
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

-- The player FormID is relative to this invocation. Never cache its snapshot across players.
function Quests:Snapshot(ref)
    if not ref then
        return nil
    end
    local object = if ref.Form == playerForm then self.Player else ref.Object
    if object then
        return self.ReferenceService:Resolve(object.Id, self.Player)
    elseif ref.Form and ref.Form ~= playerForm and ref.Form ~= 0 then
        return self.ReferenceService:Resolve(tostring(ref.Form), self.Player)
    end
    return nil
end

-- Movement commands still need an active destination, unlike read-only queries.
function Quests:Position(ref)
    if not ref.Form then
        return nil
    end
    local actual = self:Resolve(ref.Form)
    if actual and actual.Object then
        return actual.Object.Position
    end
    local cell = self.Player and self.Player.Parent
    return cell and self.Simulation:GetMarkerPlacement(cell.Id:sub(6), ref.Id)
end

function Quests:ObserveActor(ref)
    if ref.Watching then
        return
    end
    ref.Watching = true
    local object = ref.Object
    Combat.Initialize(self, ref)
    for _, key in {'Ghost', 'Unconscious'} do
        local enabled = self.Pages:Get('World', nil, 'OB' .. key, ref.Id)
        if enabled ~= nil then
            object:SetAttribute(key, enabled, true)
        end
    end
    local friendly = self.Pages:Get('World', nil, 'OBFriendlyHits', ref.Id)
    if friendly ~= nil then
        object:SetAttribute('IgnoreFriendlyHits', friendly, true)
    end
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
            if quest.Stage and quest.Running and not quest.Completed and quest.Record.Targets and not self.Journals[actor][id] then
                self:UpdateTargets(actor, quest.Record)
            end
        end
    end
end

function Quests:Bind(form, placement)
    local ref = self:Resolve(form)
    -- Validated activations can precede the first active-cell scan.
    if not ref and form and placement and placement.IsValid then
        ref = {Form = form, Id = placement:GetAttribute('ReferenceId'), Object = placement}
        self.References[form] = ref
    end
    if ref and ref.Object and not ref.Record then
        self:Attach(ref, ref.Object.Record)
    end
    return ref
end

-- Entry conditions are evaluated in authored order, once per attempt.
-- Text and fragments can occupy separate QSDT rows for the same stage.
function Quests:Entries(record, stage, owner)
    local entries = {}
    for _, row in record.StageEntries or {} do
        if row.Stage == stage and self:Matches(record, owner, row.Entry) then
            table.insert(entries, row)
        end
    end
    return entries
end

function Quests:Journal(actor, record, stage, entries, complete)
    local key = record.EditorId or record.RecordId
    local previous = self.Pages:Get('CharacterWorld', actor, 'Quests', key)
    local done = if previous then previous.Done or {[tostring(previous.Stage)] = true} else {}
    if previous and (previous.Completed or (done[tostring(stage)] and not complete)) then
        return
    end

    local history = if previous then previous.History or {} else {}
    local date = {
        Day = self.Clock:GetAttribute('Day'), Month = self.Clock:GetAttribute('Month'),
        Year = self.Clock:GetAttribute('Year'),
    }
    local first = #history + 1
    for _, row in entries do
        if row.Text and row.Text ~= '' then
            table.insert(history, {Entry = row.Entry, Stage = stage, Text = row.Text, Date = date})
        end
    end
    if #history < first and not previous and not complete then
        return
    end

    done[tostring(stage)] = true
    local state = {
        Stage = stage, Done = done, Completed = complete, History = history,
        Day = date.Day, Month = date.Month, Year = date.Year,
    }
    self.Pages:Set('CharacterWorld', actor, 'Quests', key, state)
    if self.Journals then
        self.Journals[actor] = nil
    end
    if complete then
        actor:SetAttribute('QuestTargets:' .. record.RecordId, nil, true)
    elseif record.Targets then
        self:UpdateTargets(actor, record)
    end

    for _, player in self.Players:GetPlayers() do
        if player.Actor ~= actor then
            continue
        end
        local last = if complete and previous then math.max(first, #history) else #history
        for i = first, last do
            local status = if complete and i == last then 'completed' elseif previous or i > first then 'updated' else 'added'
            self.QuestChanged:FireClient(player, record.RecordId, stage, status, date.Day, date.Month, date.Year,
                if history[i] then history[i].Entry else 0)
        end
        break
    end
end

local function HasText(row)
    return row.Text and row.Text ~= ''
end

-- Older worlds stored a set of reached stages, without their chronology.
-- Use authored order once when importing those saves.
function Quests:JournalStages(record)
    local history = self.Pages:Get('World', nil, 'OBJournal', record.RecordId)
    if history then
        return history
    end
    local done = self.Pages:Get('World', nil, 'OBStageHistory', record.RecordId)
    if not done then
        return nil
    end
    local seen = {}
    history = {}
    for _, row in record.StageEntries or {} do
        if HasText(row) and done[tostring(row.Stage)] and not seen[row.Stage] then
            seen[row.Stage] = true
            table.insert(history, row.Stage)
        end
    end
    if #history > 0 then
        self.Pages:Set('World', nil, 'OBJournal', record.RecordId, history)
        return history
    end
    return nil
end

-- Re-evaluate journal conditions per listener without replaying result scripts.
function Quests:ShareJournal(quest, stage)
    local visible = false
    for _, row in quest.Record.StageEntries do
        if row.Stage == stage and HasText(row) then
            visible = true
            break
        end
    end
    if not visible and not quest.Completed then
        return
    end
    local history = self:JournalStages(quest.Record) or {}
    if not table.find(history, stage) then
        table.insert(history, stage)
        self.Pages:Set('World', nil, 'OBJournal', quest.Id, history)
    end
    local previous = self.Player
    for _, participant in self.Players:GetPlayers() do
        local actor = participant.Actor
        if actor ~= previous and actor:GetAttribute('CharacterName') then
            self.Player = actor
            self:Journal(actor, quest.Record, stage, self:Entries(quest.Record, stage, quest), quest.Completed)
        end
    end
    self.Player = previous
end

function Quests:SyncJournal(actor)
    local previous = self.Player
    self.Player = actor
    for _, record in self.Records:GetAll('QUST') do
        local history = self:JournalStages(record)
        if not history then
            continue
        end
        local journal = self.Pages:Get('CharacterWorld', actor, 'Quests', record.EditorId or record.RecordId)
        if journal and journal.Completed then
            continue
        end
        for index, stage in history do
            if not journal or not journal.Done or not journal.Done[tostring(stage)] then
                local quest = self:Quest(record.RecordId)
                local complete = quest.Completed and index == #history
                self:Journal(actor, record, stage, self:Entries(record, stage, quest), complete)
            end
        end
    end
    self.Player = previous
end

function Quests:SetStage(quest, stage)
    local key = tostring(stage)
    local repeatable = bit32.btest(quest.Record.QuestFlags or 0, 8)
    if quest.Processing == stage or (not repeatable and (stage == quest.Stage or quest.Done[key])) then
        return
    end
    local valid = false
    for _, row in quest.Record.StageEntries or {} do
        if row.Stage == stage then
            valid = true
            break
        end
    end
    if not valid then
        self:Warn('unknown stage ' .. key, quest.Record, quest)
        return
    end

    local previous = quest.Processing
    quest.Processing = stage
    if quest.Stage then
        quest.Done[tostring(quest.Stage)] = true
    end
    self.PackageRevision = (self.PackageRevision or 0) + 1
    quest.Stage = stage
    quest.Done[key] = true
    self.Pages:Set('World', nil, 'OBStageHistory', quest.Id, quest.Done)
    self.Pages:Set('World', nil, 'OBStages', quest.Id, stage)
    local entries = self:Entries(quest.Record, stage, quest)
    for _, row in entries do
        if bit32.btest(row.Flags, 1) then
            quest.Completed = true
        end
    end
    self:SetRunning(quest, true)
    if self.Player then
        self:Journal(self.Player, quest.Record, stage, entries, quest.Completed)
    end
    self:ShareJournal(quest, stage)
    for _, row in entries do
        self:Dispatch(quest, self.Event.Result, nil, quest.Record, stage, row.Entry)
    end
    quest.Processing = previous
end

return Quests
