local Pages, Replication, Conditions, PrivatePages, Signal = ...
local State = Conditions.State
local Journal = {}
local quests = {}
local catalog = {}
local jobs = {}
local questChanged = Signal.new()
local histories = setmetatable({}, {__mode = 'k'})
local notify
local channel = Replication:CreateEvent('Numidium.Journal')
local namespace = 'Morrowind.Journal'
local pageSize = 16

function Journal.Register(dialogue)
    table.insert(catalog, dialogue)

    if dialogue.Type ~= 4 then
        return
    end

    local quest = {Stages = {}}
    quests[string.lower(dialogue.Name)] = quest

    for _, reference in dialogue.Infos do
        local info = Conditions.Resolve(reference)

        if info then
            if info.QuestStatus == 1 then
                quest.Name = quest.Name or info.Response
            elseif not quest.Stages[info.JournalIndex] then
                quest.Stages[info.JournalIndex] = reference
            end
        end
    end
end

local function Stage(id, index)
    local quest = quests[id]
    local reference = quest and quest.Stages[index]
    return if reference then Conditions.Resolve(reference) else nil
end

local function Read(actor, key)
    return Pages:Get('Character', actor, namespace, key)
end

local function Write(actor, key, value)
    Pages:Set('Character', actor, namespace, key, value)
end

local function PageKey(offset)
    return 'History/' .. math.floor(offset / pageSize)
end

-- Keep the portable MWJournal stage map as the one source for conditions and old saves.
function Journal.Indices(actor)
    return State.Load(actor, 'MWJournal')
end

local function Index(history, row)
    if row.Topic then
        -- Keep the server index small. Historical text is already in the persisted pages.
        local topic = history.Topics[row.Topic] or {Order = {}, Speakers = {}}
        history.Topics[row.Topic] = topic

        if row.Remove then
            local index = table.find(topic.Order, row.Info)
            if index then
                table.remove(topic.Order, index)
                topic.Speakers[row.Info] = nil
            end
        else
            table.insert(topic.Order, row.Info)
            topic.Speakers[row.Info] = row.Speaker
        end
    elseif row.Info and not row.Recovered then
        local entries = history.Seen[row.Id] or {}
        history.Seen[row.Id] = entries
        entries[row.Info] = if row.Text then "Entry" else "Status"
    end
end

local function Append(actor, history, row)
    local key = PageKey(history.Count)
    local page = Read(actor, key) or {}
    table.insert(page, row)
    Write(actor, key, page)
    history.Count += 1
    Write(actor, 'Count', history.Count)
    Index(history, row)

    if not history.Batching then
        notify(actor, history.Count)
    end
end

local function History(actor)
    if histories[actor] then
        return histories[actor]
    end

    local count = Read(actor, 'Count')
    local history = {Count = count or 0, Seen = {}, Topics = {}}
    histories[actor] = history

    for offset = 0, history.Count - 1, pageSize do
        for _, row in Read(actor, PageKey(offset)) or {} do
            Index(history, row)
        end
    end

    if not count then
        -- A stage in a pre-history save is evidence of quest progress only.
        -- Recover the named quest, never invent dates, conversations or chronological entries.
        for id, index in Journal.Indices(actor) do
            local info = Stage(id, index)
            local quest = quests[id]

            if quest and quest.Name then
                Append(actor, history, {
                    Id = id, Name = quest.Name, Status = info and info.QuestStatus,
                    Recovered = true, Index = index, Info = info and info.RecordId,
                    -- Preserve the current stage as a quest reference, outside the dated timeline.
                    StageText = if info and not info.Response:find('%%') then info.Response else nil,
                })
            end
        end
        Write(actor, 'Count', history.Count)
    end

    return history
end

local function GetIndex(actor, id)
    return Journal.Indices(actor)[string.lower(id)] or 0
end

Journal.Public = table.freeze({
    GetIndex = GetIndex,
    QuestChanged = questChanged.Event,
})

function Journal.GetIndex(context, id)
    return GetIndex(context.Actor, id)
end

local function ChangeStage(actor, id, index, previous)
    if index ~= previous then
        State.SetValue(actor, 'MWJournal', id, index)
        -- A subscriber error cannot roll back the stage or suppress its journal entry.
        local success, message = pcall(questChanged.Fire, questChanged, actor, id, index, previous)
        if not success then
            print('QuestChanged listener failed', message)
        end
    end
end

