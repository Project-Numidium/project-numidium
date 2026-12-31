local LightArmor = {}

function LightArmor.CreateMovementWeightMultiplier(setting)
    local expert = setting('fPerkLightArmorExpertSpeedMult', 0)

    return function(actor)
        return if Skills.HasRank(actor, 'LightArmor', Mastery.Expert) then expert else 1
    end
end

return table.freeze(LightArmor)
