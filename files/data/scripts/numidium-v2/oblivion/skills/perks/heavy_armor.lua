local HeavyArmor = {}

function HeavyArmor.CreateMovementWeightMultiplier(setting)
    local expert = setting('fPerkHeavyArmorExpertSpeedMult', 0.5)
    local master = setting('fPerkHeavyArmorMasterSpeedMult', 0)

    return function(actor)
        local rank = Skills.GetRank(actor, 'HeavyArmor')
        if rank >= Mastery.Master then
            return master
        elseif rank >= Mastery.Expert then
            return expert
        end
        return 1
    end
end

return table.freeze(HeavyArmor)
