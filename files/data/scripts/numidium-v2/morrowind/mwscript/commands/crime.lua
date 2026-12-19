local function Faction(context, name)
    local data = context.Target and context.Target.Morrowind
    return string.lower(name or (data and data.FactionId) or '')
end

return function(service, crime)
    crime.ScriptService = service
    for _, name in {'Random100', 'PCHasCrimeGold', 'CrimeGoldDiscount', 'PCHasGoldDiscount', 'CrimeGoldTurnIn',
        'PCHasTurnIn', 'MT_LegitKills', 'MT_NewCrimeLevel'} do
        service:SetGlobalScope(name, 'Character')
    end

    service:SetScriptScope('BILL_MT_calc_legit_kills', 'Character')
    service:SetScriptScope('BILL_MT_redeem_writs', 'Character')

    service:RegisterFunction('GetPCCrimeLevel', function(context)
        return context.Actor:GetAttribute('Bounty') or 0
    end)

    service:RegisterCommand('SetPCCrimeLevel', function(context, amount)
        crime:SetBounty(context.Actor, amount)
    end)

    service:RegisterCommand('ModPCCrimeLevel', function(context, amount)
        crime:SetBounty(context.Actor, (context.Actor:GetAttribute('Bounty') or 0) + amount)
    end)

    -- The original dialogue result removes payment separately from confiscation.
    service:RegisterCommand('PayFine', function(context)
        crime:Settle(context.Actor, 0, 0)
    end)

    service:RegisterCommand('PayFineThief', function(context)
        crime:ClearCharges(context.Actor)
    end)

    service:RegisterCommand('GoToJail', function(context)
        crime:GoToJail(context.Actor)
    end)

    service:RegisterCommand('SetFight', function(context, value)
        context.Target:SetAttribute('Fight', math.clamp(value, 0, 100))
    end)

    service:RegisterCommand('SetDisposition', function(context, value)
        context.Actor.Inventory:SetAttribute('Disposition:' .. context.Target.Id, math.clamp(value, 0, 100))
    end)

    service:RegisterCommand('StartCombat', function(context, target)
        local victim = context:Resolve(target)

        if victim and victim:IsA('Actor') then
            crime:StartCombat(context.Target, victim)
        end
    end)

    service:RegisterFunction('GetPCRank', function(context, name)
        return crime.Public.GetFactionRank(context.Actor, Faction(context, name)) or -1
    end)

    service:RegisterFunction('PCExpelled', function(context, name)
        return crime.Public.IsExpelled(context.Actor, Faction(context, name))
    end)

    service:RegisterCommand('PCExpell', function(context, name)
        crime:SetExpelled(context.Actor, Faction(context, name), true)
    end)

    service:RegisterCommand('PCClearExpelled', function(context, name)
        crime:SetExpelled(context.Actor, Faction(context, name), false)
    end)

    local function ChangeRank(context, name, delta)
        local faction = Faction(context, name)
        local rank = crime.Public.GetFactionRank(context.Actor, faction)

        if faction ~= '' and (delta ~= 0 or not rank) then
            crime.Public.SetFactionRank(context.Actor, faction, math.clamp((rank or -1) + delta, 0, 9))
        end
    end

    service:RegisterCommand('PCJoinFaction', function(context, name)
        ChangeRank(context, name, 0)
    end)

    service:RegisterCommand('PCRaiseRank', function(context, name)
        ChangeRank(context, name, 1)
    end)

    service:RegisterCommand('PCLowerRank', function(context, name)
        ChangeRank(context, name, -1)
    end)
end
