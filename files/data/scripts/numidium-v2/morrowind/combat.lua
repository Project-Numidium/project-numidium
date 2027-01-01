local CombatService, SimulationService, Native, Progression, Magic, settings, Crime, Vector3,
    Attacks, Detection, Targeting, Respawn, Greetings, Controller = ...

local armorSlots = {
    Cuirass = 0.3, CarriedLeft = 0.1, Helmet = 0.1, Greaves = 0.1, Boots = 0.1,
    LeftPauldron = 0.1, RightPauldron = 0.1, LeftGauntlet = 0.05, RightGauntlet = 0.05,
}
local combatSkills = {
    [0] = 'ShortBlade', 'LongBlade', 'LongBlade', 'BluntWeapon', 'BluntWeapon', 'BluntWeapon',
    'Spear', 'Axe', 'Axe', 'Marksman', 'Marksman', 'Marksman',
}

local Combat = {}
Combat.__index = Combat

function Combat.new()
    local self = setmetatable({}, Combat)
    self.Native = Native
    self.Settings = settings
    self.Simulation = SimulationService
    self.ActorService = Native.ActorService
    self.Animation = Native.Services.AnimationService
    self.WeaponSkills = combatSkills
    self.Crime = Crime
    self.Detection = Detection.new(self, settings)
    self.Notifications = Native.ReplicationService:GetEvent('Numidium.Notification')
    self.Outcomes = Native.ReplicationService:CreateEvent('Numidium.CombatOutcome')
    self.DamageEvent = Native.ReplicationService:CreateEvent('Numidium.Damage')
    self.LastDamageNotice = setmetatable({}, {__mode = 'k'})
    self.RecentTargets = {}
    self.Attacks = Attacks.new(self)
    self.Targeting = Targeting.new(self)
    self.Magic = Magic.new(self, CombatService, SimulationService)
    self.AI = Controller.new(self)
    self.Progression = Progression.new(Native, settings)
    self.Difficulty = 0
    self.Actors = {}
    self.Players = {}
    self.ById = {}
    self.Engaged = setmetatable({}, {__mode = 'k'})
    self.Ready = setmetatable({}, {__mode = 'k'})
    self.Descent = setmetatable({}, {__mode = 'k'})
    self.NextDecision = 0

    return self
end

function Combat.Distance(a, b)
    return (a.Position - b.Position).Magnitude
end

function Combat:Initialize(actor)
    if self.Ready[actor] then
        if not actor:GetAttribute('Dead') and actor:GetAttribute('Health') == 0 and actor:GetAttribute('Respawns') then
            actor:SetAttribute('Health', actor:GetAttribute('MaxHealth'), true)
            self:SaveVitals(actor, true)
        end

        return
    end

    -- An attack in progress has no live input or target after a world reload.
    if actor:GetAttribute('AttackPhase') then
        self.Attacks:ClearPose(actor)
    end

    local stats = Native.Stats(actor)
    local saved = Native.Load(actor)
    local vitals = saved.Vitals or {}

    for name, value in saved.AISettings or {} do
        actor:SetAttribute(name, value, true)
    end

    for _, stat in {'Health', 'Magicka', 'Fatigue'} do
        local key = 'Max' .. stat
        local maximum = math.max(1, (saved.VitalLimits or {})[stat] or actor:GetAttribute(key) or stats[key] or 100)

        actor:SetAttribute(key, maximum, true)
        local current = vitals[stat] or actor:GetAttribute(stat) or maximum

        -- The minimum for MaxHealth must not grant a corpse a point of health.
        if stat == 'Health' and actor.ClassName ~= 'Actor' and actor:GetAttribute('Dead') then
            current = 0
        end

        actor:SetAttribute(stat, current, stat ~= 'Fatigue')
    end

    actor:SetAttribute('Level', vitals.Level or stats.Level or actor:GetAttribute('Level') or 1, true)
    actor:SetAttribute('Bounty', vitals.Bounty or actor:GetAttribute('Bounty') or 0, true)

    if actor.ClassName == 'Actor' or saved.Progress then
        self.Progression:PublishLevel(actor, saved.Progress or {})
    end

    if saved.BaseStats then
        for name in saved.BaseStats do
            actor:SetAttribute(name, stats[name], true)
        end
    end

    if saved.Progress then
        for skill in saved.Progress do
            if stats[skill] then
                actor:SetAttribute(skill, stats[skill], true)
            end
        end
    end

    if actor.ClassName == 'Actor' then
        actor:SetAttribute('Dead', actor:GetAttribute('Health') <= 0, true)

        if not saved.Vitals then
            self:SaveVitals(actor, true)
        end

        for key, effect in saved do
            if key:match('^Effect') and effect.Modifier then
                self.Magic:Modify(actor, effect, 1)
            end
        end
    else
        self.Magic:InitializeActor(actor)
    end

    self.Magic:PublishEffects(actor, saved)
    self.Ready[actor] = true
end

function Combat:SaveVitals(actor, immediate)
    -- A private world's latest playable character must survive declining the reload prompt.
    if Native.IsPrivate and actor.ClassName == 'Actor' and actor:GetAttribute('Dead') then
        return
    end

    local vitals = {}

    for _, stat in {'Health', 'Magicka', 'Fatigue', 'Level', 'Bounty'} do
        vitals[stat] = actor:GetAttribute(stat)
    end

    Native.Save(actor, 'Vitals', vitals, immediate)
end

function Combat:Stat(actor, stat, fallback)
    return actor:GetAttribute(stat) or Native.Stats(actor)[stat] or fallback or 40
end

function Combat:Skill(actor, name, fallback)
    if not actor:IsA('Creature') then
        return self:Stat(actor, name, fallback)
    end

    local record = self.Magic.Records.Skills:Get(name)
    local specialization = record and record.Specialization

    if specialization == 1 then
        return if actor.Record then actor.Record.Magic or 0 else 0
    elseif specialization == 2 then
        -- The ESM loader exposes creature stealth as Sneak.
        return Native.Stats(actor).Sneak or 0
    end

    return Native.Stats(actor).Combat or 0
