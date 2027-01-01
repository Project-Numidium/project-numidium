return function(service, context)
    local function Register(name, handler)
        service:RegisterCommand(name, handler)
    end

    local function Quest(name, handler)
        Register(name, function(_, args)
            local id = args[1].Id
            local quest = context:Quest(id)
            if not quest then
                context:Warn(string.format('unbound quest %s for %s (opcode 0x%04X)', id, name, service:GetFunction(name).Opcode))
                return nil
            end
            return handler(quest, args[2])
        end)
    end

    local function Placement(name, handler)
        Register(name, function(owner, args)
            local ref = context:Resolve(owner.Form)
            if not ref then
                context:Warn(string.format('unresolved reference %s for %s (opcode 0x%04X)', owner.Id, name, service:GetFunction(name).Opcode))
                return nil
            end
            return handler(ref, args[1])
        end)
    end

    for id, query in Queries do
        local info = service:GetFunction(query.Name)
        assert(info and info.IsCondition and info.FunctionId == id, 'Incorrect TES4 query mapping for ' .. query.Name)
        service:RegisterCommand(query.Name, function(owner, args)
            local ref = if not query.Spatial and owner.Form then context:Resolve(owner.Form) else nil
            local ok, result, reason = pcall(query.Run, context, ref or owner, args[1], args[2])
            if not ok then
                context:Warn('invalid arguments for ' .. query.Name .. ': ' .. tostring(result))
                return nil
            end
            if result == nil then
                local target = if type(args[1]) == 'table' then args[1].Id else args[1]
                context:Warn('unresolved query ' .. query.Name .. ' source=' .. tostring(owner.Id)
                    .. ' target=' .. tostring(target) .. (if reason then ' (' .. reason .. ')' else ''))
            end
            return if type(result) == 'boolean' then (if result then 1 else 0) else result
        end)
    end

    Register('SetPlayerInSEWorld', function(_, args)
        if context.Player and args[1] ~= nil then
            context.Pages:Set('CharacterWorld', context.Player, 'OBPlayer', 'InSEWorld', args[1] ~= 0)
        else
            context:Warn('unresolved SetPlayerInSEWorld')
        end
    end)
    Register('Autosave', function() context.Pages:RequestAutosave() end)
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
    Register('GetSelf', function(owner) return owner.Form end)
    Register('GetActionRef', function() return context.Action or 0 end)
    Placement('GetCombatTarget', function(ref) return ref.Object:GetAttribute('CombatTarget') or 0 end)
    Register('IsActionRef', function(_, args)
        return if context.Action == args[1].Form then 1 else 0
    end)

    Quest('StartQuest', function(quest) context:SetRunning(quest, true) end)
    Quest('StopQuest', function(quest) context:SetRunning(quest, false) end)
    Quest('SetStage', function(quest, stage) context:SetStage(quest, stage) end)
    Register('Say', function(owner, args) return context:Say(owner, nil, args[1]) end)
    Register('SayTo', function(owner, args) return context:Say(owner, args[1], args[2]) end)
    InventoryScripts.Register(context, Register)
    RegisterActorCommands(context, Register, Placement)
    RegisterWorldCommands(context, Register, Placement)
end
