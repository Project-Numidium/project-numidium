-- Numeric encodings are confined to the format's command table.
local Opcode = table.freeze({
    PlayGroup = 0x1013,
    Disable = 0x1022,
    Say = 0x1033,
    SayTo = 0x1034,
    StartQuest = 0x1036,
    StopQuest = 0x1037,
    SetStage = 0x1039,
    Look = 0x105c,
    StopLook = 0x105d,
    EvaluatePackage = 0x105e,
    PickIdle = 0x1064,
    IsActionRef = 0x1069,
    Lock = 0x1072,
    SetOpenState = 0x10dd,
})

return function(service, context)
    local function Register(name, handler)
        service:RegisterCommand(Opcode[name], handler)
    end

    local function Quest(name, handler)
        Register(name, function(_, args)
            local id = args[1].Id
            local quest = context:Quest(id)
            if not quest then
                context:Warn(string.format('unbound quest %s for %s (opcode 0x%04X)', id, name, Opcode[name]))
                return nil
            end
            return handler(quest, args[2])
        end)
    end

    local function Placement(name, handler)
        Register(name, function(owner, args)
            local ref = context:Resolve(owner.Form)
            if not ref then
                context:Warn(string.format('unresolved reference %s for %s (opcode 0x%04X)', owner.Id, name, Opcode[name]))
                return nil
            end
            return handler(ref, args[1])
        end)
    end

    for id, query in Queries do
        service:RegisterCommand(0x1000 + id, function(owner, args)
            local ref = if owner.Form then context:Resolve(owner.Form) else nil
            local ok, result = pcall(query.Run, context, ref or owner, args[1], args[2])
            if not ok then
                context:Warn('invalid arguments for ' .. query.Name .. ': ' .. tostring(result))
                return nil
            end
            if result == nil then
                context:Warn('unresolved query ' .. query.Name)
            end
            return if type(result) == 'boolean' then (if result then 1 else 0) else result
        end)
    end

    Register('IsActionRef', function(_, args)
        return if context.Action == args[1].Form then 1 else 0
    end)

    Quest('StartQuest', function(quest) context:SetRunning(quest, true) end)
    Quest('StopQuest', function(quest) context:SetRunning(quest, false) end)
    Quest('SetStage', function(quest, stage) context:SetStage(quest, stage) end)
    Register('Say', function(owner, args) return context:Say(owner, nil, args[1]) end)
    Register('SayTo', function(owner, args) return context:Say(owner, args[1], args[2]) end)
    Placement('Look', function(ref, target) ref.Object:SetAttribute('LookTarget', target.Form, true) end)
    Placement('StopLook', function(ref) ref.Object:SetAttribute('LookTarget', nil, true) end)
    Placement('PickIdle', function(ref) context:PickIdle(ref) end)
    Placement('EvaluatePackage', function(ref) ref.PackageStage = nil end)
    Placement('Disable', function(ref) ref.Object:SetAttribute('Disabled', true, true) end)
    Placement('SetOpenState', function(ref, state) ref.Object.IsOpen = state ~= 0 end)
    Placement('Lock', function(ref, level)
        ref.Object:SetAttribute('Locked', true, true)
        ref.Object:SetAttribute('LockLevel', level or 0, true)
    end)
    Placement('PlayGroup', function(ref, group)
        if group ~= 3 then
            context:Warn('unsupported PlayGroup animation ' .. tostring(group))
        elseif not ref.Object.IsMoving and not ref.Object.IsOpen then
            ref.Object.IsOpen = true
        end
    end)
end