end

function Combat:Notify(actor, kind)
    actor:SetAttribute('CombatEvent', kind, true)
    actor:SetAttribute('CombatRevision', (actor:GetAttribute('CombatRevision') or 0) + 1, true)
end

function Combat:RecordDeath(actor, attacker)
    if actor.ClassName ~= 'Actor' then
        local id = string.lower(Native.RecordId(actor))

        if id ~= '' then
            local deaths = Native.Load(Native.Clock, 'Deaths')
            deaths[id] = (deaths[id] or 0) + 1

            Native.Save(Native.Clock, 'Deaths', deaths, true)
        end
    end

    if attacker and attacker:GetAttribute('Werewolf') then
        local state = Native.Load(attacker, 'Werewolf')
        state.Kills = (state.Kills or 0) + 1

        Native.Save(attacker, 'Werewolf', state, true)
    end
end

function Combat:Change(actor, stat, delta, attacker, immediate)
    self:Initialize(actor)

    local current = actor:GetAttribute(stat)
    local nextValue = math.clamp(current + delta, 0, actor:GetAttribute('Max' .. stat))

    actor:SetAttribute(stat, nextValue, stat ~= 'Fatigue')

    if stat == 'Health' and nextValue == 0 and not actor:GetAttribute('Dead') then
        self:RecordDeath(actor, attacker)
        self.Engaged[actor] = nil
        self.AI:Reset(actor)
        actor:SetAttribute('Dead', true, true)
        actor:SetAttribute('InCombat', false, true)
        actor:SetAttribute('CombatTarget', nil, true)
        actor:SetAttribute('Animation', nil, true)

        if attacker and actor:IsA('NPC') then
            Crime:OnNpcKilled(attacker, actor)
        end

        self.Attacks:Cancel(actor)
        self:Notify(actor, 'Death')

        if actor.ClassName == 'Actor' then
            Native.NotifyDeath(actor, attacker)
        end
    end

    self:SaveVitals(actor, immediate ~= false or nextValue == 0)
    return nextValue - current
end

-- Setters and healing also go through Change, but only actual damage should flash the screen.
function Combat:ApplyDamage(actor, amount, attacker, continuous, immediate)
    if amount <= 0 or actor:GetAttribute('Dead') or actor:GetAttribute('GodMode') then
        return 0
    end

    local lost = -self:Change(actor, 'Health', -amount, attacker, immediate)
    if lost <= 0 or actor.ClassName ~= 'Actor' then
        return lost
    end

    -- Send at most one continuous notice per published clock tick. Impacts always interrupt.
    local now = Native.Clock:GetAttribute('Seconds') or 0
    if continuous and now == self.LastDamageNotice[actor] then
        return lost
    end

    local player = Native.PlayerForActor(actor)
    if player then
        -- Presentation queue saturation must never abort the rest of the damage resolution.
        if pcall(self.DamageEvent.FireClient, self.DamageEvent, player, not continuous) then
            self.LastDamageNotice[actor] = now
        end
    end

    return lost
end

function Combat:OnAttack(actor, target)
    Crime:OnAttack(actor, target)

    -- The alarm can start pursuit or combat. Neither response cancels the hit itself.
    if not Crime:WantsArrest(target, actor) and self.Engaged[target] ~= actor then
        self:Engage(actor, target)
    end
end

function Combat:Engage(actor, target)
    Native.InterruptPackage(actor)
    Native.InterruptPackage(target)
    self.AI.Targets:Remember(actor, target)
    self.AI.Targets:Remember(target, actor)
    self.Attacks:PrepareEquipment(actor, target)
    self.Attacks:PrepareEquipment(target, actor)
    self.Engaged[actor] = target
    actor:SetAttribute('CombatTarget', target.Id, true)

    if not self.Engaged[target] or target.ClassName == 'Actor' then
        self.Engaged[target] = actor
        target:SetAttribute('CombatTarget', actor.Id, true)
    end

    actor:SetAttribute('InCombat', true, true)
    target:SetAttribute('InCombat', true, true)
end

function Combat:Disengage(actor, target)
    local attack = self.Attacks.Active[actor]

    if attack and (attack.Target == target or (not attack.Target and self.Engaged[actor] == target)) then
        self.Attacks:Cancel(actor)
    end

    if self.Engaged[actor] ~= target then
        -- A different opponent may have taken priority since the assault.
        self.AI.Targets:Forget(actor, target)
        return
    end

    self.Engaged[actor] = nil
    self.AI:Reset(actor, target)
    Native.StopMoving(actor)
    actor:SetAttribute('InCombat', false, true)
    actor:SetAttribute('CombatTarget', nil, true)
end

function Combat.HasLineOfSight(observer, target)
    -- Lock and Open spells can also involve doors and containers without actor bounds.
    return Native.Visible(observer, target, Targeting.SightHeight(observer, 70), Targeting.SightHeight(target, 64))
end

function Combat:InRange(actor, target, reach)
    return target and target.IsValid and actor.Parent == target.Parent and not target:GetAttribute('Disabled')
        and Native.CanInteract(actor, target) and Combat.Distance(actor, target) <= reach
        and (actor == target or Combat.HasLineOfSight(actor, target))
end

function Combat:FreeSlot(target, prefix)
    local saved = Native.Load(target)

    for index = 1, 32 do
        local key = prefix .. index

        if not saved[key] then
            return key
        end
    end

    return nil
end

function Combat:Launch(actor, intended, effect, speed, attachment)
    local key = self:FreeSlot(actor, 'Pending')

    if not key then
        return false
    end

    local contact, blocked = self.Targeting:Launch(actor, intended, effect, speed, attachment)
    if blocked then
        return false
    end
    self.Targeting:Publish(actor, key, effect)

    if contact then
        self:FinishProjectile(actor, key, effect, contact)
    else
        Native.Save(actor, key, effect, true)
    end
    return true
