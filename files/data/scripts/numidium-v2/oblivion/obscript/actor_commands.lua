return function(context, Register, Placement)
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
    Register('SetIgnoreFriendlyHits', function(owner, args)
        -- A startup fragment can address an actor before its cell is active.
        local enabled = args[1] ~= 0
        local ref = context:Resolve(owner.Form)
        if ref then
            ref.Object:SetAttribute('IgnoreFriendlyHits', enabled, true)
        end
        context.Pages:Set('World', nil, 'OBFriendlyHits', owner.Id, enabled)
    end)
    Placement('Look', function(ref, target) ref.Object:SetAttribute('LookTarget', target.Form, true) end)
    Placement('StopLook', function(ref) ref.Object:SetAttribute('LookTarget', nil, true) end)
    Placement('PickIdle', function(ref) context:PickIdle(ref) end)
    Placement('EvaluatePackage', function(ref) ref.ReevaluateAt = nil end)
    local function SetFlag(name, key)
        Register(name, function(owner, args)
            if args[1] == nil then
                context:Warn('missing flag for ' .. name)
                return
            end
            local enabled = args[1] ~= 0
            local ref = context:Resolve(owner.Form)

            if ref and ref.Object then
                ref.Object:SetAttribute(key, enabled, true)
            end
            if owner.Form ~= 0x14 then
                context.Pages:Set('World', nil, 'OB' .. key, owner.Id, enabled)
            end
        end)
    end

    SetFlag('SetGhost', 'Ghost')
    SetFlag('SetUnconscious', 'Unconscious')
    Register('ModDisposition', function(owner, args)
        local target, delta = args[1], args[2]

        if not owner.Form or not target or not target.Form or not delta then
            context:Warn('unresolved ModDisposition')
            return
        end
        if target.Form == 0x14 and context.Player then
            local value = context.Pages:Get('CharacterWorld', context.Player, 'OBDisposition', owner.Id) or 0
            context.Pages:Set('CharacterWorld', context.Player, 'OBDisposition', owner.Id, value + delta)
        elseif target.Form ~= 0x14 then
            local key = owner.Id .. '/' .. target.Id
            local value = context.Pages:Get('World', nil, 'OBDisposition', key) or 0
            context.Pages:Set('World', nil, 'OBDisposition', key, value + delta)
        else
            context:Warn('unresolved ModDisposition player')
        end
    end)
end
