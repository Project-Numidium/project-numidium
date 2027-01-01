-- Only SERVER advances attacks. CLIENT receives phase changes and seeks the matching key range.
local Records = ...
local Attacks = {}
Attacks.__index = Attacks

local directions = {'chop', 'slash', 'thrust'}
local soundTypes = {moan = 4, roar = 5, scream = 6}
local groups = {
    [0] = 'shortbladeonehand', 'weapononehand', 'weapontwohand', 'bluntonehand',
    'blunttwohand', 'weapontwowide', 'weapontwowide', 'bluntonehand', 'blunttwohand',
    'bowandarrow', 'crossbow', 'throwweapon',
}
local fallbackGroups = {
    shortbladeonehand = 'weapononehand',
    bluntonehand = 'weapononehand',
    blunttwohand = 'weapontwohand',
    weapontwowide = 'weapontwohand',
    bowandarrow = 'weapononehand',
    crossbow = 'weapononehand',
    throwweapon = 'weapononehand',
}

function Attacks.new(combat)
    local self = setmetatable({}, Attacks)
    self.Combat = combat
    self.Active = {}
    self.Recovered = {}

    return self
end

function Attacks.BestDirection(data)
    if not data.Type then
        return directions[math.random(3)]
    end

    local chop = data.Min + data.Max
    local slash = (data.SlashMin or 0) + (data.SlashMax or 0)
    local thrust = (data.ThrustMin or 0) + (data.ThrustMax or 0)

    if slash == chop and slash == thrust then
        return 'slash'
    elseif thrust >= chop and thrust >= slash then
        return 'thrust'
    end

    return if slash >= chop then 'slash' else 'chop'
end

function Attacks:PrepareEquipment(actor, opponent)
    if actor.ClassName == 'Actor' or actor:GetAttribute('InCombat') or not actor.Inventory then
        return
    end

    local native = self.Combat.Native
    local armor = {}

    native.Inventory:Resolve(actor.Inventory, opponent:GetAttribute('Level') or 1)

    for _, item in actor.Inventory:GetItems() do
        if item.EquippedSlot or item.Condition == 0 or item.Script ~= '' then
            continue
        end

        if actor:IsA('NPC') and item:IsA('Armor') and item.Record then
            local slot = native.Equipment.GetSlots(item, native.Enum)[1]
            local rating = native.Stats(item).Armor or 0

            if slot and (not armor[slot] or rating > armor[slot].Rating) then
                armor[slot] = {Item = item, Rating = rating}
            end
        end
    end

    local equipment = actor.Equipment

    for slot, choice in armor do
        if not equipment:GetItem(slot) then
            native.Inventory:Execute(actor, 'Equip', choice.Item, nil, nil, slot)
        end
    end
end