function Journal.SetIndex(context, id, index)
    assert(index % 1 == 0 and index >= -2147483648 and index <= 2147483647, 'Invalid quest index')
    local actor = context.Actor
    local history = History(actor)
    id = string.lower(id)
    local quest = quests[id]
    local previous = Journal.Indices(actor)[id]

    if quest and quest.Name and previous == nil then
        Append(actor, history, {Id = id, Name = quest.Name})
    end
    ChangeStage(actor, id, index, previous)
end

function Journal.Add(context, id, index)
    local actor = context.Actor
    local history = History(actor)
    id = string.lower(id)
    local current = GetIndex(actor, id)
    local info = Stage(id, index)

    if index > current then
        ChangeStage(actor, id, index, current)
    end

    if not info then
        return index > current
    end

    -- A normal script can repeat a textless completion or restart. A bulk fill is idempotent.
    local seen = history.Seen[id] and history.Seen[id][info.RecordId]
    if seen == 'Entry' or (seen and context == jobs[actor]) then
        return index > current
    end

    local row = {Id = id, Info = info.RecordId, Name = quests[id].Name, Status = info.QuestStatus}
    if info.Response ~= '' then
        local bridge = State.Bridge
        local date = bridge.Time:GetTime()
        row.Day, row.Month, row.DaysPassed = date.Day, date.Month, date.DaysPassed
        row.Text = bridge.Format(actor, context.Target or context.Owner or actor, info.Response) or info.Response
    end
    Append(actor, history, row)
    return row.Text ~= nil
end

function Journal.HasResponse(actor, topic, info)
    local responses = History(actor).Topics[topic]
    return responses ~= nil and responses.Speakers[info] ~= nil
end

function Journal.Response(actor, topic, info, speaker, text)
    if Journal.HasResponse(actor, topic, info) then
        return
    end

    Append(actor, History(actor), {Topic = topic, Info = info, Speaker = speaker, Text = text})
end

function Journal.Clear(actor, topic, speaker)
    local history = History(actor)
    local responses = history.Topics[topic]

    if not responses then
        return
    end

    for index = #responses.Order, 1, -1 do
        local info = responses.Order[index]
        if responses.Speakers[info] == speaker then
            Append(actor, history, {Topic = topic, Info = info, Remove = true})
            State.Forget(actor, 'MWResponses', info)
            return
        end
    end
end

-- FillJournal visits every INFO without running its result script or flooding the message queue.
function Journal.Fill(actor)
    if jobs[actor] then
        return 'Journal fill already in progress'
    end

    History(actor)
    jobs[actor] = {Actor = actor, Dialogue = 1, Info = 1}
    return 'Filling journal. Resume play to advance.'
end

local function FillBatch(job)
    local actor = job.Actor
    local history = History(actor)
    local previous = history.Count

    history.Batching = true
    for _ = 1, 64 do
        local dialogue = catalog[job.Dialogue]
        if not dialogue then
            jobs[actor] = nil
            break
        end

        local reference = dialogue.Infos[job.Info]
        if not reference then
            job.Dialogue += 1
            job.Info = 1
            continue
        end

        local info = Conditions.Resolve(reference)
        if info and dialogue.Type == 4 and info.QuestStatus ~= 1 then
            Journal.Add(job, dialogue.Name, info.JournalIndex)
        elseif info and dialogue.Type == 0 then
            if job.Info == 1 then
                State.Remember(actor, 'MWTopics', string.lower(dialogue.Name))
            end

            if not Journal.HasResponse(actor, dialogue.Name, info.RecordId) then
                local text = State.Bridge.Format(actor, actor, info.Response) or info.Response
                Journal.Response(actor, dialogue.Name, info.RecordId, actor.Name, text)
            end
        end
        job.Info += 1
    end

    history.Batching = nil
    if previous ~= history.Count then
        notify(actor, history.Count)
    end
end

function Journal.Step()
    for actor, job in jobs do
        if actor.IsValid then
            local success, message = pcall(FillBatch, job)
            if not success then
                jobs[actor] = nil
                local history = History(actor)
                history.Batching = nil
                notify(actor, history.Count)
                print('FillJournal failed', message)
            end
        else
            jobs[actor] = nil
        end
    end
end

notify = PrivatePages.Serve(channel, Pages, function(actor)
    return History(actor).Count
end, function(actor, offset)
    local page = Read(actor, PageKey(offset))
    local rows = {}
    for i = offset % pageSize + 1, #page do
        table.insert(rows, page[i])
    end
    return rows
end)

return Journal
