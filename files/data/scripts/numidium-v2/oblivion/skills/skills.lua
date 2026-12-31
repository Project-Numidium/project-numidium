-- Both live actors and prediction snapshots use the skill name for the permanent
-- value. Temporary effects contribute separately and never grant mastery.
local Skills = {
    Mastery = Mastery,
    Names = table.freeze({
        'Armorer', 'Athletics', 'Blade', 'Block', 'Blunt', 'HandToHand', 'HeavyArmor',
        'Alchemy', 'Alteration', 'Conjuration', 'Destruction', 'Illusion', 'Mysticism', 'Restoration',
        'Acrobatics', 'LightArmor', 'Marksman', 'Mercantile', 'Security', 'Sneak', 'Speechcraft',
    }),
}

local function Attribute(actor, name)
    return if type(actor) == 'table' then actor[name] else actor:GetAttribute(name)
end

function Skills.GetRecord(records, name)
    return records:GetByEditorId('SKIL', 'Skill' .. name)
end

function Skills.InitializePlayer(actor, race)
    local player = actor.Record
    for _, name in Skills.Names do
        if actor:GetAttribute(name) == nil then
            local base = (player and player[name]) or 5
            local bonus = (race and race[name .. 'Bonus']) or 0
            actor:SetAttribute(name, base + bonus, true)
        end
    end
end

function Skills.GetBaseLevel(actor, name)
    local value = Attribute(actor, name)
    if value ~= nil then
        return value
    end

    local record = actor.Record
    return (record and record[name]) or 0
end

function Skills.GetLevel(actor, name)
    local modifier = Attribute(actor, name .. 'Modifier') or 0
    return math.max(0, Skills.GetBaseLevel(actor, name) + modifier)
end

function Skills.GetRank(actor, name)
    return Mastery.GetRank(Skills.GetBaseLevel(actor, name))
end

function Skills.HasRank(actor, name, rank)
    return Skills.GetRank(actor, name) >= rank
end

return table.freeze(Skills)
