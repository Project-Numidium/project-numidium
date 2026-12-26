local Services = Numidium.Services
local Records = Numidium.Morrowind.Records
local Vector3 = Numidium.Vector3
local Renderer = Services.RenderService
local Projectiles = Services.ProjectileService
local ProjectileVisuals = {}

local function Color(effect)
    return Vector3.new(effect.Red, effect.Green, effect.Blue) / 255
end

local function Physical(id)
    local weapon = Records.Weapons:Get(id)

    if not weapon or weapon.Model == '' then
        return
    end

    local model = Renderer:CreateModel(weapon.Model)
    local enchantment = weapon.EnchantmentId and weapon.EnchantmentId ~= '' and Records.Enchantments:Get(weapon.EnchantmentId)
    local first = enchantment and enchantment.Effects[1]
    local effect = first and Records.MagicEffects:Get(first.EffectId)

    if effect then
        model:SetGlow(Color(effect))
    end

    return model
end

local function Magic(ids, origin, velocity)
    local effects, parts, sounds = {}, {}, {}
    local light = Vector3.new(0, 0, 0)

    for id in ids:gmatch('[^,]+') do
        local effect = Records.MagicEffects:Get(id)
        if effect then
            local part = Records.Weapons:Get(if effect.BoltId == '' then 'VFX_DefaultBolt' else effect.BoltId)

            if part then
                table.insert(effects, effect)
                table.insert(parts, part)
                light += Color(effect)
                local sound = if effect.BoltSoundId == '' then effect.SchoolId .. ' bolt' else effect.BoltSoundId
                sounds[sound] = true
            end
        end
    end

    if #parts == 0 then
        return
    end

    local multiple = #parts > 1 and Records.Weapons:Get('VFX_Multiple' .. #parts)
    local model = if multiple then Renderer:CreateModel(multiple.Model)
        else Renderer:CreateModel(parts[1].Model, effects[1].ParticleTexture)

    if multiple then
        for index, part in parts do
            model:Attach(string.format('Dummy%02d', index), part.Model)
        end
    end

    model:SetPose(origin, velocity, 0)
    model:SetLight(light / #parts, 66)

    for sound in sounds do
        model:LoopSound(sound)
    end

    return model
end

local function Draw(shot)
    local position, velocity = Projectiles:Sample(shot.Flight, shot.Time)
    local age = shot.Age + shot.Time

    shot.Model:SetPose(position, velocity, age, if shot.Magic then -2 * math.pi * age else 0)
end

function ProjectileVisuals.Mount()
    local active = {}

    local function Remove(actor, key)
        local slots = active[actor]
        local shot = slots and slots[key]

        if shot then
            shot.Model:Destroy()
            slots[key] = nil

            if not next(slots) then
                active[actor] = nil
            end
        end
    end

    local function Launch(actor, key, visual, x, y, z, motion, magic)
        Remove(actor, key)
        local fields = string.split(motion, ' ')
        local remaining = tonumber(fields[5])

        if remaining <= 0 or not actor or not actor.IsValid then
            return
        end

        local origin = Vector3.new(x, y, z)
        local velocity = Vector3.new(tonumber(fields[1]), tonumber(fields[2]), tonumber(fields[3]))
        local acceleration = Vector3.new(0, 0, tonumber(fields[4]))
        local age = tonumber(fields[6])
        local model = if magic then Magic(visual, origin, velocity) else Physical(visual)

        if not model then
            return
        end

        -- Use the same launch point even when the local actor pose trails replication.
        local shot = {
            Flight = Projectiles:Create(origin, velocity, acceleration, 0, remaining),
            Model = model,
            Time = 0,
            Age = age,
            Magic = magic,
        }

        active[actor] = active[actor] or {}
        active[actor][key] = shot
        Draw(shot)
    end

    local function Impact(actor, key, kind, x, y, z, areas)
        Remove(actor, key)

        local position = Vector3.new(x, y, z)
        if kind == 'Water' then
            Renderer:EmitWaterRipple(position)
        end

        for id, area in areas:gmatch('([^,:]+):(%d+),') do
            local effect = Records.MagicEffects:Get(id)
            if effect then
                local visual = Records.Statics:Get(if effect.AreaId == '' then 'VFX_DefaultArea' else effect.AreaId)
                if visual then
                    Renderer:PlayEffectAt(visual.Model, position, 2 * tonumber(area), effect.ParticleTexture)
                end

                local sound = if effect.AreaSoundId == '' then effect.SchoolId .. ' area' else effect.AreaSoundId
                Services.SoundService:PlaySoundAt(sound, position)
            end
        end
    end

    Services.ReplicationService:GetEvent('Numidium.ProjectileLaunch').OnClientEvent:Connect(Launch)
    Services.ReplicationService:GetEvent('Numidium.ProjectileImpact').OnClientEvent:Connect(Impact)
    Services.RunService.PreRender:Connect(function(delta)
        if Services.UIService:IsPaused() then
            return
        end

        for actor, slots in active do
            for key, shot in slots do
                shot.Time += delta

                if not actor.IsValid or shot.Time >= shot.Flight.Remaining then
                    Remove(actor, key)
                else
                    Draw(shot)
                end
            end
        end
    end)
    Services.RunService.Stopping:Connect(function()
        for actor, slots in active do
            for key in slots do
                Remove(actor, key)
            end
        end
    end)
end

return ProjectileVisuals
