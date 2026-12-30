-- Shared by the creation menu, authoritative validation and scene presentation.
local Appearance = {}
local raceIds = {
    Argonian = 0x23fe9, Breton = 0x224fc, ['Dark Elf'] = 0x191c1, ['High Elf'] = 0x19204,
    Imperial = 0x907, Khajiit = 0x223c7, Nord = 0x224fd, Orc = 0x191c0,
    Redguard = 0xd43, ['Wood Elf'] = 0x223c8,
}
Appearance.Races = {'Argonian', 'Breton', 'Dark Elf', 'High Elf', 'Imperial', 'Khajiit', 'Nord', 'Orc', 'Redguard', 'Wood Elf'}
-- Brown matches the stock player record HCLR. Keep the saved palette indices stable.
Appearance.Colors = {
    {'Black', 0x2d2624}, {'Brown', 0x4b3219}, {'Auburn', 0x90432b}, {'Blond', 0xc9a775},
    {'Silver', 0xafa9a4}, {'White', 0xe6dfd3},
}
Appearance.Fields = {'Hair', 'Eyes', 'Color', 'Length', 'Age', 'Shade', 'Flush', 'Chin', 'Nose', 'EyesHeight'}
Appearance.Default = {Hair = 1, Eyes = 1, Color = 2, Length = 5, Age = 30, Shade = 0, Flush = 0, Chin = 0, Nose = 0, EyesHeight = 0}

