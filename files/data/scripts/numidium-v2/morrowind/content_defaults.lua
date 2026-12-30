-- Private, one-shot TES3 preparation. The inputs are snapshots, never live stores.
local function GetName(settings, key)
    local value = settings[string.lower(key)]

    if type(value) ~= 'string' or value == '' then
        return key
    end

    return value
end

local function AsNumber(value)
    if type(value) ~= 'number' then
        return 0
    end
    return value
end

local function CreateAttributes(settings)
    local attributes = {}
    local values = {
        { id = 'Strength', name = 'sAttributeStrength', description = 'sStrDesc', icon = 'icons/k/attribute_strength.dds', werewolf = 'fWerewolfStrength' },
        { id = 'Intelligence', name = 'sAttributeIntelligence', description = 'sIntDesc', icon = 'icons/k/attribute_int.dds', werewolf = 'fWerewolfIntellegence' },
        { id = 'Willpower', name = 'sAttributeWillpower', description = 'sWilDesc', icon = 'icons/k/attribute_wilpower.dds', werewolf = 'fWerewolfWillpower' },
        { id = 'Agility', name = 'sAttributeAgility', description = 'sAgiDesc', icon = 'icons/k/attribute_agility.dds', werewolf = 'fWerewolfAgility' },
        { id = 'Speed', name = 'sAttributeSpeed', description = 'sSpdDesc', icon = 'icons/k/attribute_speed.dds', werewolf = 'fWerewolfSpeed' },
        { id = 'Endurance', name = 'sAttributeEndurance', description = 'sEndDesc', icon = 'icons/k/attribute_endurance.dds', werewolf = 'fWerewolfEndurance' },
        { id = 'Personality', name = 'sAttributePersonality', description = 'sPerDesc', icon = 'icons/k/attribute_personality.dds', werewolf = 'fWerewolfPersonality' },
        { id = 'Luck', name = 'sAttributeLuck', description = 'sLucDesc', icon = 'icons/k/attribute_luck.dds', werewolf = 'fWerewolfLuck' },
    }

    for _, value in pairs(values) do
        attributes[value.id] = {
            name = GetName(settings, value.name),
            description = GetName(settings, value.description),
            icon = value.icon,
            werewolfValue = AsNumber(settings[string.lower(value.werewolf)]),
        }
    end

    return attributes
end

local function CreateSkills(settings)
    local skills = {}
    local values = {
        { 'Block', 'sSkillBlock', 'icons/k/combat_block.dds', 'fWerewolfBlock' },
        { 'Armorer', 'sSkillArmorer', 'icons/k/combat_armor.dds', 'fWerewolfArmorer' },
        { 'MediumArmor', 'sSkillMediumarmor', 'icons/k/combat_mediumarmor.dds', 'fWerewolfMediumarmor' },
        { 'HeavyArmor', 'sSkillHeavyarmor', 'icons/k/combat_heavyarmor.dds', 'fWerewolfHeavyarmor' },
        { 'BluntWeapon', 'sSkillBluntweapon', 'icons/k/combat_blunt.dds', 'fWerewolfBluntweapon' },
        { 'LongBlade', 'sSkillLongblade', 'icons/k/combat_longblade.dds', 'fWerewolfLongblade' },
        { 'Axe', 'sSkillAxe', 'icons/k/combat_axe.dds', 'fWerewolfAxe' },
        { 'Spear', 'sSkillSpear', 'icons/k/combat_spear.dds', 'fWerewolfSpear' },
        { 'Athletics', 'sSkillAthletics', 'icons/k/combat_athletics.dds', 'fWerewolfAthletics' },
        { 'Enchant', 'sSkillEnchant', 'icons/k/magic_enchant.dds', 'fWerewolfEnchant' },
        { 'Destruction', 'sSkillDestruction', 'icons/k/magic_destruction.dds', 'fWerewolfDestruction', 'destruction' },
        { 'Alteration', 'sSkillAlteration', 'icons/k/magic_alteration.dds', 'fWerewolfAlteration', 'alteration' },
        { 'Illusion', 'sSkillIllusion', 'icons/k/magic_illusion.dds', 'fWerewolfIllusion', 'illusion' },
        { 'Conjuration', 'sSkillConjuration', 'icons/k/magic_conjuration.dds', 'fWerewolfConjuration', 'conjuration' },
        { 'Mysticism', 'sSkillMysticism', 'icons/k/magic_mysticism.dds', 'fWerewolfMysticism', 'mysticism' },
        { 'Restoration', 'sSkillRestoration', 'icons/k/magic_restoration.dds', 'fWerewolfRestoration', 'restoration' },
        { 'Alchemy', 'sSkillAlchemy', 'icons/k/magic_alchemy.dds', 'fWerewolfAlchemy' },
        { 'Unarmored', 'sSkillUnarmored', 'icons/k/magic_unarmored.dds', 'fWerewolfUnarmored' },
        { 'Security', 'sSkillSecurity', 'icons/k/stealth_security.dds', 'fWerewolfSecurity' },
        { 'Sneak', 'sSkillSneak', 'icons/k/stealth_sneak.dds', 'fWerewolfSneak' },
        { 'Acrobatics', 'sSkillAcrobatics', 'icons/k/stealth_acrobatics.dds', 'fWerewolfAcrobatics' },
        { 'LightArmor', 'sSkillLightarmor', 'icons/k/stealth_lightarmor.dds', 'fWerewolfLightarmor' },
        { 'ShortBlade', 'sSkillShortblade', 'icons/k/stealth_shortblade.dds', 'fWerewolfShortblade' },
        { 'Marksman', 'sSkillMarksman', 'icons/k/stealth_marksman.dds', 'fWerewolfMarksman' },
        { 'Mercantile', 'sSkillMercantile', 'icons/k/stealth_mercantile.dds', 'fWerewolfMerchantile' },
        { 'Speechcraft', 'sSkillSpeechcraft', 'icons/k/stealth_speechcraft.dds', 'fWerewolfSpeechcraft' },
        { 'Handtohand', 'sSkillHandtohand', 'icons/k/stealth_handtohand.dds', 'fWerewolfHandtohand' },
    }

    for _, value in pairs(values) do
        local id, name, icon, werewolf, school = unpack(value)
        local skill = {}

        skills[id] = skill
        skill.name = GetName(settings, name)
        skill.icon = icon
        skill.werewolfValue = AsNumber(settings[string.lower(werewolf)])

        if school then
            skill.school = {
                areaSound = school .. ' area',
                boltSound = school .. ' bolt',
                castSound = school .. ' cast',
                failureSound = 'Spell Failure ' .. school,
                hitSound = school .. ' hit',
                name = GetName(settings, 'sSchool' .. school),
                autoCalcMax = AsNumber(settings[string.lower('iAutoSpell' .. school .. 'Max')]),
            }
        end
    end

    return skills
