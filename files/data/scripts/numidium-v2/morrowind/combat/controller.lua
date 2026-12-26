local Weapons, Spells, Effects, Movement, Targets = ...

local Controller = {}
Controller.__index = Controller
local reactionTime = 0.25
local deviation = 0.1

function Controller.new(combat)
    local self = setmetatable({}, Controller)
    self.Combat = combat
    self.Native = combat.Native
    self.Weapons = Weapons.new(combat)
    self.Spells = Spells.new(combat)
    self.Effects = Effects.new(combat)
    self.Movement = Movement.new(combat)
    self.Targets = Targets.new(combat)
    self.States = setmetatable({}, {__mode = 'k'})
    self.Reactions = setmetatable({}, {__mode = 'k'})

    return self
end

function Controller:Reset(actor, opponent)
    self.States[actor] = nil
    self.Reactions[actor] = nil
    self.Targets:Forget(actor, opponent)

    if actor.ClassName ~= 'Actor' and actor:GetAttribute('Stance') then
        self.Combat.Magic.Selections[actor] = nil
        actor:SetAttribute('Stance', nil, true)
    end
end

function Controller:ReactionDue(actor, delta)
    local remaining = self.Reactions[actor] or (math.random() * 2 - 1) * deviation

    if remaining > 0 then
        self.Reactions[actor] = remaining - delta
        return false
    end

    self.Reactions[actor] = reactionTime + (math.random() * 2 - 1) * deviation
    return true
end

function Controller:Choose(actor, target, distance)
    if actor:IsA('NPC') and actor:GetAttribute('Werewolf') then
        return {Kind = 'Weapon', Data = {}, Ranged = false, Reach = self.Combat:MeleeReach(actor, {})}
    end

    local identity = self.Native.Identity(actor)
    local context = {
        Actor = actor,
        Target = target,
        Items = if actor.Inventory then actor.Inventory:GetItems() else {},
        Underwater = Movement.Underwater(actor, 0.75) or Movement.Underwater(target, 0.75),
        OutsideReach = distance >= self.Movement:MaxAttackDistance(target),
        Self = Spells.Active(self.Native.Load(actor), identity),
        Enemy = Spells.Active(self.Native.Load(target), identity),
    }

    context.Ammo = self.Weapons:FindAmmo(context)

    -- Strict comparisons preserve inventory order on ties, with natural attacks as fallback.
    local best = {Kind = 'Weapon', Score = 0, Confidence = 0, Data = {}}
    best = self.Spells:ChooseItem(context, best)
    best = self.Weapons:Choose(context, best)
    best = self.Spells:ChooseSpell(context, best)

    if self.Movement:ShouldFlee(context, best) then
        return {Kind = 'Flee'}
    end

    best.Ranged = best.Ranged or best.Range == 'target'
    best.Reach = self.Movement:Reach(actor, best)
    return best
end

function Controller:Prepare(actor, state, action)
    local previous = actor:GetAttribute('Stance') or 'Nothing'
    local stance = if action.Kind == 'Weapon' then 'Weapon'
        elseif action.Kind == 'Cast' or action.Kind == 'Enchantment' then 'Spell'
        elseif action.Kind == 'Consume' then previous else 'Nothing'
    local attacks = self.Combat.Attacks

    -- A direct weapon swap skips both clips. When changing stance, keep the old
    -- item until detach and re-evaluate the proposed action after sheathing.
    if previous ~= stance and previous ~= 'Nothing' and stance ~= 'Nothing' then
        local duration = attacks:EquipmentTime(actor, previous, 'unequip')

        if duration > 0 then
            actor:SetAttribute('Stance', 'Nothing', true)
            self.Combat.Magic.Selections[actor] = nil
            state.Transition = duration
            state.Action = action
            return true
        end
    end

    if action.Kind == 'Weapon' then
        local oldWeapon = actor.Equipment:GetItem('CarriedRight')

        if not self.Weapons:Equip(actor, action) then
            return false
        end

        if not state.Action or state.Action.Kind ~= 'Weapon' or state.Action.Ranged ~= action.Ranged then
            state.ApproachComplete = false
        end

        if previous ~= stance or (oldWeapon ~= action.Item and (not oldWeapon or not action.Item)) then
            state.Transition = attacks:EquipmentTime(actor, stance, 'equip')
        elseif oldWeapon ~= action.Item then
            state.Transition = 0
        end
    elseif stance == 'Spell' and previous ~= stance then
        state.Transition = attacks:EquipmentTime(actor, stance, 'equip')
    elseif action.Kind == 'Flee' and (not state.Action or state.Action.Kind ~= 'Flee') then
        self.Combat:TryVoice(actor, state.Target, 'flee', 100)
    end

    if actor:GetAttribute('Stance') ~= stance then
        actor:SetAttribute('Stance', stance, true)
    end

    if action.Kind ~= 'Consume' then
        self.Combat.Magic.Selections[actor] = if stance == 'Spell' then action else nil
    end

    state.Action = action
    state.Cooldown = if action.Kind == 'Flee' then 3 else 0
    return true
end

