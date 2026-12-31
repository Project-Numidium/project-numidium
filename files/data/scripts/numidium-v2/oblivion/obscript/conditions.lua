local conditions = {
    [1] = 'GetDistance', [53] = 'GetScriptVariable', [58] = 'GetStage', [59] = 'GetStageDone',
    [67] = 'GetInCell', [69] = 'GetIsRace', [70] = 'GetIsSex', [72] = 'GetIsID',
    [79] = 'GetQuestVariable', [230] = 'GetInCellParam', [300] = 'IsInInterior',
}
local comparisons = {
    [0] = function(a, b) return a == b end,
    [1] = function(a, b) return a ~= b end,
    [2] = function(a, b) return a > b end,
    [3] = function(a, b) return a >= b end,
    [4] = function(a, b) return a < b end,
    [5] = function(a, b) return a <= b end,
}

local function Matches(self, record, owner, entry)
    local group = false
    for _, row in record.TES4Conditions or {} do
        if row.Entry ~= (entry or 0) then
            continue
        end
        local fn = row.FunctionId
        local value
        local quest = self.Quests[row.FormId]
        local subject = if bit32.band(row.Flags, 2) ~= 0 then self.Player else owner.Object
        if fn == 69 and subject then
            local race = Appearance.RaceId(subject:GetAttribute('Race')) or subject.Record.RaceId
            value = if race == row.FormId then 1 else 0
        elseif fn == 70 and subject then
            local sex = subject:GetAttribute('Sex')
            local female = if sex then sex == 'Female' else subject.Record.IsFemale
            value = if row.Parameter1 == (if female then 1 else 0) then 1 else 0
        elseif fn == 58 and quest then
            value = quest.Stage
        elseif fn == 79 and quest then
            value = self:Read(quest, row.Parameter2)
        elseif fn == 72 and owner.Record then
            value = if owner.Record.RecordId == row.FormId then 1 else 0
        end
        local compare = comparisons[bit32.rshift(row.Flags, 5)]
        if value == nil or not compare or bit32.band(row.Flags, 28) ~= 0 then
            if (fn == 58 or fn == 79) and not quest then
                self:Warn('unbound quest ' .. tostring(row.FormId) .. ' for CTDA ' .. conditions[fn], record, owner)
            else
                self:Warn(string.format('unsupported CTDA %s (function %d, opcode 0x%04X) flags=0x%02X',
                    conditions[fn] or '<unknown>', fn, 0x1000 + fn, row.Flags), record, owner)
            end
            return false
        end
        group = group or compare(value, row.Comparison)
        if bit32.band(row.Flags, 1) == 0 then
            if not group then
                return false
            end
            group = false
        end
    end
    return true
end

return Matches