-- The order of these CTL axis names defines the compact face format. Append new axes only.
Appearance.Axes = {
    {Name = 'Brow Ridge - high / low', Key = 1},
    {Name = 'Brow Ridge Inner - up / down', Key = 2},
    {Name = 'Brow Ridge Outer - up / down', Key = 3},
    {Name = 'Cheekbones - low / high', Key = 4},
    {Name = 'Cheekbones - shallow / pronounced', Key = 5},
    {Name = 'Cheekbones - thin / wide', Key = 6},
    {Name = 'Cheeks - concave / convex', Key = 7},
    {Name = 'Cheeks - round / gaunt', Key = 8},
    {Name = 'Chin - forward / backward', Key = 9},
    {Name = 'Chin - pronounced / recessed', Key = 10},
    {Name = 'Chin - retracted / jutting', Key = 11},
    {Name = 'Chin - shallow / deep', Key = 12},
    {Name = 'Chin - small / large', Key = 13},
    {Name = 'Chin - tall / short', Key = 14},
    {Name = 'Chin - wide / thin', Key = 'Chin'},
    {Name = 'Eyes - down / up', Key = 'EyesHeight'},
    {Name = 'Eyes - small / large', Key = 15},
    {Name = 'Eyes - tilt inward / outward', Key = 16},
    {Name = 'Eyes - together / apart', Key = 17},
    {Name = 'Face - brow-nose-chin ratio', Key = 18},
    {Name = 'Face - forehead-sellion-nose ratio', Key = 19},
    {Name = 'Face - heavy / light', Key = 20},
    {Name = 'Face - round / gaunt', Key = 21},
    {Name = 'Face - thin / wide', Key = 22},
    {Name = 'Forehead - small / large', Key = 23},
    {Name = 'Forehead - tall / short', Key = 24},
    {Name = 'Forehead - tilt forward / back', Key = 25},
    {Name = 'Jaw - retracted / jutting', Key = 26},
    {Name = 'Jaw - wide / thin', Key = 27},
    {Name = 'Jaw-Neck slope high / low', Key = 28},
    {Name = 'Jawline - concave / convex', Key = 29},
    {Name = 'Mouth - drawn / pursed', Key = 30},
    {Name = 'Mouth - happy / sad', Key = 31},
    {Name = 'Mouth - high / low', Key = 32},
    {Name = 'Mouth - Lips deflated / inflated', Key = 33},
    {Name = 'Mouth - Lips large / small', Key = 34},
    {Name = 'Mouth - lips puckered / retracted', Key = 35},
    {Name = 'Mouth - protruding / retracted', Key = 36},
    {Name = 'Mouth - tilt up / down', Key = 37},
    {Name = 'Mouth - underbite / overbite', Key = 38},
    {Name = 'Mouth-Chin distance - short / long', Key = 39},
    {Name = 'Nose - bridge shallow / deep', Key = 40},
    {Name = 'Nose - bridge short / long', Key = 41},
    {Name = 'Nose - down / up', Key = 42},
    {Name = 'Nose - flat / pointed', Key = 43},
    {Name = 'Nose - nostril tilt down / up', Key = 44},
    {Name = 'Nose - nostrils small / large', Key = 45},
    {Name = 'Nose - nostrils wide / thin', Key = 46},
    {Name = 'Nose - region concave / convex', Key = 47},
    {Name = 'Nose - sellion down / up', Key = 48},
    {Name = 'Nose - sellion shallow / deep', Key = 49},
    {Name = 'Nose - sellion thin / wide', Key = 50},
    {Name = 'Nose - short / long', Key = 'Nose'},
    {Name = 'Nose - tilt down / up', Key = 51},
    {Name = 'Temples - thin / wide', Key = 52},
    {Name = 'Beard Flushed / Pale', Key = 53},
    {Name = 'Beard Light / Dark', Key = 54},
    {Name = 'Beard Cheeks Light / Dark', Key = 55},
    {Name = 'Beard Circle Light / Dark', Key = 56},
    {Name = 'Beard Goatee Light / Dark', Key = 57},
    {Name = 'Beard Moustache Light / Dark', Key = 58},
    {Name = 'Cheek Blush Light / Red', Key = 59},
    {Name = 'Eye Sockets Bruised / Bright', Key = 60},
    {Name = 'Eye Sockets Dark / Light', Key = 61},
    {Name = 'Eyebrows Dark / Light', Key = 62},
    {Name = 'Eyebrows Low / High', Key = 63},
    {Name = 'Eyebrows Thick / Thin', Key = 64},
    {Name = 'Eyebrows Very Thin / Thick', Key = 65},
    {Name = 'Eyebrows Lower Light / Dark', Key = 66},
    {Name = 'Eyebrows Outer Light / Dark', Key = 67},
    {Name = 'Eyebrows Upper Dark / Light', Key = 68},
    {Name = 'Eyelids Light / Dark', Key = 69},
    {Name = 'Eyelids Pale / Red', Key = 70},
    {Name = 'Eyeliner Light / Dark', Key = 71},
    {Name = 'Eyeshadow Light / Dark', Key = 72},
    {Name = 'Eyes Dark Brown / Light Blue', Key = 73},
    {Name = 'Eyes Whites Dim / Bright', Key = 74},
    {Name = 'Lips Flushed / Pale', Key = 75},
    {Name = 'Lipstick Dark Red / Light Blue', Key = 76},
    {Name = 'Lipstick Dark Blue / Light Red', Key = 77},
    {Name = 'Naso Labial Lines Light / Dark', Key = 78},
    {Name = 'Nares Small / Large', Key = 79},
    {Name = 'Nose Pale / Red', Key = 80},
    {Name = 'Skin Flushed / Pale', Key = 'Flush'},
    {Name = 'Skin Shade Dark / Light', Key = 'Shade'},
    {Name = 'Skin Tint Orange / Blue', Key = 81},
    {Name = 'Skin Tint Purple / Yellow', Key = 82},
    {Name = 'Skin Tint Red / Green', Key = 83},
}
local faceSize = 83

Appearance.Shape = {
    {Name = 'Face', Axes = {20, 21, 22, 23, 24}},
    {Name = 'Brow', Axes = {1, 2, 3}},
    {Name = 'Cheeks', Axes = {4, 5, 6, 7, 8}},
    {Name = 'Chin', Axes = {9, 10, 11, 12, 13, 14, 15}},
    {Name = 'Eyes', Axes = {16, 17, 18, 19}},
    {Name = 'Forehead', Axes = {25, 26, 27, 55}},
    {Name = 'Jaw', Axes = {28, 29, 30, 31}},
    {Name = 'Mouth', Axes = {32, 33, 34, 35, 36, 37, 38, 39, 40, 41}},
    {Name = 'Nose', Axes = {42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54}},
}