end

local armorWeights = {
    Cuirass = 'icuirassweight', CarriedLeft = 'ishieldweight', Helmet = 'ihelmweight',
    Greaves = 'igreavesweight', Boots = 'ibootsweight', LeftPauldron = 'ipauldronweight',
    RightPauldron = 'ipauldronweight', LeftGauntlet = 'igauntletweight', RightGauntlet = 'igauntletweight',
}

function Combat.ArmorClass(item, slot)
    local weight = math.floor(settings[armorWeights[slot]] or 15)

    if item.Weight <= weight * (settings.flightmaxmod or 0.3) + 0.0005 then
        return 'Light'
    elseif item.Weight <= weight * (settings.fmedmaxmod or 0.6) + 0.0005 then
        return 'Medium'
    end

    return 'Heavy'
end

function Combat:Armor(target, evaluateOnly)
    local rating = target:GetAttribute('Shield') or 0
    local roll = if evaluateOnly then -1 else math.random()
    local selected, material

    if target.ClassName == 'Creature' then
        return rating, nil
    end

    local unarmored = self:Stat(target, 'Unarmored')
    local base = (settings.funarmoredbase1 or 0.0065) * (settings.funarmoredbase2 or 0.025) * unarmored^2

    for slot, weight in armorSlots do
        local item = target.Equipment:GetItem(slot)
        local value = base

        if item and item:IsA('Armor') and item.Condition > 0 then
            local data = Native.Stats(item)
            local skill = Combat.ArmorClass(item, slot) .. 'Armor'

            value = (data.Armor or 0) * item.Condition / math.max(1, data.Condition or 1)

            if item.Weight > 0 then
                value *= self:Stat(target, skill) / math.max(1, settings.ibasearmorskill or 30)
            end

            if roll >= 0 and roll < weight then
                selected = item
                material = Combat.ArmorClass(item, slot)
                self.Progression:Use(target, skill, 1)
            end
        end

        roll -= weight
        rating += weight * value
    end

    return rating, selected, material
end

function Combat.FatigueTerm(actor)
    local maximum = actor:GetAttribute('MaxFatigue') or 0
    local current = actor:GetAttribute('Fatigue') or maximum
    local fraction = if maximum < 1 then 1 else math.max(0, current / maximum)

    return (settings.ffatiguebase or 1.25) - (settings.ffatiguemult or 0.5) * (1 - fraction)
end

function Combat:AgilityBonus(actor)
    return self:Stat(actor, 'Agility') / 5 + self:Stat(actor, 'Luck') / 10
end

function Combat:Block(actor, target, hit)
    local shield = target.Equipment:GetItem('CarriedLeft')

    if not actor or not shield or not shield:IsA('Armor') or shield.Condition <= 0
        or target:GetAttribute('Stagger') or self.Attacks.Active[target] or (target:GetAttribute('Paralyze') or 0) > 0 then
        return false
    end

    local localDirection = target.Rotation:Inverse():RotateVector(actor.Position - target.Position)
    local angle = math.deg(math.atan2(localDirection.X, localDirection.Y))

    if angle < (settings.fcombatblockleftangle or -90) or angle > (settings.fcombatblockrightangle or 90) then
        return false
    end

    local swing = (hit.Strength or 0) * (settings.fswingblockmult or 1) + (settings.fswingblockbase or 0.5)
    local defense = (self:Stat(target, 'Block') + self:AgilityBonus(target)) * swing * Combat.FatigueTerm(target)

    if (target:GetAttribute('Locomotion') or 'idle') == 'idle' then
        defense *= settings.fblockstillbonus or 1
    end

    local chance = math.clamp(defense - (hit.AttackTerm or hit.Accuracy),
        settings.iblockminchance or 0, settings.iblockmaxchance or 75)

    if math.random(100) > chance then
        return false
    end

    local load = math.clamp(target:GetAttribute('Encumbrance') or 0, 0, 1)
    local cost = (settings.ffatigueblockbase or 0) + load * (settings.ffatigueblockmult or 0)
        + (hit.Weight or 0) * (hit.Strength or 0) * (settings.fweaponfatigueblockmult or 0)

    Native.ActorService:PlaySound3D(target, Combat.ArmorClass(shield, 'CarriedLeft') .. ' Armor Hit')
    Native.ActorService:PlayAnimation(target, 'shield', 0.4, nil, 3)
    Native.Spend(shield, math.max(1, math.floor(hit.Damage)), 0, false)
    self:Change(target, 'Fatigue', -cost, actor)
    self.Progression:Use(target, 'Block', 1)
    self:Notify(target, 'Block')
    return true
end

function Combat:KnockDown(target)
    target:SetAttribute('KnockedDown', true, true)
    target:SetAttribute('Stagger', 2, true)
    Native.ActorService:PlayAnimation(target, 'knockdown', 2, nil, 4)
end

function Combat:Land(actor, distance)
    local minimum = settings.ffalldamagedistancemin or 400
    if distance < minimum then
        return
    end

    local acrobatics = math.max(0, self:Skill(actor, 'Acrobatics', 0))
    local excess = math.max(0, distance - minimum - 1.5 * acrobatics - (actor:GetAttribute('Jump') or 0))
    local damage = ((settings.ffalldistancebase or 0) + (settings.ffalldistancemult or 0.07) * excess)
        * ((settings.ffallacrobase or 0.25) + (settings.ffallacromult or 0.01) * (100 - acrobatics))

    if damage <= 0 then
        return
    end

    local fatigue = Combat.FatigueTerm(actor)
    local immune = actor:GetAttribute('GodMode')
    if not immune then
        self:ApplyDamage(actor, damage * (1 - 0.25 * fatigue))
        Native.ActorService:PlaySound3D(actor, 'Health Damage')
        if actor:GetAttribute('Dead') then
            return
        end
        self:Notify(actor, 'Hit')
    end

    -- Knockdown uses the impact before the fatigue reduction to health loss.
    if damage > acrobatics * fatigue then
        if not immune then
            self.Attacks:Cancel(actor)
            self:KnockDown(actor)
        end
    elseif actor.ClassName == 'Actor' then
        local skill = self.Magic.Records.Skills:Get('Acrobatics')
        self.Progression:Use(actor, 'Acrobatics', 1, false, if skill then skill.UseValues[2] else nil)
    end
