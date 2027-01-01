-- Translate script references and events at the simulation boundary.
local Bridge = {}
Bridge.__index = Bridge

function Bridge.new(context)
    return setmetatable({Context = context}, Bridge)
end

function Bridge:Resolve(reference)
    if type(reference) == 'number' then
        return self.Context:Resolve(reference)
    end
    if reference.Object and reference.Object.IsValid then
        return reference
    end
    return (reference.Form and self.Context:Resolve(reference.Form)) or reference
end

function Bridge:Snapshot(ref)
    return self.Context:Snapshot(ref)
end

function Bridge:Listener()
    return self.Context.Player
end

function Bridge:Emit(actor, event, filter)
    local context = self.Context
    local ref = actor.Reference
    if actor.Form ~= 0x14 and actor.Record and actor.Record.ScriptId then
        ref = context:Bind(actor.Form, actor.Object) or ref
    end
    context:Dispatch(ref, context.Event[event], filter)
end

function Bridge:Filter(source)
    if source then
        return if source.Form == 0x14 then self.Context.PlayerId else source.Id
    end
    return nil
end

function Bridge:Activate(actor, target)
    local context = self.Context
    return context:Interact(context:Bind(target.Form), actor.Reference, context.Event.OnActivate)
end

function Bridge:PackageRevision()
    return self.Context.PackageRevision or 0
end

function Bridge:Matches(package, actor, target)
    return self.Context:Matches(package, actor.Reference, nil, nil, target)
end

function Bridge:Position(location)
    return self.Context:Position(location)
end

function Bridge:InExchange(actor)
    return self.Context:InExchange(actor.Reference)
end

function Bridge:AwaitExchange(actor, target)
    return self.Context:AwaitExchange(actor.Reference, target)
end

function Bridge:CanTalk(player, actor)
    return self.Context:CanTalk(player, actor.Reference)
end

function Bridge:Greet(actor, player, package)
    self.Context.OnGreeting(actor.Reference, player, package)
end

function Bridge:Unsupported(package, actor)
    self.Context:Warn('unsupported package type ' .. tostring(package.PackageType), package, actor.Reference)
end

function Bridge:RunPackage(ai, listener, delta)
    local previous = self.Context.Player
    self.Context.Player = listener
    local ref = ai.Actor.Reference
    if ref.Pair then
        if self.Context:UpdateExchange(ref) then
            ai:Finish(ai.Package)
        end
    else
        ai:Advance(ai:Select(), delta)
    end
    self.Context.Player = previous
end

return table.freeze(Bridge)