Appearance.Tone = {
    {Name = 'Beard', Axes = {56, 57, 58, 59, 60, 61}},
    {Name = 'Cheeks', Axes = {62}},
    {Name = 'Eyes', Axes = {63, 64, 72, 73, 74, 75, 76, 77}},
    {Name = 'Eyebrows', Axes = {65, 66, 67, 68, 69, 70, 71}},
    {Name = 'Lips', Axes = {78, 79, 80}},
    {Name = 'Nose', Axes = {81, 82, 83}},
    {Name = 'Skin', Axes = {84, 85, 86, 87, 88}},
}

-- One printable byte per additional axis, centered on N. Keep the original
-- ten fields so older saves and creation requests retain their defaults.
function Appearance.Controls(profile)
    local controls = {}
    local face = profile.FaceAxes
    local factors = {Shade = 0.3, Flush = 0.4}

    for _, axis in Appearance.Axes do
        local key = axis.Key
        if type(key) == 'string' then
            controls[axis.Name] = (profile[key] or 0) * (factors[key] or 0.45)
        elseif face and #face == faceSize then
            controls[axis.Name] = (string.byte(face, key) - 78) * 0.05
        end
    end
    return controls
end

function Appearance.ResetFace(values, randomize)
    for _, axis in Appearance.Axes do
        local range = if type(axis.Key) == 'string' then 2 else 10
        values[axis.Key] = if randomize then math.random(-range, range) else 0
    end
end

function Appearance.RaceId(race)
    return raceIds[race] and string.format('oblivion.esm:0x%x', raceIds[race])
end

function Appearance.Options(race, sex, records)
    local data = records:GetRecord(Appearance.RaceId(race))
    local options = {Hair = {}, Eyes = {}}

    if data then
        for _, id in data.HairChoices do
            local hair = records:GetRecord(id)
            local excluded = if sex == 'Female' then 4 else 2

            if hair and bit32.band(hair.Flags, 1 + excluded) == 1 and hair.Model ~= '' then
                table.insert(options.Hair, hair)
            end
        end
        for _, id in data.EyeChoices do
            local eyes = records:GetRecord(id)

            if eyes and bit32.band(eyes.Flags, 1) == 1 then
                table.insert(options.Eyes, eyes)
            end
        end
    end

    return options
end

-- Replication events carry scalars. Only bounded integer choices cross the wire.
function Appearance.Encode(values)
    local parts = {}
    for _, key in Appearance.Fields do
        table.insert(parts, tostring(values[key]))
    end
    local face = {}
    for index = 1, faceSize do
        face[index] = string.char(78 + (values[index] or 0))
    end

    return table.concat(parts, ',') .. '~' .. table.concat(face)
end

function Appearance.Validate(payload, options)
    if payload == nil then
        payload = Appearance.Encode(Appearance.Default)
    end
    if type(payload) ~= 'string' or #payload > 81 + faceSize then
        return nil
    end

    local base, face = string.match(payload, '^([^~]+)~(.*)$')
    if face then
        if #face ~= faceSize then
            return nil
        end

        for index = 1, faceSize do
            if math.abs(string.byte(face, index) - 78) > 40 then
                return nil
            end
        end
    end

    local parts = string.split(base or payload, ',')
    if #parts ~= #Appearance.Fields then
        return nil
    end

    local result = {FaceAxes = face}
    local limits = {
        Hair = {1, math.max(1, #options.Hair)}, Eyes = {1, math.max(1, #options.Eyes)},
        Color = {1, #Appearance.Colors}, Length = {0, 10}, Age = {18, 80},
    }

    for index, key in Appearance.Fields do
        local bounds = limits[key] or {-5, 5}
        local value = tonumber(parts[index])

        if not value or value ~= math.floor(value) or value < bounds[1] or value > bounds[2] then
            return nil
        end
        result[key] = value
    end

    local hair = options.Hair[result.Hair]
    local eyes = options.Eyes[result.Eyes]

    result.HairId = if hair then hair.RecordId else ''
    result.EyesId = if eyes then eyes.RecordId else ''
    result.HairColor = Appearance.Colors[result.Color][2]
    return result
end

return Appearance