end

-- Losing support inside the one-unit foot clearance isn't an audible landing.
local landingClearance = 1

function Combat:AirborneStep(actor, dz, wasGrounded, grounded, launched)
    local descent = self.Descent[actor]
    self.Descent[actor] = nil
    if actor:GetAttribute('Dead') or actor:GetAttribute('Disabled') then
        return
    end

    if launched then
        self.Progression:Use(actor, 'Acrobatics', 1)
        if not actor:GetAttribute('GodMode') then
            local load = math.clamp(actor:GetAttribute('Encumbrance') or 0, 0, 1)
            self:Change(actor, 'Fatigue', -((settings.ffatiguejumpbase or 5) + load * (settings.ffatiguejumpmult or 0)))
        end
    end

    local swimming = actor.IsSwimming
    local flying = actor.IsFlying
    if actor.ClassName == 'Actor' then
        if grounded or swimming or flying then
            if actor:GetAttribute('Jumping') then
                actor:SetAttribute('Jumping', nil)
            end
        elseif launched then
            actor:SetAttribute('Jumping', true)
        end
    end

    if flying or actor:GetAttribute('CollisionDisabled') then
        return
    end

    -- Swimming actors still receive steps. Only a tracked fall can end in a landing.
    if (grounded or swimming) and (wasGrounded or not descent) then
        return
    end

    if wasGrounded or launched or not descent then
        descent = {Launched = launched, Drop = 0, DamageDistance = 0}
    end

    local drop = math.max(0, -dz)
    descent.Drop += drop
    descent.DamageDistance = if (actor:GetAttribute('SlowFall') or 0) > 0 then 0 else descent.DamageDistance + drop

    if not grounded and not swimming then
        self.Descent[actor] = descent
        return
    end

    if not swimming then
        self:Land(actor, descent.DamageDistance)
    end

    if not actor:IsA('Creature') and (descent.Launched or descent.Drop > landingClearance) then
        local water = actor.Parent:GetAttribute('WaterLevel')
        local wet = actor.IsUnderwater or (water and (actor:GetAttribute('WaterWalking') or 0) > 0
            and math.abs(actor.Position.Z - water) < 1)

        Native.ActorService:PlaySound3D(actor, if wet then 'DefaultLandWater' else 'DefaultLand')
    end
end

function Combat:TryVoice(speaker, opponent, topic, odds)
    if speaker.ClassName == 'Actor' or speaker:GetAttribute('KnockedDown') or speaker:GetAttribute('Dead')
        or math.random(0, 99) >= odds then
        return
    end

    -- Dialogue conditions such as PC health need the relevant player's character.
    local listener = opponent

    if opponent.ClassName ~= 'Actor' then
        listener = nil
        local nearest = math.huge

        for _, player in self.Players do
            local distance = Combat.Distance(speaker, player)

            if distance < nearest and player.Parent == speaker.Parent and Native.CanInteract(player, speaker) then
                nearest = distance
                listener = player
            end
        end
    end

    if listener then
        Native.Say(speaker, listener, topic)
    end
end

-- A successful target acquisition matters even if the attack missed or was blocked.
-- Only the attacker receives the temporary health percentage, never private stats.
function Combat:ReportOutcome(actor, target, kind)
    if not actor or actor == target or not Native.PlayerForActor(actor) or not Native.CanInteract(actor, target) then
        return
    end

    self.RecentTargets[actor] = {Target = target, Kind = kind, Remaining = settings.fnpchealthbartime or 5}
end

function Combat:PublishOutcomes(delta)
    for actor, result in self.RecentTargets do
        local target = result.Target
        local player = actor.IsValid and Native.PlayerForActor(actor)

        if not player or not target.IsValid or result.Remaining <= 0 or target:GetAttribute('Disabled')
            or not Native.CanInteract(actor, target) then
            self.RecentTargets[actor] = nil
            continue
        end

        local health = target:GetAttribute('Health') or 0
        local maximum = math.max(1, target:GetAttribute('MaxHealth') or 1)
        local percent = if health < 1 then 0 else math.clamp(math.floor(health * 100 / maximum), 0, 100)

        if result.Percent ~= percent then
            -- Retry on the next step if the replication queue is full.
            if pcall(self.Outcomes.FireClient, self.Outcomes, player, target, result.Kind, percent) then
                result.Percent = percent
                result.Kind = 'HealthChanged'
            end
        end

        result.Remaining -= delta
    end
end

-- The default Morrowind rules allow either launcher or ammunition to bypass resistance.
function Combat.IsNormalWeapon(item)
    local record = item and item.Record

    if not record then
        return item ~= nil
    end

    local magical, silver = 0x01, 0x02
    return not bit32.btest(record.Flags or 0, magical + silver) and (record.EnchantmentId or '') == ''
end

function Combat.IsSilver(item)
    return item and item.Record and bit32.btest(item.Record.Flags or 0, 2)
end

function Combat:ApplyWeaponResistance(actor, target, hit)
    if hit.Silver and target:GetAttribute('Werewolf') then
        return hit.Damage * (settings.fwerewolfsilverweapondamagemult or 2)
    end

    if not hit.NormalWeapon then
        return hit.Damage
    end

    local resistance = (target:GetAttribute('ResistNormalWeapons') or 0)
        - (target:GetAttribute('WeaknessToNormalWeapons') or 0)

    if resistance >= 100 then
        local player = hit.Player and Native.PlayerForActor(actor)

        if player then
            self.Notifications:FireClient(player, '#{sMagicTargetResistsWeapons}')
        end

        return 0
    end

    return hit.Damage * (1 - resistance / 100)
