return function(context, Register, Placement)
    local actors = context.Actors

    Register('SetEssential', function(_, args)
        ActorLife.SetEssential(actors, args[1].Id, args[2] ~= 0)
    end)
    Register('SetFactionReaction', function(_, args)
        ActorFactions.SetReaction(actors, args[1].Id, args[2].Id, args[3])
    end)

    local function SetValue(owner, args)
        local actor = actors:Resolve(owner)
        local name = if args[1] == 33 then 'Aggression' elseif args[1] == 8 then 'Health' else nil
        if not actor or not name or not actor.Attributes:Set(name, args[2]) then
            context:Warn('unsupported SetActorValue ' .. tostring(args[1]))
        end
    end

    Register('SetActorValue', SetValue)
    Register('ForceActorValue', SetValue)
    Placement('StartCombat', function(ref, target)
        local actor = actors:Resolve(ref)
        if actor then
            actor.Combat:Start(actors:Resolve(target))
        end
    end)
    Placement('StopCombat', function(ref)
        local actor = actors:Resolve(ref)
        if actor then
            actor.Combat:Stop()
        end
    end)
    Register('KillActor', function(owner, args)
        local actor = actors:Resolve(owner)
        if not actor or not actor.Life:Kill(args[1]) then
            context:Warn('unresolved KillActor reference ' .. owner.Id)
        end
    end)
    Register('ResurrectActor', function(owner)
        local actor = actors:Resolve(owner)
        if not actor or not actor.Life:Resurrect() then
            context:Warn('unresolved ResurrectActor reference ' .. owner.Id)
        end
    end)
    Placement('SetAlert', function(ref, value)
        ObjectFields.Write(ref.Object, ObjectFields.AI.IsAlerted, value ~= 0)
    end)
    Placement('Look', function(ref, target)
        ObjectFields.Write(ref.Object, ObjectFields.AI.LookTargetFormId, target.Form)
    end)
    Placement('StopLook', function(ref)
        ObjectFields.Write(ref.Object, ObjectFields.AI.LookTargetFormId, nil)
    end)
    Placement('PickIdle', function(ref) context:PickIdle(ref) end)
    Placement('EvaluatePackage', function(ref)
        local actor = actors:Resolve(ref)
        if actor then
            actor.AI:Evaluate()
        end
    end)

    local function SetFlag(name, key)
        Register(name, function(owner, args)
            local actor = actors:Resolve(owner)
            if actor and args[1] ~= nil then
                actor.AI:SetFlag(key, args[1] ~= 0)
            else
                context:Warn('invalid actor or flag for ' .. name)
            end
        end)
    end

    SetFlag('SetGhost', 'Ghost')
    SetFlag('SetUnconscious', 'Unconscious')
    SetFlag('SetIgnoreFriendlyHits', 'IgnoreFriendlyHits')
    Register('ModDisposition', function(owner, args)
        local target, delta = args[1], args[2]

        if not owner.Form or not target or not target.Form or not delta then
            context:Warn('unresolved ModDisposition')
            return
        end
        if not ActorFactions.ModifyDisposition(actors, owner, target, delta) then
            context:Warn('unresolved ModDisposition player')
        end
    end)
end
