-- The engine caches this view for the lifetime of one object handle.
-- Never expose the server's actor registry, mutable components or VM context.
local actions = ...

local function ReadOnly(index)
    local meta = {__index = index}
    local view = table.freeze(setmetatable({}, meta))
    meta.__metatable = false
    table.freeze(meta)
    return view
end

local function SkillView(object, name)
    return ReadOnly(function(_, key)
        assert(object.IsValid, 'Actor removed')
        if key == 'Level' then
            return Skills.GetLevel(object, name)
        elseif key == 'BaseLevel' then
            return Skills.GetBaseLevel(object, name)
        elseif key == 'Rank' then
            return Skills.GetRank(object, name)
        end
    end)
end

local skillNames = {}
for _, name in Skills.Names do
    skillNames[name] = true
end

local function SkillSet(object)
    local cache = {}
    return ReadOnly(function(_, name)
        assert(object.IsValid, 'Actor removed')
        if skillNames[name] then
            cache[name] = cache[name] or SkillView(object, name)
            return cache[name]
        end
    end)
end

local function Component(object, name, fields)
    local methods = {}
    local getAttribute = object.GetAttribute

    function methods.GetPropertyChangedSignal(_, property)
        if name == 'AI' and property == 'CurrentPackage' then
            property = 'CurrentPackageId'
        elseif name == 'Combat' and property == 'Target' then
            property = 'TargetFormId'
        end
        local field = assert(fields[property], 'Unknown ' .. name .. ' property')
        return object:GetAttributeChangedSignal(field.Key)
    end

    if name == 'Factions' then
        function methods.GetRank(_, id)
            assert(type(id) == 'string', 'Expected a faction record ID')
            local rank = object:GetAttribute('FactionRank:' .. id)
            if type(rank) == 'number' then
                return rank
            end
            local record = object.Record
            for _, membership in (record and record.Factions or {}) do
                if membership.Id == id then
                    return membership.Rank
                end
            end
            return -1
        end
    end

    return ReadOnly(function(_, key)
        local field = fields[key]
        if field then
            -- GetAttribute validates the handle, including after cell unloading.
            return ObjectFields.Read(object, field, getAttribute)
        end
        assert(object.IsValid, 'Actor removed')
        if name == 'AI' and key == 'CurrentPackage' then
            return actions.Package and actions.Package(object)
        elseif name == 'Combat' and key == 'Target' then
            return actions.Target and actions.Target(object)
        end
        local action = actions[name] and actions[name][key]
        if action and not methods[key] then
            methods[key] = function(_, ...)
                return action(object, ...)
            end
        end
        return methods[key]
    end)
end

local components = {Life = true, Combat = true, Movement = true, AI = true,
    Attributes = true, Skills = true, Factions = true, Dialogue = true}

local slots = {}
for _, slot in EquipmentSlots.Names do
    slots[slot] = true
end

return function(object, property)
    if object:IsA('Equipment') then
        return ReadOnly(function(_, slot)
            if slots[slot] then
                return object:GetItem(slot)
            end
        end)
    end
    local actor = object:IsA('Actor')
    local fields = if actor then ObjectFields.Actor elseif object:IsA('Item') then ObjectFields.Item
        else ObjectFields[object.ClassName]
    if property then
        local field = (fields and fields[property]) or ObjectFields.Reference[property] or ObjectFields.Lock[property]
        return field and field.Key
    end
    local cache = {}
    local getAttribute = object.GetAttribute

    return ReadOnly(function(_, key)
        if actor and components[key] then
            if not cache[key] then
                cache[key] = if key == 'Skills' then SkillSet(object) else Component(object, key, ObjectFields[key])
            end
            return cache[key]
        end

        local field = (fields and fields[key]) or ObjectFields.Reference[key]
        if field then
            return ObjectFields.Read(object, field, getAttribute)
        end
    end)
end
