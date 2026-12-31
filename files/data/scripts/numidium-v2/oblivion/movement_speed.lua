-- Oblivion movement formulas. Values absent from the effective GMST catalog
-- use the executable defaults documented by UESP.
local MovementSpeed = {}
local ranks = {'Novice', 'Apprentice', 'Journeyman', 'Expert', 'Master'}

function MovementSpeed.Rank(skill)
    return ranks[1 + math.clamp(math.floor(skill / 25), 0, 4)]
end

function MovementSpeed.Create(settings)
    local function Setting(name, default)
        local value = settings[string.lower(name)]
        return if type(value) == 'number' then value else default
    end

    local walkMin = Setting('fMoveCharWalkMin', 90)
    local walkMax = Setting('fMoveCharWalkMax', 130)
    local creatureMin = Setting('fMoveCreatureWalkMin', 5)
    local creatureMax = Setting('fMoveCreatureWalkMax', 300)
    local weightMin = Setting('fMoveWeightMin', 0)
    local weightMax = Setting('fMoveWeightMax', 150)
    local armed = Setting('fMoveEncumEffect', 0.4)
    local unarmed = Setting('fMoveEncumEffectNoWea', 0.3)
    local sheathed = Setting('fMoveNoWeaponMult', 1.1)
    local sneak = Setting('fMoveSneakMult', 0.6)
    local runBase = Setting('fMoveRunMult', 3)
    local runSkill = Setting('fMoveRunAthleticsMult', 1)
    local swimWalkBase = Setting('fMoveSwimWalkBase', 0.5)
    local swimWalkSkill = Setting('fMoveSwimWalkAthleticsMult', 0.02)
    local swimRunBase = Setting('fMoveSwimRunBase', 0.5)
    local swimRunSkill = Setting('fMoveSwimRunAthleticsMult', 0.1)
    local lightExpert = Setting('fPerkLightArmorExpertSpeedMult', 0)
    local heavyExpert = Setting('fPerkHeavyArmorExpertSpeedMult', 0.5)
    local heavyMaster = Setting('fPerkHeavyArmorMasterSpeedMult', 0)

    return function(actor, running, sneaking, drawn, swimming)
        if (actor.Encumbrance or 0) > 1 then
            return 0
        end
        local heavy = MovementSpeed.Rank(actor.HeavyArmor or 0)
        local light = MovementSpeed.Rank(actor.LightArmor or 0)
        local weight = 0
        local weapon = actor.Creature
        for slot, item in actor.Equipment or {} do
            if slot == 'Quiver' then
                continue
            end
            local amount = item.Weight or 0
            if item.WeaponType ~= nil then
                weapon = true
            elseif item.Armor then
                if item.HeavyArmor then
                    amount *= if heavy == 'Master' then heavyMaster elseif heavy == 'Expert' then heavyExpert else 1
                elseif light == 'Expert' or light == 'Master' then
                    amount *= lightExpert
                end
            elseif item.Slots == nil then
                continue
            end
            weight += amount
        end
        local penalty = 0
        if weightMax > weightMin then
            penalty = (if weapon then armed else unarmed) * (weightMin + math.min(weight, weightMax))
                / (weightMax - weightMin)
        end
        local minimum = if actor.Creature then creatureMin else walkMin
        local maximum = if actor.Creature then creatureMax else walkMax
        local base = minimum + (maximum - minimum) * (actor.Speed or 40) / 100
        local athletics = (actor.Athletics or 5) / 100
        local rate = 1
        if swimming then
            rate = if running then swimRunBase + swimRunSkill * athletics else swimWalkBase + swimWalkSkill * athletics
        elseif running then
            rate = runBase + runSkill * athletics
        end
        return math.max(0, base * (1 - penalty) * (if drawn or actor.Creature then 1 else sheathed)
            * (if sneaking then sneak else 1) * rate)
    end
end

return MovementSpeed
