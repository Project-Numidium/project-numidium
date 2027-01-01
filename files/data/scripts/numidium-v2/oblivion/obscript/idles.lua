-- IDLE siblings are a linked list per animation directory. Keep directory
-- nodes in the tree because their conditions gate every descendant.
local function IdleTree(records)
    local children = {}
    for _, idle in records:GetAll('IDLE') do
        local parent = idle.ParentId or ''
        children[parent] = children[parent] or {}
        table.insert(children[parent], idle)
    end
    for parent, siblings in children do
        local byId, sorted, seen = {}, {}, {}
        for _, idle in siblings do
            byId[idle.RecordId] = idle
        end
        local function Visit(idle)
            if not idle or seen[idle.RecordId] then
                return
            end
            seen[idle.RecordId] = true
            Visit(byId[idle.PreviousId])
            table.insert(sorted, idle)
        end
        table.sort(siblings, function(a, b) return a.RecordId < b.RecordId end)
        for _, idle in siblings do
            Visit(idle)
        end
        children[parent] = sorted
    end
    return children
end

return function(self, ref)
    self.Idles = self.Idles or IdleTree(self.Records)
    local function Normalize(path)
        return string.lower(path):gsub(string.char(92), '/')
    end
    local model = Normalize(ref.Object.Record.Model or '')
    local directory = model:match('^(.-/)[^/]+$') or 'characters/_male/'
    local function Select(parent)
        for _, idle in self.Idles[parent] or {} do
            local motion = Normalize(idle.Motion or '')
            if motion:sub(1, #directory) ~= directory or not self:Matches(idle, ref) then
                continue
            end
            local child = Select(idle.RecordId)
            if child then
                return child
            end
            if motion:sub(-3) == '.kf' then
                return motion
            end
        end
    end
    local path = Select('')
    ObjectFields.Write(ref.Object, ObjectFields.AI.IdleMotion, path)
    local request = ref.Object.AI.IdleRequest or 0
    ObjectFields.Write(ref.Object, ObjectFields.AI.IdleRequest, request + 1)
end
