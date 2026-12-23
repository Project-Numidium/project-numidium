-- Morrowind rounds the number of world units per foot up before multiplying.
local unitsPerFoot = 22

-- A nil target requests the maximum ray length for picking or placing items.
local function GetReachBonus(actor, target)
    local magnitude = (actor:GetAttribute('Telekinesis') or 0)
        + (actor:GetAttribute('ConstantTelekinesis') or 0)

    if magnitude <= 0 or (target and target:IsA('Actor')) then
        return 0
    end

    if target and target:IsA('Door') and target:GetAttribute('Teleport')
        and not target:GetAttribute('Locked') and not target:GetAttribute('Trapped') then
        return 0
    end

    return magnitude * unitsPerFoot
end

return GetReachBonus
