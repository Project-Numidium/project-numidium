-- Shared by the creation menu, authoritative validation and scene presentation.
local Appearance = {}
local raceIds = {
    Argonian = 0x23fe9, Breton = 0x224fc, ['Dark Elf'] = 0x191c1, ['High Elf'] = 0x19204,
    Imperial = 0x907, Khajiit = 0x223c7, Nord = 0x224fd, Orc = 0x191c0,
    Redguard = 0xd43, ['Wood Elf'] = 0x223c8,
}
Appearance.Races = {'Argonian', 'Breton', 'Dark Elf', 'High Elf', 'Imperial', 'Khajiit', 'Nord', 'Orc', 'Redguard', 'Wood Elf'}
Appearance.Colors = {
    {'Black', 0x2d2624}, {'Brown', 0x654436}, {'Auburn', 0x90432b}, {'Blond', 0xc9a775},
    {'Silver', 0xafa9a4}, {'White', 0xe6dfd3},
}
Appearance.Fields = {'Hair', 'Eyes', 'Color', 'Length', 'Age', 'Shade', 'Flush', 'Chin', 'Nose', 'EyesHeight'}
Appearance.Default = {Hair = 1, Eyes = 1, Color = 2, Length = 5, Age = 30, Shade = 0, Flush = 0, Chin = 0, Nose = 0, EyesHeight = 0}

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
    return table.concat(parts, ',')
end

function Appearance.Validate(payload, options)
    if payload == nil then
        payload = Appearance.Encode(Appearance.Default)
    end
    if type(payload) ~= 'string' or #payload > 80 then
        return nil
    end

    local parts = string.split(payload, ',')
    if #parts ~= #Appearance.Fields then
        return nil
    end

    local result = {}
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
