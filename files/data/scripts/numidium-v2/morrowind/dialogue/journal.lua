local Pages, Replication, Conditions, PrivatePages = ...
local State = Conditions.State
local Journal = {}
local quests = {}
local histories = setmetatable({}, {__mode = 'k'})
local notify
local channel = Replication:CreateEvent('Numidium.Journal')
local namespace = 'Morrowind.Journal'
local pageSize = 16

function Journal.Register(dialogue)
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
        local responses = history.Topics[row.Topic] or {}
        history.Topics[row.Topic] = responses

        if row.Remove then
            for index, response in responses do
                if response.Info == row.Info then
                    table.remove(responses, index)
                    break
                end
            end
        else
            table.insert(responses, row)
        end
    elseif row.Info and row.Text then
        local entries = history.Seen[row.Id] or {}
        history.Seen[row.Id] = entries
        entries[row.Info] = true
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

    notify(actor, history.Count)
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

function Journal.GetIndex(context, id)
    return Journal.Indices(context.Actor)[string.lower(id)] or 0
end

function Journal.SetIndex(context, id, index)
    assert(index % 1 == 0 and index >= -2147483648 and index <= 2147483647, 'Invalid quest index')
    local actor = context.Actor
    local history = History(actor)
    id = string.lower(id)
    local quest = quests[id]

    if quest and quest.Name and Journal.Indices(actor)[id] == nil then
        Append(actor, history, {Id = id, Name = quest.Name})
    end
    State.SetValue(actor, 'MWJournal', id, index)
end

function Journal.Add(context, id, index)
    local actor = context.Actor
    local history = History(actor)
    id = string.lower(id)
    local current = context:GetJournal(id)
    local info = Stage(id, index)

    if index > current then
        State.SetValue(actor, 'MWJournal', id, index)
    end

    if not info or (history.Seen[id] and history.Seen[id][info.RecordId]) then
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

function Journal.Response(actor, topic, info, speaker, text)
    local history = History(actor)
    for _, row in history.Topics[topic] or {} do
        if row.Info == info then
            return
        end
    end

    Append(actor, history, {Topic = topic, Info = info, Speaker = speaker, Text = text})
end

function Journal.Clear(actor, topic, speaker)
    local history = History(actor)
    local responses = history.Topics[topic] or {}
    for index = #responses, 1, -1 do
        local response = responses[index]
        if response.Speaker == speaker then
            Append(actor, history, {Topic = topic, Info = response.Info, Remove = true})
            State.Forget(actor, 'MWResponses', response.Info)
            return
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
