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

local function Wear(outfit, npc, getRecord, female, firstPerson)
    local covered = 0
    local mask = if firstPerson then 20 else 0x81ff

    -- Prefer armor over clothing, retaining the authored inventory order on ties.
    for _, armor in {true, false} do
        for _, entry in npc.Contents do
            local item = getRecord(entry.RecordId)
            if not item or item.Armor ~= armor or entry.Count == 0 then
                continue
            end

            local slots = item.Slots
            if bit32.band(slots, mask) == 0 or bit32.band(slots, covered) ~= 0 then
                continue
            end

            local model = if female and item.FemaleModel ~= '' then item.FemaleModel else item.MaleModel
            if model == '' then
                model = item.FemaleModel
            end
            if model ~= '' then
                if bit32.band(slots, 3) ~= 0 then
                    outfit.Helmet = model
                else
                    AddPart(outfit, outfit.Body, model)
                end
                covered = bit32.bor(covered, slots)
            end
        end
    end

    return covered
end

local function Resolve(id, reference, getRecord, attributes, firstPerson, slots)
    local player = reference == 'Player'
    local npc = getRecord(if player then 'oblivion.esm:0x7' else id)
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
        Replacements = {},
        Textures = {},
        Strands = {},
        Tints = {},
        Scale = {width, width, height},
        Symmetric = AddWeights(symmetric, npc.SymmetricShapeWeights),
        Asymmetric = AddWeights(asymmetric, npc.AsymmetricShapeWeights),
        TextureWeights = AddWeights(if femaleFace then race.FemaleTextureWeights else race.TextureWeights, npc.TextureWeights),
        AgeSuffix = if female then 'f' else 'm',
        Controls = {},
    }

    if profile then
        outfit.Age = profile.Age or 30
        outfit.Gender = if female then 1.5 else -1.5
        outfit.Controls = Appearance.Controls(profile)
    end

    local covered = Wear(outfit, npc, getRecord, female, firstPerson)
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

    if bit32.band(covered, 1) == 0 then
        local head = if female and #race.FemaleHeadParts > 0 then race.FemaleHeadParts else race.HeadParts
        local eyes = if profile then getRecord(profile.EyesId or '') or getRecord(race.EyeChoices[1] or '') else getRecord(npc.EyesId)
        local skipEar = if female then 2 else 3

        for index, part in head do
            if index ~= skipEar then
                local texture = if index >= 8 and eyes then eyes.Texture else part.Texture
                AddPart(outfit, outfit.Head, part.Model, texture)
            end
        end
    end
    -- Helmets are exported in the neutral FaceGen space, like hair.
    AddPart(outfit, outfit.Head, outfit.Helmet)
    if bit32.band(covered, 3) == 0 then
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

local weaponGroups = {[0] = 'onehand', 'twohand', 'onehand', 'twohand', 'staff', 'bow'}

local function Poses(directory)
    local poses = {}

    for _, group in {'handtohand', 'onehand', 'twohand', 'staff', 'bow'} do
        for _, suffix in {'idle', 'blockidle'} do
            local name = group .. suffix
            poses[name] = directory .. name .. '.kf'
        end
    end

    return poses
end

return {
    UpperBody = 'Bip01 Spine',
    Poses = Poses('characters/_male/'),
    ViewSkeleton = 'characters/_1stperson/skeleton.nif',
    ViewPoses = Poses('characters/_1stperson/'),
    -- Sample the equipped sleeves as well as the hand slot. Only the arm
    -- branches of a full-body mesh belong in the camera-relative rig.
    ViewBones = {'Bip01 L UpperArm', 'Bip01 R UpperArm'},
    ViewOffset = {0, 3, -116},
    ViewScale = 0.42,
    AppearanceKeys = {'Race', 'Sex', 'HairId', 'EyesId', 'HairColor', 'Length', 'Age', 'Shade',
        'Flush', 'Chin', 'Nose', 'EyesHeight', 'FaceAxes', 'EquippedWeaponId'},
    ViewLower = 55,
    SelectPose = function(stance, blocking, weaponType)
        if stance ~= 'Weapon' then
            return nil
        end

        local group = weaponGroups[weaponType] or 'handtohand'
        return group .. (if blocking then 'blockidle' else 'idle')
    end,
    FaceControls = 'facegen/si.ctl',
    Skeleton = 'characters/_male/skeleton.nif',
    HeadBone = 'Bip01 Head',
    MotionRoot = 'Bip01',
    BlendSeconds = 0.16,
    SnapDistance = 128,
    Motions = {
        Idle = 'characters/_male/idle.kf',
        Walk = 'characters/_male/walkforward.kf',
        Run = 'characters/_male/walkfastforward.kf',
        Left = 'characters/_male/walkturnleft.kf',
        Right = 'characters/_male/walkturnright.kf',
    },
    SelectMotion = function(speed, turn, previous, running)
        if speed > (if previous == 'Walk' or previous == 'Run' then 2 else 5) then
            return if running then 'Run' else 'Walk', true
        elseif math.abs(turn) > 0.3 then
            return if turn < 0 then 'Left' else 'Right', false
        end

        return 'Idle', false
    end,
    Textures = {
        ['textures/facegen/ears/human/earshuman.dds'] = 'textures/characters/imperial/earshuman.dds',
        ['textures/grey.dds'] = 'textures/characters/hair/grey.dds',
    },
    Resolve = Resolve,
}