end

function Combat:Avoidance(target, unaware)
    local down = target:GetAttribute('KnockedDown') or (target:GetAttribute('Paralyze') or 0) > 0
    local magic = settings.fcombatinvisomult or 0.2
    local avoidance = math.min(100, magic * (target:GetAttribute('Chameleon') or 0))
        + math.min(100, magic * (target:GetAttribute('Invisibility') or 0))

    if not down and not unaware then
        avoidance += self:AgilityBonus(target) * Combat.FatigueTerm(target) + (target:GetAttribute('Sanctuary') or 0)
    end

    return avoidance
end

local function WearLauncher(actor, hit, connected)
    if not hit.Weapon or not actor.Inventory then
        return
    end

    for _, item in actor.Inventory:GetItems() do
        if item.Id == hit.Weapon then
            local wear = if connected then math.floor((settings.fweapondamagemult or 0.1) * hit.Damage) else 1
            Native.Spend(item, math.max(1, wear), 0, false)
            return
        end
    end
end

function Combat:ProjectileStrike(actor, target, hit)
    if hit.ProjectileEnchantment then
        local source = Native.Source(actor, 'Strike', hit.ProjectileEnchantment)

        if source and source.Type == 1 then
            self.Magic:AwardEnchant(actor, 4)
            self.Magic:Launch(actor, target, source, 'ProjectileStrike', hit)
            return
        end
    end

    if hit.Visual and target and target:IsA('Actor') and target.ClassName ~= 'Actor'
        and math.random() * 100 < (settings.fprojectilethrownstorechance or 25) then
        Native.Inventory:Execute(target, 'Create', hit.Visual, 1)
    end
end

function Combat:ScaleDamage(attacker, target, amount)
    local player = attacker.ClassName == 'Actor'
    if player == (target.ClassName == 'Actor') then
        return amount
    end

    local difficulty = self.Difficulty * (if player then -0.01 else 0.01)
    local factor = math.max(1, settings.fdifficultymult or 5)
    return amount * (1 + (if difficulty > 0 then difficulty * factor else difficulty / factor))
end

local shields = { FireShield = 'Fire', LightningShield = 'Shock', FrostShield = 'Frost' }

function Combat:ElementalShields(actor, target)
    if actor:GetAttribute('GodMode') or actor:GetAttribute('Dead') then
        return
    end

    for id, element in shields do
        local power = target:GetAttribute(id) or 0
        if power <= 0 then
            continue
        end

        local maximum = actor:GetAttribute('MaxFatigue') or 0
        local fatigue = if maximum < 1 then 1 else math.max(0, actor:GetAttribute('Fatigue') / maximum)
        local save = (self:Skill(actor, 'Destruction') + 0.2 * self:Stat(actor, 'Willpower')
            + 0.1 * self:Stat(actor, 'Luck')) * 1.25 * fatigue
        local resistance = (actor:GetAttribute('Resist' .. element) or 0)
            - (actor:GetAttribute('WeaknessTo' .. element) or 0)
        local reduction = math.min(100, math.max(0, save - math.random(0, 99)) + resistance)
        local damage = (settings.felementalshieldmult or 0.1) * power * (1 - reduction / 100)
        self:ApplyDamage(actor, self:ScaleDamage(target, actor, damage), target, true)
        Native.ActorService:PlaySound3D(actor, 'Health Damage')
    end
end