end

local function CreateSettings(settings, fallbacks)
    local defaults = {}
    local missing = {
        -- Companion (tribunal)
        sCompanionShare = 'Companion Share',
        sCompanionWarningMessage = 'Warning message',
        sCompanionWarningButtonOne = 'Button 1',
        sCompanionWarningButtonTwo = 'Button 2',
        sProfitValue = 'Profit Value',
        sTeleportDisabled = 'Teleport disabled',
        sLevitateDisabled = 'Levitate disabled',
        -- Missing in unpatched MW 1.0
        sDifficulty = 'Difficulty',
        fDifficultyMult = 5,
        sAuto_Run = 'Auto Run',
        sServiceRefusal = 'Service Refusal',
        sNeedOneSkill = 'Need one skill',
        sNeedTwoSkills = 'Need two skills',
        sEasy = 'Easy',
        sHard = 'Hard',
        sDeleteNote = 'Delete Note',
        sEditNote = 'Edit Note',
        sAdmireSuccess = 'Admire Success',
        sAdmireFail = 'Admire Fail',
        sIntimidateSuccess = 'Intimidate Success',
        sIntimidateFail = 'Intimidate Fail',
        sTauntSuccess = 'Taunt Success',
        sTauntFail = 'Taunt Fail',
        sBribeSuccess = 'Bribe Success',
        sBribeFail = 'Bribe Fail',
        fNPCHealthBarTime = 5,
        fNPCHealthBarFade = 1,
        fFleeDistance = 3000,
        sMaxSale = 'Max Sale',
        sAnd = 'and',
        -- Werewolf (BM)
        fWereWolfRunMult = 1.3,
        fWereWolfSilverWeaponDamageMult = 2,
        iWerewolfFightMod = 100,
        iWereWolfFleeMod = 100,
        iWereWolfLevelToAttack = 20,
        iWereWolfBounty = 1000,
        fCombatDistanceWerewolfMod = 0.3,
    }

    for key, value in pairs(missing) do
        if settings[string.lower(key)] == nil then
            defaults[key] = value
        end
    end

    for key, value in pairs(fallbacks) do
        defaults[key] = value
    end

    return defaults
end

local function CreateEffectNames(settings, effectKeys)
    local names = {}

    for id, key in pairs(effectKeys) do
        names[id] = GetName(settings, key)
    end

    return names
end

