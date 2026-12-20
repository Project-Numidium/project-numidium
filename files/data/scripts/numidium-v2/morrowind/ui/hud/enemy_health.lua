local Services = Numidium.Services
local GameSettings = Numidium.Morrowind.Records.GameSettings
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')

local EnemyHealth = {}
EnemyHealth.__index = EnemyHealth

function EnemyHealth.new(parent)
    local self = setmetatable({}, EnemyHealth)
    local duration = GameSettings:Get('fNPCHealthBarTime')
    local fade = GameSettings:Get('fNPCHealthBarFade')
    self.Duration = if duration then duration.Value else 5
    self.Fade = if fade then fade.Value else 1
    self.Bar = StatBar.Compact(Numidium.Colors:FromHex('#ffba00'), 65, 12)

    self.Root = self.Bar.Root
    self.Root.Name = 'EnemyHealth'
    self.Root.Visible = false
    self.Root.Parent = parent

    local outcomes = Services.ReplicationService:GetEvent('Numidium.CombatOutcome')
    outcomes.OnClientEvent:Connect(function(target, kind, percent)
        self:OnOutcome(target, kind, percent)
    end)

    return self
end

function EnemyHealth:OnOutcome(target, kind, percent)
    if kind == 'HealthChanged' then
        if self.Target ~= target then
            return
        end
    else
        self.Target = target
        self.Remaining = self.Duration
    end

    self.Bar:SetValue(percent, 100)
end

function EnemyHealth:Update(dt)
    if not self.Target then
        return
    end

    if not Services.UIService:IsPaused() then
        self.Remaining -= dt
    end

    if self.Remaining <= 0 or not self.Target.IsValid then
        self.Target = nil
        self.Root.Visible = false
        return
    end

    self.Root.Visible = true
    self.Root.Opacity = if self.Fade > 0 then math.min(1, self.Remaining / self.Fade) else 1
end

return table.freeze(EnemyHealth)
