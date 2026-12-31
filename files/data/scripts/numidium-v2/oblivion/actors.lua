-- The server supplies the placed actor. Appearance is derived from immutable content.
local bodySlots = {4, 8, 16, 32, 32768}
local defaults = {'upperbody', 'lowerbody', 'hand', 'foot'}
local hairMaterial = table.freeze({
    Lookup = 'textures/effects/aniso.dds',
    HeightSuffix = '_hh',
    LayerSuffix = '_hl',
    Transmission = 0.21,
    Highlight = 0.55,
    Wrap = 0.38,
    LayerStrength = 0.85,
})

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

local headSlots = 0x03
local armSlots = 0x14

local function Wear(outfit, equipped, getRecord, female, firstPerson)
    local covered = 0
    for _, id in equipped do
        local item = getRecord(id)
        if not item or not item.Slots or (firstPerson and not bit32.btest(item.Slots, armSlots)) then
            continue
        end

        local model = if female and item.FemaleModel ~= '' then item.FemaleModel else item.MaleModel
        if model == '' then
            model = item.FemaleModel
        end
        if model ~= '' then
            local group = if bit32.btest(item.Slots, headSlots) then outfit.Headgear else outfit.Body
            AddPart(outfit, group, model)
            covered = bit32.bor(covered, item.Slots)
        end
    end
    return covered
end

-- Shape and tone can have different apparent ages. Keep the authored complexion
-- coefficients intact and use the structural age for wrinkle relief.
local function AgeLayers(shapeAge, textureAge, sex)
    local age = if shapeAge > 0 then shapeAge else textureAge
    local decade = math.clamp(age, 10, 60) / 10
    local lower, upper = math.floor(decade), math.ceil(decade)
    return age, sex .. tostring(lower * 10), sex .. tostring(upper * 10), decade - lower
end

local function FaceCache(recordId)
    local plugin, form = recordId:match('^([^/\\:]+):0x(%x+)$')
    if not plugin or #form > 8 then
        return nil
    end
    return string.format('textures/faces/%s/%08x_', plugin, tonumber(form, 16))
end

