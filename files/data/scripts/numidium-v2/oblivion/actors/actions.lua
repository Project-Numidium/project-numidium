-- Only the authoritative scenario receives the action table.
local ActorActions = {}

function ActorActions.Bind(actions, actors)
    local function Resolve(object)
        assert(type(object) == 'userdata' and object.IsValid and object:IsA('OblivionActor'), 'Expected a live Oblivion actor')
        if object:IsA('NPC') or object:IsA('Creature') then
            local ref = actors.Bridge:Resolve(assert(tonumber(object.Id), 'Expected a placed actor'))
            assert(ref and ref.Object == object, 'Actor no longer active')
            return actors:Resolve(ref)
        end
        return actors:Player(object)
    end

    function actions.Package(object)
        local actor = actors.Live[object.Id]
        return actor and actor.Object == object and actor.AI.Package or nil
    end

    function actions.Target(object)
        local actor = actors.Live[object.Id]
        local victim = actor and actor.Object == object and actor.Combat.Victim
        return if victim and victim.IsValid then victim else nil
    end

    actions.Life = {
        Kill = function(object, killer)
            local source = if killer ~= nil then Resolve(killer) else nil
            return Resolve(object).Life:Kill(source)
        end,
        Resurrect = function(object)
            return Resolve(object).Life:Resurrect()
        end,
        Damage = function(object, amount)
            assert(type(amount) == 'number' and amount >= 0 and amount < math.huge, 'Expected finite nonnegative damage')
            local actor = Resolve(object)
            if amount > 0 and not actor.Life:IsDead() then
                actor:Observe()
                actor.Life:Damage(amount)
                if actor.Life:Health() <= 0 then
                    actor.Life:Kill()
                end
            end
        end,
    }
    actions.Combat = {
        Start = function(object, target)
            Resolve(object).Combat:Start(Resolve(target))
        end,
        Stop = function(object)
            Resolve(object).Combat:Stop()
        end,
    }
    actions.AI = {
        EvaluatePackage = function(object)
            Resolve(object).AI:Evaluate()
        end,
    }
end

return table.freeze(ActorActions)