local function CreateWeather(settings, values)
    local weathers = {
        { "Clear", 1, 0 },
        { "Cloudy", 0.9, 0 },
        { "Foggy", 0.2, 30 },
        { "Overcast", 0.7, 0 },
        { "Rain", 0.5, 10 },
        { "Thunderstorm", 0.5, 20 },
        { "Ashstorm", 0.2, 50, 'meshes/ashcloud.nif' },
        { "Blight", 0.2, 60, 'meshes/blightcloud.nif' },
        { "Snow", 0.5, 40, 'meshes/snow.nif' },
        { "Blizzard", 0.16, 70, 'meshes/blizzard.nif' },
    }
    local commaString = values.color.commaString
    local function GetColor(id)
        local ok, color = pcall(commaString, settings[string.lower(id)])
        if not ok then
            return values.color.rgba(0.5, 0.5, 0.5, 1)
        end
        return color
    end

    local function GetFloat(id)
        return AsNumber(settings[string.lower(id)])
    end

    local function GetString(id, fallback)
        local v = settings[string.lower(id)]
        if type(v) ~= 'string' or v == '' then
            return fallback or ''
        end
        return v
    end

    local function GetBool(id)
        return AsNumber(settings[string.lower(id)]) ~= 0
    end

    local function GetInterpolatorColor(name, color, time)
        return GetColor(('Weather_%s_%s_%s_Color'):format(name, color, time))
    end

    local function GetColorInterpolator(name, color)
        return {
            sunrise = GetInterpolatorColor(name, color, 'Sunrise'),
            day = GetInterpolatorColor(name, color, 'Day'),
            sunset = GetInterpolatorColor(name, color, 'Sunset'),
            night = GetInterpolatorColor(name, color, 'Night'),
        }
    end

    local rainSpeed = GetFloat('Weather_Precip_Gravity')
    local rainRipples = GetBool('Weather_Rain_Ripples')
    local snowRipples = GetBool('Weather_Snow_Ripples')
    local records = {}
    for index, table in ipairs(weathers) do
        local recordId, dlFactor, dlOffset, particleEffect = unpack(table)
        local fogDepthDay = GetFloat(('Weather_%s_Land_Fog_Day_Depth'):format(recordId))
        local fogDepthNight = GetFloat(('Weather_%s_Land_Fog_Night_Depth'):format(recordId))
        local windSpeed = GetFloat(('Weather_%s_Wind_Speed'):format(recordId))
        local stormThreshold = settings.fstromwindspeed or 0.8
        local rainEntranceSpeed = GetFloat(('Weather_%s_Rain_Entrance_Speed'):format(recordId))
        local cloudsMaximumPercent = GetFloat(('Weather_%s_Clouds_Maximum_Percent'):format(recordId))
        local weather = {
            scriptId = index - 1,
            name = recordId,
            particleEffect = particleEffect,
            skyColor = GetColorInterpolator(recordId, 'Sky'),
            fogColor = GetColorInterpolator(recordId, 'Fog'),
            ambientColor = GetColorInterpolator(recordId, 'Ambient'),
            sunColor = GetColorInterpolator(recordId, 'Sun'),
            landFogDepth = {
                sunrise = fogDepthDay,
                day = fogDepthDay,
                sunset = fogDepthDay,
                night = fogDepthNight,
            },
            sunDiscSunsetColor = GetColor(('Weather_%s_Sun_Disc_Sunset_Color'):format(recordId)),
            windSpeed = windSpeed,
            cloudSpeed = GetFloat(('Weather_%s_Cloud_Speed'):format(recordId)),
            glareView = GetFloat(('Weather_%s_Glare_View'):format(recordId)),
            rainSpeed = rainSpeed,
            rainEntranceSpeed = rainEntranceSpeed > 0 and rainEntranceSpeed or nil,
            rainMaxRaindrops = GetFloat(('Weather_%s_Max_Raindrops'):format(recordId)),
            rainDiameter = GetFloat(('Weather_%s_Rain_Diameter'):format(recordId)),
            rainThreshold = GetFloat(('Weather_%s_Rain_Threshold'):format(recordId)),
            rainMinHeight = GetFloat(('Weather_%s_Rain_Height_Min'):format(recordId)),
            rainMaxHeight = GetFloat(('Weather_%s_Rain_Height_Max'):format(recordId)),
            cloudsMaximumPercent = cloudsMaximumPercent > 0 and cloudsMaximumPercent or nil,
            isStorm = windSpeed > stormThreshold or recordId == 'Ashstorm' or recordId == 'Blight' or recordId == 'Blizzard',
            cloudTexture = GetString(('Weather_%s_Cloud_Texture'):format(recordId)),
            distantLandFogFactor = dlFactor,
            distantLandFogOffset = dlOffset,
            thunderSoundID = {
                GetString(('Weather_%s_Thunder_Sound_ID_0'):format(recordId)),
                GetString(('Weather_%s_Thunder_Sound_ID_1'):format(recordId)),
                GetString(('Weather_%s_Thunder_Sound_ID_2'):format(recordId)),
                GetString(('Weather_%s_Thunder_Sound_ID_3'):format(recordId)),
            },
            ambientLoopSoundID = GetString(('Weather_%s_Ambient_Loop_Sound_ID'):format(recordId)),
            transitionDelta = GetFloat(('Weather_%s_Transition_Delta'):format(recordId)),
            thunderFrequency = GetFloat(('Weather_%s_Thunder_Frequency'):format(recordId)),
            thunderThreshold = GetFloat(('Weather_%s_Thunder_Threshold'):format(recordId)),
            flashDecrement = GetFloat(('Weather_%s_Flash_Decrement'):format(recordId)),
        }
        if weather.ambientLoopSoundID == 'None' then
            weather.ambientLoopSoundID = nil
        end
        if GetBool(('Weather_%s_Using_Precip'):format(recordId)) then
            weather.rainEffect = 'meshes/raindrop.nif'
            weather.rainLoopSoundID = GetString(('Weather_%s_Rain_Loop_Sound_ID'):format(recordId), 'rain')
            if weather.rainLoopSoundID == 'None' then
                weather.rainLoopSoundID = nil
            end
            weather.hasRipples = rainRipples
            weather.isOccluded = true
        elseif recordId == 'Snow' then
            weather.hasRipples = snowRipples
            weather.isOccluded = true
        end
        -- Morrowind deliberately rotates the blizzard mesh, so should we.
        if recordId == 'Blizzard' then
            weather.stormParticleRotation = values.vector3(-1, 0, 0)
        end
        weather.canUseTorches = (not weather.rainEffect and not particleEffect) or recordId == 'Ashstorm'
        records[recordId] = weather
    end

    return records