function Attacks:ResolveSound(actor, name)
    local kind = soundTypes[name]

    if not kind then
        return nil
    end

    if not self.Generators then
        self.Generators = {}

        for _, record in Records.SoundGenerators:GetAll() do
            local id = string.lower(record.CreatureId)
            local groups = self.Generators[id] or {}

            groups[record.Type] = groups[record.Type] or {}
            table.insert(groups[record.Type], record.SoundId)
            self.Generators[id] = groups
        end
    end

    local id = string.lower(self.Combat.Native.RecordId(actor))
    local sounds = (self.Generators[id] or {})[kind] or (self.Generators[''] or {})[kind]

    return if sounds then sounds[math.random(#sounds)] else nil
end

function Attacks:QueueSounds(attack, start, stop)
    if not start or not stop or not attack.Actor:IsA('Creature') then
        return
    end

    attack.Sounds = {}
    attack.NextSound = 1

    for _, event in self.Combat.Animation:GetAnimationEvents(attack.Path, start, stop) do
        local sound = event.Text:match('^sound: (.+)')
        local name, volume, pitch = event.Text:match('^soundgen: (%S+)%s*(%S*)%s*(%S*)')

        if name then
            sound = self:ResolveSound(attack.Actor, name)
        end

        if sound and sound ~= '' then
            table.insert(attack.Sounds, {
                Time = (event.Time - start) / attack.Speed,
                Id = sound,
                Volume = tonumber(volume) or 1,
                Pitch = tonumber(pitch) or 1,
            })
        end
    end
end

function Attacks:CreatureClips(path, prefix)
    local options = {}

    for index = 1, 3 do
        local group = prefix .. index
        local keys = self.Combat.Animation:GetAnimationKeys(path, group)

        if keys.start and keys.stop and keys.stop > keys.start then
            table.insert(options, {Group = group, Keys = keys, Index = index})
        end
    end

    return options
end

function Attacks:NaturalClip(actor, path)
    local options = self:CreatureClips(path, if actor.IsSwimming then 'swimattack' else 'attack')

    if actor.IsSwimming and #options == 0 then
        options = self:CreatureClips(path, 'attack')
    end

    return if #options > 0 then options[math.random(#options)] else nil
end

function Attacks:WeaponKeys(path, group)
    local keys = self.Combat.Animation:GetAnimationKeys(path, group)

    if not next(keys) and path ~= 'meshes/xbase_anim.kf' then
        path = 'meshes/xbase_anim.kf'
        keys = self.Combat.Animation:GetAnimationKeys(path, group)
    end

    if not next(keys) and fallbackGroups[group] then
        group = fallbackGroups[group]
        keys = self.Combat.Animation:GetAnimationKeys(path, group)
    end

    return group, keys, path
end

function Attacks:EquipmentTime(actor, stance, action)
    local stats = self.Combat.Native.Stats(actor)
    local group = 'spellcast'

    if stance == 'Weapon' then
        local item = actor.Equipment:GetItem('CarriedRight')
        group = if item then groups[self.Combat.Native.Stats(item).Type] else 'handtohand'
    end

    if not group or (actor:IsA('Creature') and not stats.Bipedal and (group == 'spellcast' or group == 'handtohand')) then
        return 0
    end

    local _, keys = self:WeaponKeys(self.Combat.Native.AnimationPath(actor, stats), group)
    local start, stop = keys[action .. ' start'], keys[action .. ' stop']

    return if start and stop then math.clamp(stop - start, 0, 30) else 0
end

function Attacks:ChooseAnimation(attack, direction)
    local data = attack.Data
    local stats = if attack.Weapon and attack.Actor:IsA('Creature') then self.Combat.Native.Stats(attack.Actor) else data
    local path = self.Combat.Native.AnimationPath(attack.Actor, stats)

    if attack.Actor:IsA('Creature') and not attack.Weapon then
        local choice = self:NaturalClip(attack.Actor, path)

        if choice or not data.Bipedal then
            attack.Group = if choice then choice.Group else 'attack1'
            attack.Index = if choice then choice.Index else 1
            attack.Keys = if choice then choice.Keys else {}
            attack.Path = path
            attack.Kind = 'natural'
            return
        end
    end

    attack.Group, attack.Keys, attack.Path = self:WeaponKeys(path, groups[data.Type] or 'handtohand')
    attack.Kind = if attack.Ranged then 'shoot' elseif direction == 'best' then Attacks.BestDirection(data) else direction
end

function Attacks.Interval(attack, first, last, fallback)
    local prefix = if attack.Index then '' else attack.Kind .. ' '
    local start = attack.Keys[prefix .. first]
    local finish = attack.Keys[prefix .. last]

    if start and finish and finish >= start then
        return math.min(30, finish - start) / attack.Speed
    end

    return fallback / attack.Speed
end

function Attacks.CanReadyWeapon(actor)
    if actor:GetAttribute('PlayerFightingDisabled') then
        return false
    end

    -- Characters that skip the tutorial have no inventory menu flag.
    return actor.ClassName ~= 'Actor' or actor:GetAttribute('InventoryMenuEnabled') ~= false
end

local castRanges = {[0] = 'self', [1] = 'touch', [2] = 'target'}

function Attacks:BeginCast(actor, target, id)
    if self.Active[actor] or (actor:GetAttribute('AnimationPriority') or 0) >= 2 then
        return false
    end

    local magic = self.Combat.Magic
    local source = magic:StartSpell(actor, id)

    if not source then
        return false
    end

    local range = castRanges[source.Effects[1].Range]
    local stats = self.Combat.Native.Stats(actor)
    local path = self.Combat.Native.AnimationPath(actor, stats)
    local group = 'spellcast'
    local keys = self.Combat.Animation:GetAnimationKeys(path, group)
    local first, last = range .. ' start', range .. ' stop'
    local release = keys[range .. ' release']

    if not keys[first] or not keys[last] or keys[last] <= keys[first] then
        if actor:IsA('Creature') and not stats.Bipedal then
            -- Non-bipeds without the requested range cast immediately while
            -- playing a natural attack. Its physical hit key must not fire.
            local clip = self:NaturalClip(actor, path)

            if clip then
                group, keys = clip.Group, clip.Keys
                first, last, release = 'start', 'stop', nil
            end
        elseif path ~= 'meshes/xbase_anim.kf' then
            path = 'meshes/xbase_anim.kf'
            keys = self.Combat.Animation:GetAnimationKeys(path, group)
            release = keys[range .. ' release']
        end
    end

    local start, stop = keys[first], keys[last]

    if not start or not stop or stop <= start then
        magic:ReleaseSpell(actor, target, source)
        return not source.Fizzle
    end

    local duration = math.min(3600, stop - start)
    local hitAt = if release and release >= start and release <= stop then math.min(duration, release - start) else 0
    local cast = {
        Actor = actor,
        Target = target,
        Cell = actor.Parent,
        Group = group,
        Path = path,
        Spell = source,
        Released = true,
        Speed = 1,
        Elapsed = 0,
        HitAt = hitAt,
        EndAt = duration,
    }

    self.Active[actor] = cast
    self:QueueSounds(cast, start, stop)
    self.Combat.ActorService:PlayAnimation(actor, group, duration, nil, 2)
    actor:SetAttribute('CastRange', range, true)
    actor:SetAttribute('CastSpell', id, true)
    actor:SetAttribute('CastFizzle', source.Fizzle, true)

    if hitAt == 0 then
        cast.Hit = true
        magic:ReleaseSpell(actor, target, source)
    end

    return true
end

function Attacks:Begin(actor, direction, target, autoStrength)
    if not direction or direction == '' then
        direction = 'chop'
    elseif direction ~= 'best' and not table.find(directions, direction) then
        return false
    end

    local current = self.Active[actor]

    if current then
        -- A release commits the swing even if it hasn't reached the minimum wind-up yet.
        if autoStrength ~= nil or current.Index or current.AutoStrength == nil or current.HeldDirection then
            return false
        end

        current.HeldDirection = direction
        return true
    end

    if (actor:GetAttribute('AnimationPriority') or 0) >= 2 then
        return false
    end

    local weapon = actor.Equipment:GetItem('CarriedRight')
    local data = self.Combat.Native.Stats(weapon or actor)

    if weapon and (not groups[data.Type] or (data.Condition > 0 and weapon.Condition <= 0)) then
        return false
    end

    local attack = {
        Actor = actor,
        Cell = actor.Parent,
        Weapon = weapon,
        Data = data,
        Ranged = weapon and self.Combat.IsRangedWeapon(data.Type),
        -- Unarmed stats include the actor's movement attribute, not a weapon speed.
        Speed = if weapon then math.clamp(data.Speed or 1, 0.1, 10) else 1,
        Target = target,
        Elapsed = 0,
        AutoStrength = autoStrength,
    }

    if attack.Ranged and data.Type ~= 11 then
        local ammo = actor.Equipment:GetItem('Ammunition')
        local expected = if data.Type == 9 then 12 else 13

        if not ammo or self.Combat.Native.Stats(ammo).Type ~= expected then
            return false
        end

        attack.Ammo = ammo
    end

    self:ChooseAnimation(attack, direction)
    attack.Minimum = Attacks.Interval(attack, 'start', 'min attack', 0.13)
    attack.Maximum = math.max(attack.Minimum, Attacks.Interval(attack, 'start', 'max attack', 0.35))
    self.Active[actor] = attack

    actor:SetAttribute('AttackType', attack.Kind, true)
    actor:SetAttribute('AttackSpeed', attack.Speed, true)

    if attack.Index then
        -- Creature clips without a wind-up section run once, straight through the hit.
        attack.Strength = math.min(1, 0.1 + (autoStrength or math.random()))
        attack.HitAt = Attacks.Interval(attack, 'start', 'hit', if attack.Keys.start then 0 else 0.25)
        attack.EndAt = math.max(attack.HitAt, Attacks.Interval(attack, 'start', 'stop', 0.6))
        self:QueueSounds(attack, attack.Keys.start, attack.Keys.stop)
        attack.Released = true
        actor:SetAttribute('AttackStrength', attack.Strength, true)
        actor:SetAttribute('AttackPhase', 'Strike', true)
        self.Combat.ActorService:PlayAnimation(actor, attack.Group, attack.EndAt, nil, 2)
    else
        actor:SetAttribute('AttackPhase', 'Windup', true)
        self.Combat.ActorService:PlayAnimation(actor, attack.Group, 3600, nil, 2)
    end

    return true
end

function Attacks:StopHolding(actor)
    local attack = self.Active[actor]

    if not attack or not attack.HeldDirection then
        return false
    end

    attack.HeldDirection = nil
    return true
end

function Attacks:Release(actor, target)
    local attack = self.Active[actor]

    if not attack or attack.Released or attack.AutoStrength ~= nil then
        return false
    end

    attack.Target = target
    attack.AutoStrength = math.clamp((attack.Elapsed - attack.Minimum) / math.max(0.001, attack.Maximum - attack.Minimum), 0, 1)
    return true
end

function Attacks:Strike(attack)
    local actor = attack.Actor
    local strength = attack.AutoStrength
    local marker = if attack.Ranged then 'release' else 'hit'
    local duration = Attacks.Interval(attack, 'max attack', marker, 0.22)
    local skip = math.min(duration, Attacks.Interval(attack, 'max attack', 'min hit', 0.1)) * (1 - strength)

    attack.Released = true
    attack.Strength = strength
    attack.Elapsed = 0
    attack.HitAt = duration - skip

    if attack.Ranged then
        attack.EndAt = attack.HitAt + Attacks.Interval(attack, marker, 'follow stop', 0.35)
    else
        local size = if strength < 0.33 then 'small' elseif strength < 0.66 then 'medium' else 'large'

        attack.EndAt = attack.HitAt + Attacks.Interval(attack, size .. ' follow start', size .. ' follow stop', 0.25)
    end

    -- Thrown weapons use projectile timing but still swish like a melee weapon.
    if not attack.Ranged or attack.Data.Type == 11 then
        self.Combat.ActorService:PlaySound3D(actor, 'Weapon Swish', 0.98 + strength * 0.02, 0.75 + strength * 0.4)
    end

    actor:SetAttribute('AttackStrength', strength, true)
    actor:SetAttribute('AttackPhase', 'Strike', true)
    self.Combat.ActorService:PlayAnimation(actor, attack.Group, math.max(0.01, attack.EndAt), nil, 2)
end

function Attacks:Cancel(actor)
    local attack = self.Active[actor]
    self.Active[actor] = nil

    if not attack or not actor.IsValid then
        return false
    end

    self:ClearPose(actor, attack.Group)
    return true
end

function Attacks:ClearPose(actor, group)
    for _, key in {'AttackPhase', 'AttackType', 'AttackStrength', 'AttackSpeed', 'CastRange', 'CastSpell', 'CastFizzle'} do
        actor:SetAttribute(key, nil, true)
    end

    if not group or actor:GetAttribute('Animation') == group then
        actor:SetAttribute('Animation', nil, true)
        actor:SetAttribute('AnimationEnd', nil, true)
        actor:SetAttribute('AnimationPriority', nil)
    end
end

function Attacks:IsInterrupted(actor, attack)
    if not actor.IsValid or actor.Parent ~= attack.Cell or actor:GetAttribute('Disabled')
        or actor:GetAttribute('Dead') or actor:GetAttribute('PlayerControlsDisabled')
        or (not attack.Spell and not Attacks.CanReadyWeapon(actor)) or actor:GetAttribute('Stagger')
        or (actor:GetAttribute('Paralyze') or 0) > 0 then
        return true
    end

    if attack.Spell then
        local target = attack.Target
        local animation = actor:GetAttribute('Animation')
        return actor:GetAttribute('PlayerMagicDisabled') or (animation and animation ~= attack.Group)
            or (target and (not target.IsValid or target:GetAttribute('Dead') or actor.Parent ~= target.Parent
                or not self.Combat.Native.CanInteract(actor, target)))
    end

    if not attack.Hit then
        return (actor:GetAttribute('Fatigue') or 0) <= 0
            or (actor:GetAttribute('Animation') ~= attack.Group and not attack.Index)
            or actor.Equipment:GetItem('CarriedRight') ~= attack.Weapon
            or (attack.Ammo and actor.Equipment:GetItem('Ammunition') ~= attack.Ammo)
    end

    return false
end

function Attacks:Step(delta)
    for actor, attack in self.Active do
        if self:IsInterrupted(actor, attack) then
            self:Cancel(actor)
            continue
        end

        attack.Elapsed += delta

        while attack.Sounds and attack.Sounds[attack.NextSound] do
            local sound = attack.Sounds[attack.NextSound]

            if sound.Time > attack.Elapsed then
                break
            end

            self.Combat.ActorService:PlaySound3D(actor, sound.Id, sound.Volume, sound.Pitch)
            attack.NextSound += 1
        end

        if not attack.Released then
            local strength = attack.AutoStrength

            if strength and attack.Elapsed >= attack.Minimum + strength * (attack.Maximum - attack.Minimum) then
                self:Strike(attack)
            elseif attack.Elapsed >= attack.Maximum and actor:GetAttribute('AttackPhase') ~= 'Hold' then
                actor:SetAttribute('AttackPhase', 'Hold', true)
            end
        end

        if attack.Released and not attack.Hit and attack.Elapsed >= attack.HitAt then
            attack.Hit = true

            if attack.Spell then
                self.Combat.Magic:ReleaseSpell(actor, attack.Target, attack.Spell)
            else
                self.Combat:Attack(attack)
            end

            if not attack.Spell and not attack.Index and not attack.Ranged then
                actor:SetAttribute('AttackPhase', 'Recovery', true)
                self.Combat.ActorService:PlayAnimation(actor, attack.Group, math.max(0.01, attack.EndAt - attack.HitAt), nil, 2)
            end
        end

        if attack.EndAt and attack.Elapsed >= attack.EndAt then
            if attack.HeldDirection then
                table.insert(self.Recovered, attack)
            else
                self:Cancel(actor)
            end
        end
    end
end

-- Sample the hold after this tick's inputs so a release on the last recovery tick also counts.
function Attacks:ResumeHeldAttacks()
    for _, attack in self.Recovered do
        local actor = attack.Actor

        if self.Active[actor] == attack and self:Cancel(actor) then
            if attack.HeldDirection and actor.Equipment:GetItem('CarriedRight') == attack.Weapon then
                self.Combat:Request(actor, nil, 'Begin', attack.HeldDirection)
            end
        end
    end

    table.clear(self.Recovered)
end

return Attacks
