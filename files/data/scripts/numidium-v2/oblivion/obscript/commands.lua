-- Numeric encodings are confined to the format's command table.
local Opcode = table.freeze({
    GetDistance = 0x1001,
    GetSecondsPassed = 0x100c,
    PlayGroup = 0x1013,
    Disable = 0x1022,
    Say = 0x1033,
    SayTo = 0x1034,
    GetQuestRunning = 0x1038,
    SetStage = 0x1039,
    GetStage = 0x103a,
    GetStageDone = 0x103b,
    Look = 0x105c,
    StopLook = 0x105d,
    EvaluatePackage = 0x105e,
    IsActionRef = 0x1069,
    Lock = 0x1072,
    GetOpenState = 0x109d,
    SetOpenState = 0x10dd,
    IsInCombat = 0x1121,
})

return function(service, context)
    local function Register(name, handler)
        service:RegisterCommand(Opcode[name], handler)
    end

    local function Quest(name, handler)
        Register(name, function(_, args)
            local id = args[1].Id
            local quest = context.Quests[id]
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

    Register('GetSecondsPassed', function() return context.Delta end)
    Register('GetDistance', function(owner, args)
        local a, b = context:Position(owner), context:Position(args[1])
        return if a and b then (a - b).Magnitude else nil
    end)
    Register('IsActionRef', function(_, args)
        return if context.Action == args[1].Form then 1 else 0
    end)

    Quest('GetStage', function(quest) return quest.Stage end)
    Quest('SetStage', function(quest, stage) context:SetStage(quest, stage) end)
    Quest('GetQuestRunning', function() return 1 end)
    Register('GetStageDone', function(_, args)
        local id, stage = args[1].Id, args[2]
        local record = context.Records:GetRecord(id)
        local journal = record and context.Pages:Get('CharacterWorld', context.Player, 'Quests', record.EditorId)
        local quest = journal or context.Quests[id]
        return if quest and (quest.Stage == stage or (quest.Done and quest.Done[tostring(stage)])) then 1 else 0
    end)

    Register('Say', function(owner, args) return context:Say(owner, nil, args[1]) end)
    Register('SayTo', function(owner, args) return context:Say(owner, args[1], args[2]) end)
    Placement('IsInCombat', function(ref)
        return if ref.Object:GetAttribute('InCombat') then 1 else 0
    end)
    Placement('Look', function(ref, target) ref.Object:SetAttribute('LookTarget', target.Form, true) end)
    Placement('StopLook', function(ref) ref.Object:SetAttribute('LookTarget', nil, true) end)
    Placement('EvaluatePackage', function(ref) ref.PackageStage = nil end)
    Placement('Disable', function(ref) ref.Object:SetAttribute('Disabled', true, true) end)
    Placement('GetOpenState', function(ref)
        local object = ref.Object
        return if object.IsOpen then (if object.IsMoving then 2 else 1) elseif object.IsMoving then 4 else 3
    end)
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