end

-- Publish immutable metadata separately from the renderer drafts.
local function WeatherProfiles(drafts, settings)
    local byId = {}
    local ordered = {}

    for id, draft in drafts do
        local rate = draft.transitionDelta
        local profile = table.freeze({
            RecordId = id,
            SunriseHour = settings.weather_sunrise_time,
            SunsetHour = settings.weather_sunset_time,
            SunriseDuration = settings.weather_sunrise_duration,
            SunsetDuration = settings.weather_sunset_duration,
            ScriptId = draft.scriptId,
            TransitionSeconds = if rate > 0 then 1 / rate else 1 / (if draft.isStorm or id == 'Thunderstorm' then 0.03 else 0.015),
            WindSpeed = draft.windSpeed,
            IsStorm = draft.isStorm,
            ThunderSounds = table.freeze(table.clone(draft.thunderSoundID)),
            ThunderFrequency = draft.thunderFrequency,
            ThunderThreshold = draft.thunderThreshold,
            FlashDecrement = draft.flashDecrement,
            FromRedMountain = id == 'Ashstorm' or id == 'Blight',
            RainThreshold = draft.rainThreshold,
            CloudBlendLimit = draft.cloudsMaximumPercent or 1,
            CloudTexture = draft.cloudTexture,
            ParticleEffect = draft.particleEffect,
            RainEffect = draft.rainEffect,
            AmbientSound = draft.ambientLoopSoundID,
            RainSound = draft.rainLoopSoundID,
            Glare = draft.glareView,
        })

        ordered[draft.scriptId + 1] = profile
        byId[string.lower(id)] = profile
    end

    table.freeze(ordered)
    table.freeze(byId)

    local collection = {}

    function collection:Get(id)
        return byId[string.lower(id)]
    end

    function collection:GetAll()
        return ordered
    end

    return collection
end

local function FreezeRecords(records)
    for _, value in pairs(records) do
        if type(value) == 'table' then
            FreezeRecords(value)
        end
    end

    return table.freeze(records)
end

return function(settings, fallbacks, effectKeys, values)
    local attributes = CreateAttributes(settings)
    local skills = CreateSkills(settings)
    local defaults = CreateSettings(settings, fallbacks)
    local merged = table.clone(settings)

    for key, value in pairs(defaults) do
        merged[string.lower(key)] = value
    end

    local weathers = CreateWeather(merged, values)

    return FreezeRecords({
        attributes = attributes,
        skills = skills,
        gameSettings = defaults,
        magicEffects = CreateEffectNames(merged, effectKeys),
        weathers = weathers,
        WeatherProfiles = WeatherProfiles(weathers, merged),
        WeatherHours = AsNumber(merged.weather_hours_between_weather_changes),
        doors = {
            prisonmarker = { model = 'meshes/marker_prison.nif' },
        },
        statics = {
            divinemarker = { model = 'meshes/marker_divine.nif' },
            doormarker = { model = 'meshes/marker_arrow.nif' },
            northmarker = { model = 'meshes/marker_north.nif' },
            templemarker = { model = 'meshes/marker_temple.nif' },
            travelmarker = { model = 'meshes/marker_travel.nif' },
        },
    })
end
