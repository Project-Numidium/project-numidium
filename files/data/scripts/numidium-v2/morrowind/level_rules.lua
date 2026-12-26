-- The stats tooltip, rest preview and server all use the same base values and caps.
local LevelRules = {}
LevelRules.Attributes = table.freeze({
    'Strength', 'Intelligence', 'Willpower', 'Agility', 'Speed', 'Endurance', 'Personality', 'Luck',
})

function LevelRules.Choices(character, setting)
    local increases = character.SkillIncreases or {}
    local attributes = character.Stats.Attributes
    local choices = {}
    local available = 0

    for _, id in LevelRules.Attributes do
        local stat = attributes[id]

        if stat and stat.Base < 100 then
            local count = math.clamp(increases[id] or 0, 0, 10)
            local multiplier = if count > 0 then setting(string.format('iLevelUp%02dMult', count)) or 1 else 1

            choices[id] = math.min(multiplier, 100 - stat.Base)
            available += 1
        end
    end

    return choices, math.min(available, 3)
end

return table.freeze(LevelRules)
