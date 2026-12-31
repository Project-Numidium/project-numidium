local Mastery = {
    Novice = 0,
    Apprentice = 1,
    Journeyman = 2,
    Expert = 3,
    Master = 4,
}

local messages = {
    [Mastery.Apprentice] = 'ApprenticeMessage',
    [Mastery.Journeyman] = 'JourneymanMessage',
    [Mastery.Expert] = 'ExpertMessage',
    [Mastery.Master] = 'MasterMessage',
}

function Mastery.GetRank(level)
    return math.clamp(math.floor(level / 25), Mastery.Novice, Mastery.Master)
end

function Mastery.GetMessage(record, rank)
    local field = messages[rank]
    return if record and field then record[field] else nil
end

return table.freeze(Mastery)
