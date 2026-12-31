local comparisons = {
    [0] = function(a, b) return a == b end,
    [1] = function(a, b) return a ~= b end,
    [2] = function(a, b) return a > b end,
    [3] = function(a, b) return a >= b end,
    [4] = function(a, b) return a < b end,
    [5] = function(a, b) return a <= b end,
}

local function Evaluate(vm, row, owner, listener)
    local query = Queries[row.FunctionId]
    local compare = comparisons[bit32.rshift(row.Flags, 5)]
    if not query or not compare or bit32.band(row.Flags, 24) ~= 0 then
        return nil
    end
    local subject = owner
    if row.Entry > 0 and not owner.Object and vm.Player then
        subject = {Object = vm.Player, Form = 0x14, Id = 'player'}
    end
    if bit32.band(row.Flags, 2) ~= 0 then
        subject = listener or {Object = vm.Player, Form = 0x14, Id = 'player'}
    end
    local expected = row.Comparison
    if bit32.band(row.Flags, 4) ~= 0 then
        expected = Queries[74].Run(vm, subject, {Id = row.GlobalId})
    end
    if expected == nil or (row.FormId == '' and row.FunctionId ~= 76)
        or (row.SecondFormId == '' and row.FunctionId ~= 60) then
        return nil
    end
    local a = if row.FormId then {Id = row.FormId, Form = row.Form} else row.Parameter1
    local b = if row.SecondFormId then {Id = row.SecondFormId, Form = row.SecondForm} else row.Parameter2
    local value = query.Run(vm, subject, a, b)
    if type(value) == 'boolean' then
        value = if value then 1 else 0
    end
    if type(value) == 'number' then
        return compare(value, expected)
    end
end

local function Matches(self, record, owner, entry, target, listener)
    local matched, pending = false, false
    for _, row in record.TES4Conditions or {} do
        if row.Entry ~= (entry or 0) or (row.Target or 0) ~= (target or 0) then
            continue
        end
        if not matched then
            local ok, result = pcall(Evaluate, self, row, owner, listener)
            if not ok then
                self:Warn('condition ' .. row.FunctionId .. ' failed: ' .. tostring(result), record, owner)
                result = false
            end
            if result == nil then
                local query = Queries[row.FunctionId]
                self:Warn(string.format('unresolved condition %s (function %d, opcode 0x%04X) flags=0x%02X entry=%d target=%d',
                    if query then query.Name else '<unknown>', row.FunctionId, 0x1000 + row.FunctionId,
                    row.Flags, row.Entry, row.Target or 0), record, owner)
            end
            matched = result == true
        end
        pending = bit32.band(row.Flags, 1) ~= 0
        if not pending then
            if not matched then
                return false
            end
            matched = false
        end
    end
    return not pending or matched
end

return Matches