function Combat:ResolveHit(actor, target, hit)
    if not actor or not target or not target:IsA('Actor') or target:GetAttribute('Dead')
        or not Native.CanInteract(actor, target) or (not hit.Projectile and actor:GetAttribute('Dead')) then
        return
    end

    local package = target:GetAttribute('Package')
    local friendly = (package == 'Follow' or package == 'Escort') and target:GetAttribute('Target') == Native.Identity(actor)

    -- Check awareness on impact, before engaging changes the victim's combat state.
    local unaware = hit.Player and actor and target.ClassName ~= 'Actor' and not target:GetAttribute('InCombat')
        and not self.Detection:IsAware(target, actor, Combat.Distance(actor, target))

    if not actor:GetAttribute('Dead') and Targeting.SharesSpace(actor, target) then
        self:OnAttack(actor, target)
    end

    local knockedDown = target:GetAttribute('KnockedDown')
    local down = knockedDown or (target:GetAttribute('Paralyze') or 0) > 0
    local accuracy = hit.Accuracy
    if hit.Projectile then
        accuracy = (math.floor(self:Skill(actor, hit.Skill)) + self:AgilityBonus(actor)) * Combat.FatigueTerm(actor)
            + (actor:GetAttribute('FortifyAttack') or 0) - (actor:GetAttribute('Blind') or 0)
    end
    local missed = math.random(100) > math.round(accuracy - self:Avoidance(target, unaware))

    if hit.Projectile then
        WearLauncher(actor, hit, not missed)
    end

    -- Melee contact reveals immunity even on a failed skill roll. A missed projectile never connects.
    local damage = if missed and hit.Projectile then 0 else self:ApplyWeaponResistance(actor, target, hit)

    if missed then
        if hit.Player then
            Native.ActorService:PlaySound3D(target, 'miss')
        end

        self:ReportOutcome(actor, target, 'Miss')
        self:Notify(target, 'Miss')
        return
    end

    if friendly then
        target:SetAttribute('FriendHit', (target:GetAttribute('FriendHit') or 0) + 1)
    end

    if not hit.Projectile and self:Block(actor, target, hit) then
        self:ReportOutcome(actor, target, 'Block')
        return
    end

    self:ReportOutcome(actor, target, 'Hit')

    if actor then
        self.Progression:Use(actor, hit.Skill, 1)
    end

    if damage > 0 and unaware and not hit.Projectile then
        damage *= settings.fcombatcriticalstrikemult or 4
        local player = Native.PlayerForActor(actor)

        if player then
            self.Notifications:FireClient(player, '#{sTargetCriticalStrike}')
        end
    end

    if knockedDown or (unaware and hit.Projectile) then
        damage *= settings.fcombatkodamagemult or 1.5
    end

    if damage > 0 and unaware and (not hit.Unarmed or down) and not (hit.Projectile and knockedDown) then
        Native.ActorService:PlaySound3D(target, 'critical damage')
    end

    if hit.Unarmed and not down then
        local sound = if math.random(2) == 1 then 'Hand To Hand Hit' else 'Hand To Hand Hit 2'

        Native.ActorService:PlaySound3D(target, sound)
        self:Change(target, 'Fatigue', -damage, actor)

        if damage >= 0.001 and target:IsA('NPC') then
            self:TryVoice(target, actor, 'hit', settings.ivoicehitodds or 30)
        end

        if target:GetAttribute('Fatigue') <= 0 then
            self:KnockDown(target)
        end

        self:Notify(target, 'Hit')
        return
    elseif hit.Unarmed then
        damage *= settings.fhandtohandhealthper or 0.1
    end

    if hit.Projectile then
        self:ProjectileStrike(actor, target, hit)
    end
    self:ElementalShields(actor, target)

    local armor, piece, material = self:Armor(target)
    local multiplier = math.max(damage / math.max(1, damage + armor), settings.fcombatarmorminmult or 0.25)
    local reduced = if damage > 0 then math.max(1, damage * multiplier) else 0

    if piece and damage > 0 then
        Native.ActorService:PlaySound3D(target, material .. ' Armor Hit')
        Native.Spend(piece, math.max(1, math.floor(damage - reduced)), 0, false)
    end

    reduced = self:ScaleDamage(actor, target, reduced)

    if reduced > 0 then
        Native.ActorService:PlaySound3D(target, 'Health Damage')
    end

    self:ApplyDamage(target, reduced, actor)

    if reduced >= 0.001 and target:IsA('NPC') then
        self:TryVoice(target, actor, 'hit', settings.ivoicehitodds or 30)
    end

    if not target:GetAttribute('Dead') then
        local agility = self:Stat(target, 'Agility')
        local odds = agility * (settings.iknockdownoddsmult or 1) * 0.01 + (settings.iknockdownoddsbase or 0)

        if not down and damage > 0 and damage >= agility * (settings.fknockdownmult or 0.3)
            and math.random(0, 99) >= odds then
            self:KnockDown(target)
        elseif not down and reduced > 0 then
            target:SetAttribute('Stagger', 0.5, true)
            Native.ActorService:PlayAnimation(target, 'hit1', 0.5, nil, 4)
        end

        self:Notify(target, 'Hit')
    end

    if not hit.Projectile and actor and hit.Weapon then
        local weapon = actor.Equipment:GetItem('CarriedRight')

        if weapon and weapon.Id == hit.Weapon then
            local source = Native.Source(actor, 'Enchantment', weapon.Id)

            if source and source.Type == 1 and self.Magic:SpendCharge(weapon, self.Magic:ChargeCost(actor, weapon, source.Cost), false) then
                self.Magic:AwardEnchant(actor, 4)
                self.Magic:Launch(actor, target, source, 'Strike')
            end
        end
    end
end

function Combat.DamageRange(data, kind, index, strength)
    local prefix = ''

    if index and index > 1 then
        prefix = 'Attack' .. index
    elseif kind == 'slash' then
        prefix = 'Slash'
    elseif kind == 'thrust' then
        prefix = 'Thrust'
    end

    local low = data[prefix .. 'Min'] or data.Min or 1
    local high = data[prefix .. 'Max'] or data.Max or 4

    return low + (high - low) * strength
end

function Combat.IsRangedWeapon(kind)
    return kind == 9 or kind == 10 or kind == 11
end

function Combat:MeleeReach(actor, data)
    local reach = data.Reach or (if actor:IsA('Creature') then 1 else settings.fhandtohandreach or 1)
    return (settings.fcombatdistance or 128) * reach
end

