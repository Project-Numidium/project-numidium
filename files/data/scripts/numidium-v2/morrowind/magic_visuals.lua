local Services = Numidium.Services
local Records = Numidium.Morrowind.Records
local continuousVfx = 0x20

local MagicVisuals = {}
MagicVisuals.__index = MagicVisuals

function MagicVisuals.new(animator)
    local self = setmetatable({}, MagicVisuals)
    self.Animator = animator
    self.Actor = animator.Actor

    return self
end

function MagicVisuals:PlayCast()
    local spell = self.Actor:GetAttribute('CastSpell')
    local enchantment = self.Actor:GetAttribute('CastEnchantment')
    local source = (spell and Records.Spells:Get(spell)) or (enchantment and Records.Enchantments:Get(enchantment))

    if not source then
        return
    end

    -- Morrowind plays each distinct cast model and its sound once per cast.
    local played = {}
    local lastEffect

    for _, entry in source.Effects do
        local effect = Records.MagicEffects:Get(entry.EffectId)

        if not effect then
            continue
        end

        lastEffect = effect
        local id = if effect.CastingId == '' then 'VFX_DefaultCast' else effect.CastingId
        local visual = Records.Statics:Get(id)

        if not visual or visual.Model == '' then
            continue
        end

        local model = string.lower(visual.Model)

        if played[model] then
            continue
        end

        played[model] = true
        self.Animator:PlayEffect(model, nil, effect.ParticleTexture)

        local sound = if effect.CastSoundId == '' then effect.SchoolId .. ' Cast' else effect.CastSoundId
        Services.SoundService:PlaySoundOn(sound, self.Actor)
    end

    -- The final effect supplies the particles for both hands, even if its cast model was shared.
    local hands = Records.Statics:Get('VFX_Hands')

    if lastEffect and hands then
        self.Animator:PlayEffect(hands.Model, 'Bip01 L Hand', lastEffect.ParticleTexture)
        self.Animator:PlayEffect(hands.Model, 'Bip01 R Hand', lastEffect.ParticleTexture)
    end
end

local function PlayHitModel(animator, effect, loopKey)
    local id = if effect.HitId == '' then 'VFX_DefaultHit' else effect.HitId
    local visual = Records.Statics:Get(id)

    if visual and visual.Model ~= '' then
        animator:PlayEffect(visual.Model, nil, effect.ParticleTexture, loopKey)
    end
end

-- Every applied effect gets its own hit. The sound manager replaces an identical
-- sound on the same actor, while distinct sounds and particle systems can overlap.
function MagicVisuals.OnHit(actor, effectId)
    local effect = Records.MagicEffects:Get(effectId)

    if not effect then
        return
    end

    local sound = if effect.HitSoundId == '' then effect.SchoolId .. ' hit' else effect.HitSoundId
    local animator = actor.Animator

    if not animator then
        Services.SoundService:PlaySoundAt(sound, actor.Position)
        return
    end

    Services.SoundService:PlaySoundOn(sound, actor)

    if not bit32.btest(effect.Flags, continuousVfx) then
        PlayHitModel(animator, effect)
    end
end

-- Continuous effects also need to appear when an actor enters view mid-spell.
function MagicVisuals:UpdateLoops(deathFinished)
    local ids = if deathFinished then nil else self.Actor:GetAttribute('LoopingMagicEffects')

    if ids == self.LoopIds then
        return
    end

    self.LoopIds = ids
    local active = {}

    for id in string.gmatch(ids or '', '%S+') do
        active[id] = true

        if not self.Loops or not self.Loops[id] then
            local effect = Records.MagicEffects:Get(id)

            if effect then
                PlayHitModel(self.Animator, effect, id)
            end
        end
    end

    for id in self.Loops or {} do
        if not active[id] then
            self.Animator:StopEffect(id)
        end
    end

    self.Loops = active
end

return MagicVisuals
