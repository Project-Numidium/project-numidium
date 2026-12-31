-- Numeric encodings are confined to the format's command table.
local Opcode = table.freeze({
    Autosave = 0x115e,
    AddItem = 0x1002,
    SetEssential = 0x1003,
    SetActorValue = 0x100f,
    ForceActorValue = 0x110e,
    StartCombat = 0x1016,
    StopCombat = 0x1017,
    StartConversation = 0x1056,
    SetAlert = 0x105a,
    Unlock = 0x1073,
    Kill = 0x108b,
    SetFactionReaction = 0x10a8,
    Activate = 0x100d,
    GetButtonPressed = 0x101f,
    Enable = 0x1021,
    EnablePlayerControls = 0x1060,
    DisablePlayerControls = 0x1061,
    MoveTo = 0x109e,
    ShowRaceMenu = 0x10da,
    SetInCharGen = 0x10e7,
    SetIgnoreFriendlyHits = 0x1151,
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

    Register('Autosave', function() context.Simulation:RequestAutosave() end)
    Register('SetEssential', function(_, args)
        Combat.SetEssential(context, args[1].Id, args[2] ~= 0)
    end)
    Register('SetFactionReaction', function(_, args)
        Combat.SetReaction(context, args[1].Id, args[2].Id, args[3])
    end)
    local function SetValue(owner, args)
        local ref = context:Resolve(owner.Form)
        local name = if args[1] == 33 then 'Aggression' elseif args[1] == 8 then 'Health' else nil
        if ref and name then
            ref.Object:SetAttribute(name, args[2], true)
        else
            context:Warn('unsupported SetActorValue ' .. tostring(args[1]))
        end
    end
    Register('SetActorValue', SetValue)
    Register('ForceActorValue', SetValue)
    Register('AddItem', function(owner, args)
        local ref = context:Resolve(owner.Form)
        if not ref or not context.Inventory or not context.Inventory:CreateItem(ref.Object, args[1].Id, args[2] or 1) then
            context:Warn('cannot add item ' .. args[1].Id)
        end
    end)
    Placement('StartCombat', function(ref, target)
        Combat.Start(context, ref, context:Resolve(target.Form))
    end)
    Placement('StopCombat', function(ref) Combat.Stop(ref) end)
    Placement('Kill', function(ref, killer)
        Combat.Kill(context, ref, killer and context:Resolve(killer.Form))
    end)
    Placement('SetAlert', function(ref, value) ref.Object:SetAttribute('Alerted', value ~= 0, true) end)
    Placement('Unlock', function(ref)
        ref.Object:SetAttribute('Locked', false, true)
        ref.Object:SetAttribute('LockLevel', 0, true)
    end)
    Register('StartConversation', function(owner, args)
        local speaker = context:Bind(owner.Form)
        if speaker and args[1].Form == 0x14 then
            context.OnGreeting(speaker, context.Player, nil, args[2])
        elseif speaker and args[2] then
            context:Say(speaker, args[1], args[2])
        else
            context:Warn('unresolved StartConversation')
        end
    end)

    Register('GetButtonPressed', function()
        local button = context.Button
        context.Button = nil
        return button or -1
    end)
    Register('SetInCharGen', function(_, args)
        context.Clock:SetAttribute('InCharGen', args[1] ~= 0, true)
        if args[1] ~= 0 and not context.Player:GetAttribute('CharacterName') then
            context:ShowRaceMenu(context.Player)
        end
    end)
    Register('ShowRaceMenu', function()
        context:ShowRaceMenu(context.Player)
    end)
    Register('EnablePlayerControls', function() context:SetControls(false) end)
    Register('DisablePlayerControls', function() context:SetControls(true) end)
    Register('Activate', function(owner)
        if context.ActionTarget and owner.Form == context.ActionTarget.Form then
            context.DefaultAction = true
        end
    end)
    Placement('Enable', function(ref) ref.Object:SetAttribute('Disabled', nil, true) end)
    Register('SetIgnoreFriendlyHits', function(owner, args)
        -- A startup fragment can address an actor before its cell is active.
        local enabled = args[1] ~= 0
        local ref = context:Resolve(owner.Form)
        if ref then
            ref.Object:SetAttribute('IgnoreFriendlyHits', enabled, true)
        end
        context.Pages:Set('World', nil, 'OBFriendlyHits', owner.Id, enabled)
    end)
    Placement('MoveTo', function(ref, target)
        local object = ref.Object
        local cell = object.Parent.Id:sub(6)
        local position, yaw = context.Simulation:GetMarkerPlacement(cell, target.Id)
        position = position or context:Position(target)
        if not position then
            context:Warn('unresolved MoveTo destination ' .. target.Id)
            return
        end
        -- Spawn preparation may already have placed the actor at the marker.
        -- Avoid an extra travel revision for the rounded network pose.
        if (object.Position - position).Magnitude < 1 then
            return
        end
        if ref.Form == 0x14 then
            for _, player in context.Players:GetPlayers() do
                if player.Actor == object then
                    context.Simulation:TeleportPlayer(player, cell, position, yaw)
                    return
                end
            end
        else
            context.Simulation:RelocateActor(object, position)
        end
    end)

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
    Placement('EvaluatePackage', function(ref) ref.ReevaluateAt = nil end)
    Placement('Disable', function(ref) ref.Object:SetAttribute('Disabled', true, true) end)
    Placement('SetOpenState', function(ref, state) ref.Object.IsOpen = state ~= 0 end)
    Placement('Lock', function(ref, level)
        ref.Object:SetAttribute('Locked', true, true)
        ref.Object:SetAttribute('LockLevel', level or 0, true)
    end)
    Placement('PlayGroup', function(ref, group)
        if (group == 3 or group == 4) and ref.Object:IsA('Activator') then
            if not ref.Object.IsMoving then
                ref.Object.IsOpen = group == 3
            end
        else
            context:Warn('unsupported PlayGroup animation ' .. tostring(group))
        end
    end)
end