function Combat:Attack(attack)
    local actor, target = attack.Actor, attack.Target
    local weapon, data = attack.Weapon, attack.Data
    local skill = combatSkills[data.Type] or 'HandToHand'
    local skillLevel = if actor:IsA('Creature') then Native.Stats(actor).Combat or 40 else self:Stat(actor, skill)
    local unarmed = not weapon and (not attack.Index or data.Bipedal)
    local strength = attack.Strength
    local damage = Combat.DamageRange(data, attack.Kind, attack.Index, strength)
    local weight = if weapon then weapon.Weight else 0
    local normalWeapon = Combat.IsNormalWeapon(weapon) and (not attack.Ammo or Combat.IsNormalWeapon(attack.Ammo))
    local silver = Combat.IsSilver(attack.Ammo or weapon)
    local projectile = attack.Ammo or (if data.Type == 11 then weapon else nil)
    -- Resolve the attachment before spending the last arrow or throwing the weapon itself.
    local attachment = if projectile then self.Targeting:ReleasePoint(attack) else nil
    local ammoId = projectile and Native.RecordId(projectile)
    local enchantment = projectile and projectile.Record and projectile.Record.EnchantmentId
    local load = math.clamp(actor:GetAttribute('Encumbrance') or 0, 0, 1)
    local cost = (settings.ffatigueattackbase or 1) + load * (settings.ffatigueattackmult or 0)
        + weight * strength * (settings.fweaponfatiguemult or 0)
    local term = (skillLevel + self:AgilityBonus(actor)) * Combat.FatigueTerm(actor)

    self:Change(actor, 'Fatigue', -cost, actor)

    if unarmed then
        local minimum = settings.fminhandtohandmult or 0.1
        local maximum = settings.fmaxhandtohandmult or 0.5

        damage = skillLevel * (minimum + (maximum - minimum) * strength)
    elseif weapon then
        if attack.Ammo then
            damage += Combat.DamageRange(Native.Stats(attack.Ammo), 'shoot', nil, strength)
            if not Native.Spend(attack.Ammo, 0, 0, true) then
                return
            end
        end

        local condition = if data.Type ~= 11 and data.Condition > 0 then weapon.Condition / data.Condition else 1
        local modifier = (settings.fdamagestrengthbase or 0.5)
            + self:Stat(actor, 'Strength') * (settings.fdamagestrengthmult or 0.1) * 0.1

        damage *= condition * modifier

        if data.Type == 11 then
            damage *= 2
            if not Native.Spend(weapon, 0, 0, true) then
                return
            end
            weapon = nil
        end
    end

    -- Once committed, a swing or shot still goes forward if the opponent dodged behind us.
    if attack.Ranged and attack.FacingTolerance and not Targeting.IsFacing(actor, target, attack.FacingTolerance) then
        target = nil
    end

    if not attack.Ranged then
        target = self.Targeting:Melee(actor, target, self:MeleeReach(actor, data))

        if not target or not target:IsA('Actor') then
            return
        end
    end

    local hit = {
        Skill = skill,
        Weapon = if weapon then weapon.Id else nil,
        Player = actor.ClassName == 'Actor',
        Accuracy = term + (actor:GetAttribute('FortifyAttack') or 0) - (actor:GetAttribute('Blind') or 0),
        AttackTerm = term,
        Strength = strength,
        Weight = weight,
        Unarmed = unarmed,
        NormalWeapon = normalWeapon,
        Silver = silver,
        Visual = ammoId,
        ProjectileEnchantment = if enchantment and enchantment ~= '' then 'enchantment:' .. string.lower(enchantment) else nil,
        Damage = math.max(0, damage),
    }

    if attack.Ranged then
        local thrown = data.Type == 11
        local minimum = if thrown then settings.fthrownweaponminspeed or 300 else settings.fprojectileminspeed or 400
        local maximum = if thrown then settings.fthrownweaponmaxspeed or 1000 else settings.fprojectilemaxspeed or 3000
        self:Launch(actor, target, hit, math.max(1, minimum + (maximum - minimum) * strength), attachment)
    else
        if weapon then
            Native.Spend(weapon, 1, 0, false)
        end

        self:ResolveHit(actor, target, hit)
    end
end

function Combat:Request(actor, target, action, source)
    if not actor or not actor.IsValid or not actor:IsA('Actor') then
        return false
    end

    if (action == 'Cancel' or action == 'Release') and self.Attacks:StopHolding(actor) then
        return true
    end

    if action == 'Cancel' then
        local attack = self.Attacks.Active[actor]
        return attack ~= nil and not attack.Released and self.Attacks:Cancel(actor)
    end

    -- A disappearing or newly phased target turns the release into a miss, never a stuck wind-up.
    if action == 'Release' and target and (not target.IsValid or not Native.CanInteract(actor, target)) then
        target = nil
    end

    if actor:GetAttribute('Dead') or actor:GetAttribute('Disabled') or actor:GetAttribute('PlayerControlsDisabled')
        or (target and (not target.IsValid or not Native.CanInteract(actor, target))) then
        return false
    end

    self:Initialize(actor)

    if action == 'Consume' then
        return self.Magic:UseItem(actor, actor, action, source)
    end

    if (actor:GetAttribute('Paralyze') or 0) > 0 or actor:GetAttribute('Stagger')
        or Native.Load(actor).Cooldown or actor:GetAttribute('Fatigue') <= 0 then
        return false
    end

    if action == 'Cast' or action == 'Enchantment' then
        if self.Attacks.Active[actor] or (action == 'Cast' and actor:GetAttribute('PlayerMagicDisabled')) then
            return false
        end

        local accepted = if action == 'Cast' then self.Attacks:BeginCast(actor, target, source)
            else self.Magic:UseItem(actor, target, action, source)

        if not accepted then
            return false
        end

        -- Animated casts already block further attacks through recovery.
        if not self.Attacks.Active[actor] then
            Native.Save(actor, 'Cooldown', {Remaining = 1}, true)
        end

        return true
    end

    if not Attacks.CanReadyWeapon(actor) then
        return false
    elseif action == 'Release' then
        return self.Attacks:Release(actor, target)
    elseif action == 'Begin' then
        return self.Attacks:Begin(actor, source)
    elseif action == 'AI' then
        return self.Attacks:Begin(actor, source, target, math.random())
    end

    return self.Attacks:Begin(actor, 'chop', target, 0)
end

function Combat:FinishProjectile(actor, key, effect, contact)
    if contact then
        local target = contact.Object

        if not effect.Damage then
            self.Magic:ProjectileImpact(actor, target, effect)
        elseif target and target:IsA('Actor') and not target:GetAttribute('Dead') then
            self:ResolveHit(actor, target, effect)
        else
            WearLauncher(actor, effect, false)
            self:ProjectileStrike(actor, target, effect)
        end
    end

    self.Targeting:Finish(actor, key, effect, contact)
end

function Combat:UpdatePending(actor, key, effect, delta)
    if self.Targeting:Advance(actor, key, effect, delta) then
        Native.Save(actor, key, nil, true)
        self.Targeting:Finish(actor, key, effect)
    end
end

local timedGroups = table.freeze({ 'Cooldown', 'Pending', 'Effect' })

function Combat:UpdateObject(object, delta)
    for key, effect in Native.Load(object, timedGroups) do
        if key == 'Cooldown' then
            effect.Remaining -= delta
            Native.Save(object, key, if effect.Remaining > 0.00001 then effect else nil, false)
        elseif key:match('^Pending') then
            self:UpdatePending(object, key, effect, delta)
        elseif key:match('^Effect') then
            self.Magic:Tick(object, key, effect, delta)
        end
    end

    local stagger = object:GetAttribute('Stagger')

    if stagger then
        if stagger <= delta and object:GetAttribute('KnockedDown') then
            object:SetAttribute('KnockedDown', nil, true)
        end

        object:SetAttribute('Stagger', if stagger > delta then stagger - delta else nil, true)
    end
end