-- The AI samples an attack in proportion to average damage. The player's
-- "always use best attack" preference remains deterministic.
function Controller:Direction(data)
    if not data.Type then
        return self.Combat.Attacks.BestDirection(data)
    end

    local slash = math.floor(((data.SlashMin or 0) + (data.SlashMax or 0)) / 2)
    local chop = math.floor((data.Min + data.Max) / 2)
    local thrust = math.floor(((data.ThrustMin or 0) + (data.ThrustMax or 0)) / 2)
    local roll = math.random() * (slash + chop + thrust)

    if roll < slash then
        return 'slash'
    elseif roll < slash + thrust then
        return 'thrust'
    end

    return 'chop'
end

function Controller:Execute(actor, state)
    local action = state.Action
    local target = state.Target
    local combat = self.Combat

    if action.Kind == 'Weapon' or action.Kind == 'Cast' then
        if state.Delay and state.Delay > 0 then
            state.Delay -= reactionTime
            return
        end

        if action.Kind == 'Weapon' then
            if not combat:Request(actor, target, 'AI', self:Direction(action.Data)) then
                return
            end

            combat.Attacks.Active[actor].FacingTolerance = self.Movement.Tolerance(action)
        elseif not combat.Attacks:BeginCast(actor, target, action.Source, action.Range) then
            return
        end

        local settings = combat.Settings
        local delay = if actor:IsA('NPC') then settings.fcombatdelaynpc else settings.fcombatdelaycreature
        state.Delay = (delay or 0) + math.min(0.9, math.random(0, 99) * 0.01)

        if action.Kind == 'Weapon' or action.Range == 'target' then
            combat:TryVoice(actor, target, 'attack', settings.ivoiceattackodds or 10)
        end
    elseif action.Kind == 'Consume' then
        if action.Item.IsValid and action.Item.Parent == actor.Inventory and action.Item.Count > 0
            and combat:Request(actor, actor, 'Consume', action.Source) then
            self.Native.Spend(action.Item, 0, 0, true)
            state.Cooldown = 0.75
        end
    elseif combat:Request(actor, target, 'Enchantment', action.Source) then
        state.Cooldown = 0.75
    end
end

function Controller:UpdateCast(actor, state, cast, delta, think)
    local target = state.Target
    local distance = self.Movement.Distance(actor, target)

    -- Hit marks the release key, even for a projectile still in flight. Preview
    -- the next action's reach without equipping or attacking over the cast.
    if cast.Hit then
        if not cast.FollowUp or cast.FollowUp.Target ~= target then
            -- Revalidate the plan as soon as this clip ends, even between AI ticks.
            state.Action = nil
            cast.FollowUp = {
                Target = target,
                Action = self:Choose(actor, target, distance),
                CastFollowUp = true,
                Stuck = 0,
                Dodge = 0,
            }
        end

        -- Count the recovery towards the attack delay instead of stacking both waits.
        state.Delay = math.max(0, (state.Delay or 0) - math.min(delta, cast.Elapsed - cast.HitAt))
        self.Movement:Update(actor, cast.FollowUp, distance, delta, think and cast.FollowUp.Action.Ranged)
    elseif state.Action then
        self.Movement:Update(actor, state, distance, delta, think and state.Action.Ranged)
    end
end

function Controller:Step(actor, delta)
    local combat = self.Combat
    local think = actor.ClassName ~= 'Actor' and self:ReactionDue(actor, delta)
    local target = self.Targets:Update(actor, think)

    if not target or actor.ClassName == 'Actor' then
        return
    end

    local state = self.States[actor]

    if not state or state.Target ~= target then
        state = {Target = target, Cooldown = 0, Stuck = 0, Dodge = 0, Transition = if state then state.Transition else 0}
        self.States[actor] = state
    end

    state.Cooldown -= delta
    state.Transition = math.max(0, state.Transition - delta)

    if actor:GetAttribute('Stagger') or (actor:GetAttribute('Paralyze') or 0) > 0
        or actor:GetAttribute('PlayerControlsDisabled') or actor:GetAttribute('Fatigue') <= 0
        or combat.Detection:LostTarget(actor, target) then
        state.BackingUp = nil
        self.Native.StopMoving(actor)
        return
    end

    local attack = combat.Attacks.Active[actor]

    if attack and attack.Spell then
        self:UpdateCast(actor, state, attack, delta, think)
        return
    end

    local distance = self.Movement.Distance(actor, target)
    -- Reconsider the loadout during a draw, but keep the old gear attached
    -- while sheathing. Only a finished draw can start an attack below.
    local sheathing = state.Transition > 0 and actor:GetAttribute('Stance') == 'Nothing'
    local decide = not attack and not sheathing and state.Cooldown <= 0.00001 and (think or not state.Action)
        and not self.Native.Load(actor).Cooldown

    if decide and not self:Prepare(actor, state, self:Choose(actor, target, distance)) then
        state.Action = nil
        self.Native.StopMoving(actor)
        return
    end

    if not state.Action then
        self.Native.StopMoving(actor)

        if attack then
            self.Native.FaceTarget(actor, target, delta)
        end

        return
    end

    if self.Movement:Update(actor, state, distance, delta, think) and decide and state.Transition == 0 then
        self:Execute(actor, state)
    end
end

return Controller