local function Resolve(id, reference, getRecord, attributes, firstPerson, slots)
    local player = reference == 'Player'
    local npc = getRecord(id)
    if npc and npc.Parts then
        local directory = npc.Model:gsub('\\', '/'):match('^.*/') or ''
        local scale = (attributes.Scale or 1) * npc.BaseScale
        local outfit = {
            Body = {}, Sockets = {}, Head = {}, Textures = {}, Replacements = {}, Tints = {}, Strands = {},
            Scale = {scale, scale, scale},
            Rig = Animation.Rig(npc.Model, directory, true),
        }
        for _, part in npc.Parts do
            AddPart(outfit, outfit.Body, directory .. part)
        end
        if #outfit.Body == 0 then
            AddPart(outfit, outfit.Body, npc.Model)
        end
        return outfit
    end
    if not npc or not npc.RaceId then
        return nil
    end

    local profile = if player and attributes.Race then attributes else nil
    local race = getRecord((profile and Appearance.RaceId(profile.Race)) or npc.RaceId)
    if not race or not race.HeadParts then
        return nil
    end

    local female = if profile then profile.Sex == 'Female' else npc.IsFemale
    local width = if female then race.FemaleWeight else race.MaleWeight
    local height = if female then race.FemaleHeight else race.MaleHeight
    local femaleFace = female and #race.FemaleSymmetricShapeWeights > 0
    local symmetric = if femaleFace then race.FemaleSymmetricShapeWeights else race.SymmetricShapeWeights
    local asymmetric = if femaleFace then race.FemaleAsymmetricShapeWeights else race.AsymmetricShapeWeights
    local outfit = {
        Body = {},
        Sockets = {},
        Head = {},
        Headgear = {},
        Replacements = {},
        Textures = {},
        Strands = {},
        Tints = {},
        Scale = {width * (attributes.Scale or 1), width * (attributes.Scale or 1), height * (attributes.Scale or 1)},
        Symmetric = AddWeights(symmetric, npc.SymmetricShapeWeights),
        Asymmetric = AddWeights(asymmetric, npc.AsymmetricShapeWeights),
        TextureWeights = AddWeights(if femaleFace then race.FemaleTextureWeights else race.TextureWeights, npc.TextureWeights),
        AgeLayers = AgeLayers,
        FaceTextures = {},
        AgeSuffix = if female then 'f' else 'm',
        Controls = {},
    }

    if profile then
        outfit.Age = profile.Age or 30
        outfit.Gender = if female then 1.5 else -1.5
        outfit.Controls = Appearance.Controls(profile)
    end

    if not firstPerson and npc.Model ~= '' then
        outfit.Rig = Animation.Rig(npc.Model, '', false)
    end
    local covered = Wear(outfit, slots, getRecord, female, firstPerson)
    local weaponId = slots.CarriedRight or attributes.EquippedWeaponId
    local weapon = weaponId and getRecord(weaponId)
    if weapon and weapon.WeaponType and weapon.Model ~= '' then
        outfit.WeaponType = weapon.WeaponType
        local side = weapon.WeaponType == 0 or weapon.WeaponType == 2
        outfit.Sockets[weapon.Model] = {
            Active = if weapon.WeaponType == 5 then 'Bip01 L Hand' else 'Weapon',
            Rest = if side then 'SideWeapon' else 'BackWeapon',
            FixedBranch = 'Scb',
        }
    end

    local body = if female then race.FemaleBodyParts else race.MaleBodyParts
    local prefix = if female then 'characters/_male/female' else 'characters/_male/'

    -- Clothing meshes include exposed skin authored with the Imperial body textures.
    -- Replace only those materials, retaining each garment's own fabric and trim.
    local template = getRecord(Appearance.RaceId('Imperial'))
    if template then
        -- Some items, including the wrist irons, supply only one mesh for both sexes.
        for _, sources in {template.MaleBodyParts, template.FemaleBodyParts} do
            for index, source in sources do
                local target = body[index]
                if target and source.Texture ~= '' and target.Texture ~= '' and source.Texture ~= target.Texture then
                    outfit.Replacements[source.Texture] = target.Texture
                end
            end
        end
    end

    for index, slot in bodySlots do
        if (not firstPerson or slot == 16 or slot == 4) and bit32.band(covered, slot) == 0 then
            local part = body[index]
            local model = if part then part.Model else ''
            if model == '' and defaults[index] then
                model = prefix .. defaults[index] .. '.nif'
            end
            AddPart(outfit, outfit.Body, model, part and part.Texture)
        end
    end

    if firstPerson then
        return outfit
    end

    local head = if female and #race.FemaleHeadParts > 0 then race.FemaleHeadParts else race.HeadParts
    outfit.HeadReference = if head[1] then head[1].Model else nil
    if bit32.band(covered, 1) == 0 then
        local eyes = if profile then getRecord(profile.EyesId or '') or getRecord(race.EyeChoices[1] or '') else getRecord(npc.EyesId)
        local cache = not player and FaceCache(npc.RecordId)
        local skipEar = if female then 2 else 3

        for index, part in head do
            if index ~= skipEar then
                local texture = if index >= 8 and eyes then eyes.Texture else part.Texture
                AddPart(outfit, outfit.Head, part.Model, texture)
                if cache and index <= 3 and part.Model ~= '' then
                    outfit.FaceTextures[part.Model] = cache .. (if index == 1 then '0.dds' else '1.dds')
                end
            end
        end
    end
    -- Helmets are exported in the neutral FaceGen space, like hair.
    for _, model in outfit.Headgear do
        AddPart(outfit, outfit.Head, model)
    end
    if bit32.band(covered, headSlots) == 0 then
        -- TES4 uses the first race hair choice when the NPC omits its own hair.
        local hair = if profile then getRecord(profile.HairId or '') else getRecord(npc.HairId)
        if not hair and race.HairChoices[1] then
            hair = getRecord(race.HairChoices[1])
        end
        if hair and hair.Model ~= '' then
            AddPart(outfit, outfit.Head, hair.Model, hair.Texture)
            outfit.Tints[hair.Model] = (profile and profile.HairColor) or npc.HairColor
            outfit.Strands[hair.Model] = hairMaterial
            outfit.MorphModel = hair.Model
            outfit.MorphName = 'HairMorph'
            outfit.MorphAmount = if profile then (profile.Length or 5) / 10 else math.clamp(npc.HairLength, 0, 1)
        end
    end

    return outfit
end

return {
    UpperBody = Animation.UpperBody,
    Poses = Animation.Poses,
    ViewSkeleton = Animation.ViewSkeleton,
    ViewPoses = Animation.ViewPoses,
    ViewMotions = Animation.ViewMotions,
    Motions = Animation.Motions,
    SelectPose = Animation.SelectPose,
    OnKey = Animation.OnKey,
    LookDistance = 240,
    LookHeight = 112,
    UpdateDistance = 1500,
    UpdateInterval = 1 / 20,
    SelectMotion = Animation.SelectMotion,
    -- Sample the equipped sleeves as well as the hand slot. Only the arm
    -- branches of a full-body mesh belong in the camera-relative rig.
    ViewBones = {'Bip01 L UpperArm', 'Bip01 R UpperArm'},
    ViewOffset = {0, 3, -116},
    ViewScale = 0.42,
    -- A different body can require a new bind pose even when some model paths match.
    RebuildKeys = {'Race', 'Sex'},
    AppearanceKeys = {'Scale', 'HairId', 'EyesId', 'HairColor', 'Length', 'Age', 'Shade',
        'Flush', 'Chin', 'Nose', 'EyesHeight', 'FaceAxes', 'EquippedWeaponId'},
    ViewLower = 55,
    FaceControls = 'facegen/si.ctl',
    Skeleton = 'characters/_male/skeleton.nif',
    HeadBone = 'Bip01 Head',
    Phonemes = {'Aah', 'BigAah', 'BMP', 'ChJSh', 'DST', 'Eee', 'Eh', 'FV',
        'I', 'K', 'N', 'Oh', 'OohQ', 'R', 'Th', 'W'},
    MotionRoot = 'Bip01',
    BlendSeconds = 0.16,
    SnapDistance = 128,
    Textures = {
        ['textures/facegen/ears/human/earshuman.dds'] = 'textures/characters/imperial/earshuman.dds',
        ['textures/grey.dds'] = 'textures/characters/hair/grey.dds',
    },
    Resolve = Resolve,
}
