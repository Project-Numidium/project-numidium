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

function Attacks.new(combat, simulation)
    local self = setmetatable({}, Attacks)
    self.Combat = combat
    self.Simulation = simulation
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
    if not actor:IsA('NPC') or actor:GetAttribute('InCombat') or not actor.Inventory then
        return
    end

    local native = self.Combat.Native
    local armor, ammunition, weapons = {}, {}, {}

    native.Inventory:Resolve(actor.Inventory, opponent:GetAttribute('Level') or 1)

    for _, item in actor.Inventory:GetItems() do
        if item.EquippedSlot or item.Condition == 0 or item.Script ~= '' then
            continue
        end

        if item:IsA('Weapon') then
            local data = native.Stats(item)

            if data.Type == 12 or data.Type == 13 then
                ammunition[data.Type] = item
            elseif groups[data.Type] then
                table.insert(weapons, {Item = item, Data = data})
            end
        elseif item:IsA('Armor') and item.Record then
            local slot = native.Equipment.GetSlots(item, native.Enum)[1]
            local rating = native.Stats(item).Armor or 0

            if slot and (not armor[slot] or rating > armor[slot].Rating) then
                armor[slot] = {Item = item, Rating = rating}
            end
        end
    end

    local best, ammo
    local bestScore = 0

    for _, choice in weapons do
        local data = choice.Data
        local projectile = if data.Type == 9 or data.Type == 10 then ammunition[data.Type + 3] else nil

        if not projectile and (data.Type == 9 or data.Type == 10) then
            continue
        end

        local score = math.max(data.Max, data.SlashMax or 0, data.ThrustMax or 0) * (data.Speed or 1)

        if score > bestScore then
            best, ammo = choice.Item, projectile
            bestScore = score
        end
    end

    local equipment = actor.Equipment

    if best and not equipment:GetItem('CarriedRight') then
        if ammo and not equipment:GetItem('Ammunition') then
            native.Inventory:Execute(actor, 'Equip', ammo, nil, nil, 'Ammunition')
        end

        native.Inventory:Execute(actor, 'Equip', best, nil, nil, 'CarriedRight')
    end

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

    for _, event in self.Simulation:GetAnimationEvents(attack.Path, start, stop) do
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
        local keys = self.Simulation:GetAnimationKeys(path, group)

        if keys.start and keys.stop and keys.stop > keys.start then
            table.insert(options, {Group = group, Keys = keys, Index = index})
        end
    end

    return options
end

function Attacks:ChooseAnimation(attack, direction)
    local data = attack.Data
    local stats = if attack.Weapon and attack.Actor:IsA('Creature') then self.Combat.Native.Stats(attack.Actor) else data
    local path = self.Combat.Native.AnimationPath(attack.Actor, stats)

    if attack.Actor:IsA('Creature') and not attack.Weapon then
        local swimming = attack.Actor.IsSwimming
        local options = self:CreatureClips(path, if swimming then 'swimattack' else 'attack')

        if swimming and #options == 0 then
            options = self:CreatureClips(path, 'attack')
        end

        if #options > 0 or not data.Bipedal then
            local choice = if #options > 0 then options[math.random(#options)] else nil

            attack.Group = if choice then choice.Group else 'attack1'
            attack.Index = if choice then choice.Index else 1
            attack.Keys = if choice then choice.Keys else {}
            attack.Path = path
            attack.Kind = 'natural'
            return
        end
    end

    local group = groups[data.Type] or 'handtohand'
    local keys = self.Simulation:GetAnimationKeys(path, group)

    if not next(keys) and path ~= 'meshes/xbase_anim.kf' then
        path = 'meshes/xbase_anim.kf'
        keys = self.Simulation:GetAnimationKeys(path, group)
    end

    if not next(keys) and fallbackGroups[group] then
        group = fallbackGroups[group]
        keys = self.Simulation:GetAnimationKeys(path, group)
    end

    attack.Group = group
    attack.Keys = keys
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

function Attacks:PlayCastAnimation(actor, duration, range, spellId, enchantmentId)
    if self.Simulation:PlayAnimation(actor, 'spellcast', duration, nil, 2) then
        actor:SetAttribute('CastRange', range, true)
        actor:SetAttribute('CastSpell', spellId, true)
        actor:SetAttribute('CastEnchantment', enchantmentId, true)
    end
end

function Attacks:BeginCast(actor, target, id, touch)
    if self.Active[actor] or (actor:GetAttribute('AnimationPriority') or 0) >= 2 then
        return false
    end

    local path = self.Combat.Native.AnimationPath(actor, self.Combat.Native.Stats(actor))
    local keys = self.Simulation:GetAnimationKeys(path, 'spellcast')
    local range = if touch then 'touch' else 'target'
    local start, stop = keys[range .. ' start'], keys[range .. ' stop']
    local release = keys[range .. ' release']
    local duration = if start and stop and stop > start then math.min(30, stop - start) else 0.9

    local cast = {
        Actor = actor,
        Target = target,
        Cell = actor.Parent,
        Group = 'spellcast',
        Path = path,
        Spell = id,
        Released = true,
        Speed = 1,
        Elapsed = 0,
        HitAt = if release and start then math.clamp(release - start, 0, duration) else duration * 0.5,
        EndAt = duration,
    }

    self.Active[actor] = cast
    self:QueueSounds(cast, start, stop)
    self:PlayCastAnimation(actor, duration, range, id)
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
        Ranged = weapon and data.Type >= 9,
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
        self.Simulation:PlayAnimation(actor, attack.Group, attack.EndAt, nil, 2)
    else
        actor:SetAttribute('AttackPhase', 'Windup', true)
        self.Simulation:PlayAnimation(actor, attack.Group, 3600, nil, 2)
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
        self.Simulation:PlaySound3D(actor, 'Weapon Swish', 0.98 + strength * 0.02, 0.75 + strength * 0.4)
    end

    actor:SetAttribute('AttackStrength', strength, true)
    actor:SetAttribute('AttackPhase', 'Strike', true)
    self.Simulation:PlayAnimation(actor, attack.Group, math.max(0.01, attack.EndAt), nil, 2)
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
    for _, key in {'AttackPhase', 'AttackType', 'AttackStrength', 'AttackSpeed', 'CastRange', 'CastSpell', 'CastEnchantment'} do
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
        return not target.IsValid or target:GetAttribute('Dead') or actor.Parent ~= target.Parent
            or actor:GetAttribute('PlayerMagicDisabled') or not self.Combat.Native.CanInteract(actor, target)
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

            self.Simulation:PlaySound3D(actor, sound.Id, sound.Volume, sound.Pitch)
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
                self.Combat.Magic:Cast(actor, attack.Target, 'Cast', attack.Spell)
            else
                self.Combat:Attack(attack)
            end

            if not attack.Spell and not attack.Index and not attack.Ranged then
                actor:SetAttribute('AttackPhase', 'Recovery', true)
                self.Simulation:PlayAnimation(actor, attack.Group, math.max(0.01, attack.EndAt - attack.HitAt), nil, 2)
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
