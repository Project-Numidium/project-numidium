-- Morrowind multiplayer death policy. Travel through the same server path as a teleport.
local Respawn = {}
Respawn.__index = Respawn

local seydaNeen = 'Esm3ExteriorCell:-2:-9'
local ship = 'Imperial Prison Ship'

function Respawn.new(combat, simulation, native, vector3)
    local self = setmetatable({}, Respawn)

    self.Combat = combat
    self.Simulation = simulation
    self.Native = native
    self.Vector3 = vector3
    self.Pending = {}

    native.CharacterDied:Connect(function(player, actor)
        self:Schedule(player, actor)
    end)

    return self
end

function Respawn:Schedule(player, actor)
    local keys = self.Combat.Animation:GetAnimationKeys('meshes/xbase_anim.kf', 'death1')
    local duration = if keys.start and keys.stop then keys.stop - keys.start else 3

    self.Pending[player] = { Actor = actor, Remaining = math.max(1, duration) }
end

function Respawn:Relocate(player)
    local stage = self.Native.ReadGlobal(player, 'CharGenState')

    if stage and stage >= 0 then
        return self.Simulation:TeleportPlayer(player, ship, self.Vector3.new(61, -135, 24), math.rad(340))
    end

    -- The marker's door destination is inside the prison. We want its exterior placement.
    local position, yaw = self.Simulation:GetMarkerPlacement(seydaNeen, 'prisonmarker')

    if not position then
        position = self.Vector3.new(-10204, -71510, 328)
        yaw = 3.9
    end

    return self.Simulation:TeleportPlayer(player, seydaNeen, position, yaw)
end

function Respawn:Revive(actor)
    for key, effect in self.Native.Load(actor) do
        if key:match('^Effect') and effect.Remaining then
            self.Combat.Magic:Remove(actor, key, effect)
        end
    end

    for _, stat in {'Health', 'Magicka', 'Fatigue'} do
        actor:SetAttribute(stat, actor:GetAttribute('Max' .. stat), stat ~= 'Fatigue')
    end

    actor:SetAttribute('KnockedDown', nil, true)
    actor:SetAttribute('Stagger', nil, true)
    actor:SetAttribute('Stance', 'Nothing', true)
    actor:SetAttribute('Dead', false, true)

    self.Combat:SaveVitals(actor, true)
end

function Respawn:Step(delta)
    for player, pending in self.Pending do
        local actor = pending.Actor

        if not player.IsValid or not actor.IsValid or player.Actor ~= actor or not actor:GetAttribute('Dead') then
            self.Pending[player] = nil
            continue
        end

        pending.Remaining -= delta

        if pending.Remaining <= 0 then
            self.Pending[player] = nil

            if not self:Relocate(player) then
                -- Missing or obstructed destinations in modified content must not strand a dead player.
                print('Unable to reach the respawn point, reviving in place')
            end

            self:Revive(actor)
        end
    end
end

return Respawn
