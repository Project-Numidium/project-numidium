-- The server supplies the placed actor. Appearance is derived from immutable content.
local bodySlots = {4, 8, 16, 32, 32768}
local defaults = {'upperbody', 'lowerbody', 'hand', 'foot'}
local prisoner = {
    Body = {
        'clothes/lowerclass/01/m/shirt.nif',
        'clothes/lowerclass/01/m/pants.nif',
        'characters/_male/hand.nif',
        'characters/_male/foot.nif',
    },
    Head = {
        'characters/imperial/headhuman.nif',
        'characters/imperial/earshuman.nif',
        'characters/imperial/eyelefthuman.nif',
        'characters/imperial/eyerighthuman.nif',
    },
}

local function AddWeights(race, npc)
    local result = {}

    for i = 1, math.max(#race, #npc) do
        result[i] = (race[i] or 0) + (npc[i] or 0)
    end

    return result
end

local function AddPart(outfit, group, model, texture)
    if not model or model == '' then
        return
    end

    table.insert(group, model)
    if texture and texture ~= '' then
        outfit.Textures[model] = texture
    end
end

local function Wear(outfit, npc, getRecord, reference)
    local covered = 0
    -- The opening escort carries helmets and spare outfits. Leave faces visible during dialogue.
    local escort = reference == 'oblivion.esm:0x32a15' or reference == 'oblivion.esm:0x32a16'
        or reference == 'oblivion.esm:0x32a17'

    -- Prefer armor over clothing, retaining the authored inventory order on ties.
    for _, armor in {true, false} do
        for _, entry in npc.Contents do
            local item = getRecord(entry.RecordId)
            if not item or item.Armor ~= armor or entry.Count == 0 then
                continue
            end

            local slots = item.Slots
            if bit32.band(slots, 0x81ff) == 0 or bit32.band(slots, covered) ~= 0 then
                continue
            end
            if escort and bit32.band(slots, 3) ~= 0 then
                continue
            end

            local model = if npc.IsFemale and item.FemaleModel ~= '' then item.FemaleModel else item.MaleModel
            if model == '' then
                model = item.FemaleModel
            end
            if model ~= '' then
                AddPart(outfit, outfit.Body, model)
                covered = bit32.bor(covered, slots)
            end
        end
    end

    return covered
end

local function Resolve(id, reference, getRecord)
    local npc = getRecord(id)
    if not npc or not npc.RaceId then
        return if reference == 'Player' then prisoner else nil
    end

    local race = getRecord(npc.RaceId)
    if not race or not race.HeadParts then
        return nil
    end

    local female = npc.IsFemale
    local width = if female then race.FemaleWeight else race.MaleWeight
    local height = if female then race.FemaleHeight else race.MaleHeight
    local femaleFace = female and #race.FemaleSymmetricShapeWeights > 0
    local symmetric = if femaleFace then race.FemaleSymmetricShapeWeights else race.SymmetricShapeWeights
    local asymmetric = if femaleFace then race.FemaleAsymmetricShapeWeights else race.AsymmetricShapeWeights
    local outfit = {
        Body = {},
        Head = {},
        Textures = {},
        Tints = {},
        Scale = {width, width, height},
        Symmetric = AddWeights(symmetric, npc.SymmetricShapeWeights),
        Asymmetric = AddWeights(asymmetric, npc.AsymmetricShapeWeights),
    }

    local covered = Wear(outfit, npc, getRecord, reference)
    local body = if female then race.FemaleBodyParts else race.MaleBodyParts
    local prefix = if female then 'characters/_male/female' else 'characters/_male/'

    for index, slot in bodySlots do
        if bit32.band(covered, slot) == 0 then
            local part = body[index]
            local model = if part then part.Model else ''
            if model == '' and defaults[index] then
                model = prefix .. defaults[index] .. '.nif'
            end
            AddPart(outfit, outfit.Body, model, part and part.Texture)
        end
    end

    if bit32.band(covered, 1) == 0 then
        local head = if female and #race.FemaleHeadParts > 0 then race.FemaleHeadParts else race.HeadParts
        local eyes = getRecord(npc.EyesId)
        local skipEar = if female then 2 else 3

        for index, part in head do
            if index ~= skipEar then
                local texture = if index >= 8 and eyes then eyes.Texture else part.Texture
                AddPart(outfit, outfit.Head, part.Model, texture)
            end
        end
    end
    if bit32.band(covered, 3) == 0 then
        -- TES4 uses the first race hair choice when the NPC omits its own hair.
        local hair = getRecord(npc.HairId)
        if not hair and race.HairChoices[1] then
            hair = getRecord(race.HairChoices[1])
        end
        if hair and hair.Model ~= '' then
            AddPart(outfit, outfit.Head, hair.Model, hair.Texture)
            outfit.Tints[hair.Model] = npc.HairColor
        end
    end

    return outfit
end

return {
    Skeleton = 'characters/_male/skeleton.nif',
    HeadBone = 'Bip01 Head',
    Idle = 'characters/_male/idle.kf',
    Walk = 'characters/_male/walkforward.kf',
    Textures = {
        ['textures/facegen/ears/human/earshuman.dds'] = 'textures/characters/imperial/earshuman.dds',
        ['textures/grey.dds'] = 'textures/characters/hair/grey.dds',
    },
    Resolve = Resolve,
}