function Combat:Step(delta, commands)
    local objects = Native.Active()
    local think = self.NextDecision <= 0

    self.NextDecision = (if think then 0.25 else self.NextDecision) - delta
    self.Actors, self.Players, self.ById = {}, {}, {}

    for _, object in objects do
        if object:IsA('Actor') and not object:GetAttribute('Disabled') then
            self:Initialize(object)
            self.ById[Native.Identity(object)] = object
            table.insert(self.Actors, object)

            if object.ClassName == 'Actor' then
                if object:GetAttribute('Stance') == 'Weapon' and not Attacks.CanReadyWeapon(object) then
                    object:SetAttribute('Stance', 'Nothing', true)
                end

                if think then
                    self.Magic:InitializeSpellbook(object)
                end

                table.insert(self.Players, object)
            end
        end
    end

    self.Targeting:Track(delta)

    for _, object in objects do
        if object:IsA('Actor') or object:IsA('Container') or object:IsA('Door') then
            if object:IsA('Actor') and self.Ready[object] and not object:GetAttribute('Disabled') then
                self.Magic:UpdateEquipment(object, delta)
            end

            self:UpdateObject(object, delta)
        end
    end

    self.Targeting:ResolveFlights()
    self.Detection:Update(delta)
    self.Attacks:Step(delta)
    Crime:Update(delta, think)

    for _, command in commands do
        local actor = command.Actor
        local accepted = self:Request(actor, nil, command.Action, command.Source)

        if command.Sequence > 0 then
            if accepted and command.Action == 'Release' then
                local attack = self.Attacks.Active[actor]
                if attack then
                    attack.ReleaseSequence = command.Sequence
                end
            end
            actor:SetAttribute('LastCombatRequest', command.Sequence, true)
            actor:SetAttribute('CombatAccepted', accepted, true)
        end
    end

    self.Attacks:ResumeHeldAttacks()
    self.Magic.Detection:Step(delta, self.Players, objects)

    for _, actor in self.Actors do
        if not actor:GetAttribute('Dead') then
            if actor.ClassName ~= 'Actor' and actor:GetAttribute('Fatigue') < actor:GetAttribute('MaxFatigue') then
                actor:SetAttribute('Fatigue', math.min(actor:GetAttribute('MaxFatigue'), actor:GetAttribute('Fatigue') + delta))
            end

            self.AI:Step(actor, delta)
        end
    end

    self:PublishOutcomes(delta)
    self.AI.Effects:Flush()
end

local combat = Combat.new()
local greetings = Greetings.new(Native, combat.Detection, settings)
local respawn = if not Native.IsPrivate then Respawn.new(combat, SimulationService, Native, Vector3) else nil

Crime:Initialize(combat, SimulationService, settings)

Native.Services.ActorMovementService.AirborneStep:Connect(function(actor, dz, wasGrounded, grounded, launched)
    combat:AirborneStep(actor, dz, wasGrounded, grounded, launched)
end)

-- Restore vitals before admission scripts run and the first client snapshot is sent.
Native.PlayerAdded:Connect(function(player)
    if player.Actor then
        combat:Initialize(player.Actor)
        Crime:FinishSentence(player)

        -- A disconnect during the death animation can leave a pending respawn on disk.
        if respawn and player.Actor:GetAttribute('Dead') then
            respawn:Schedule(player, player.Actor)
        end
    end
end)

function CombatService:ApplyDamage(actor, amount, attacker, continuous)
    assert(actor:IsA('Actor') and (not attacker or attacker:IsA('Actor')), 'Expected actors')
    assert(amount >= 0 and amount < math.huge, 'Expected finite nonnegative damage')
    return combat:ApplyDamage(actor, amount, attacker, continuous, not continuous)
end

function CombatService:BeginAttack(actor, attackType)
    return combat:Request(actor, nil, 'Begin', attackType)
end

function CombatService:ReleaseAttack(actor, target)
    return combat:Request(actor, target, 'Release')
end

function CombatService:CancelAttack(actor)
    return combat:Request(actor, nil, 'Cancel')
end

function CombatService:Attack(actor, target)
    return combat:Request(actor, target, 'Attack')
end

function CombatService:Cast(actor, target, spell)
    return combat:Request(actor, target, 'Cast', spell)
end

function CombatService:UseEnchantment(actor, target, item)
    return combat:Request(actor, target, 'Enchantment', item.Id)
end

function CombatService:SetDifficulty(value)
    assert(value >= -100 and value <= 100)
    combat.Difficulty = value
end

function CombatService:UseSkill(actor, skill, scale)
    return combat.Progression:Use(actor, skill, scale or 1)
end

function CombatService:ServeJail(actor, days)
    local served = combat.Progression:ServeJail(actor, days)

    if served then
        actor:SetAttribute('Bounty', 0, true)
        combat:SaveVitals(actor, true)
    end

    return served
end

local function Step(delta, commands)
    combat:Step(delta, commands)
    greetings:Step(delta, combat.Actors, combat.Players)

    if respawn then
        respawn:Step(delta)
    end
end

local function ChangeStat(actor, action, name, value)
    combat:Initialize(actor)

    if action == 'Use' then
        return combat.Progression:Use(actor, name, value, true)
    elseif action == 'AddExperience' then
        return combat.Progression:AddExperience(actor, name, value)
    elseif action == 'Current' then
        combat:Change(actor, name, value - actor:GetAttribute(name))
    elseif action == 'Maximum' then
        assert(value >= 1 and value <= 1000000, 'Invalid vital maximum')
        local limits = Native.Load(actor, 'VitalLimits')
        limits[name] = value
        Native.Save(actor, 'VitalLimits', limits, true)
        actor:SetAttribute('Max' .. name, value, true)
        combat:Change(actor, name, 0)
    elseif action == 'Level' then
        assert(value >= 1 and value % 1 == 0, 'Level must be a positive integer')
        actor:SetAttribute('Level', value, true)
        combat:SaveVitals(actor, true)
    end
end

return Step, ChangeStat, combat
