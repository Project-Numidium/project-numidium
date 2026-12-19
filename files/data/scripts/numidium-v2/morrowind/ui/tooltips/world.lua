local Services = Numidium.Services
local Vector3 = Numidium.Vector3
local UIService = Services.UIService
local controls = Services.PlayerControlService
local gameplay = Services.SettingsService.Gameplay
local Ownership = require('scripts.numidium-v2.morrowind.ownership')
local View = require('scripts.numidium-v2.morrowind.ui.tooltips.view')

local WorldTooltip = {}
WorldTooltip.__index = WorldTooltip

local displayFields = {
    Name = true, Parent = true, Record = true, Count = true, Condition = true, Charge = true,
    Owner = true, Faction = true, OwnerGlobal = true, OwnerRank = true, ViewerData = true,
    Disabled = true, Locked = true, LockLevel = true, Trapped = true, DestinationCellId = true,
    Dead = true, CombatTarget = true, KnockedDown = true, Fleeing = true,
}
local settings = {
    'ShowOwned', 'HighlightOwnedItems', 'ShowMeleeInfo', 'ShowEffectDuration', 'ShowProjectileDamage',
    'AllowStealingFromKnockedOutActors',
}

function WorldTooltip.new()
    local self = setmetatable({}, WorldTooltip)
    self.Tooltip = Numidium.UI.Morrowind.Tooltip.new()
    self.Tooltip.Root.Name = 'WorldTooltip'
    self.Tooltip.Root.ZIndex = 1
    self.View = View.new(self.Tooltip)
    self.Player = Services.PlayerService.LocalPlayer
    self.Ownership = Ownership.new()

    return self
end

function WorldTooltip:Mount()
    controls.FocusChanged:Connect(function(target) self:SetFocus(target) end)
    self.Player:GetPropertyChangedSignal('ViewerData'):Connect(function() self.Dirty = true end)

    local actor = self.Player.Actor

    if actor then
        actor:GetAttributeChangedSignal('Sneaking'):Connect(function() self.Dirty = true end)
        actor:GetPropertyChangedSignal('Morrowind.Stats'):Connect(function() self.Dirty = true end)
    end

    for _, name in settings do
        gameplay:GetChangedSignal(name):Connect(function() self.Dirty = true end, self.Tooltip.Root)
    end

    self:SetFocus(controls:GetFocusObject())
    Services.RunService.PreRender:Connect(function() self:Update() end, self.Tooltip.Root)
end

function WorldTooltip:SetFocus(target)
    if self.Connection then
        self.Connection:Disconnect()
        self.Connection = nil
    end

    self.Target = target
    self.Dirty = true

    if target then
        self.Connection = target.Changed:Connect(function(field)
            if displayFields[field] or (field == 'Revision' and target:IsA('Item')) then
                self.Dirty = true
            end
        end)
    end
end

local function CanDescribe(target)
    if target.Name == '' or target:GetAttribute('Disabled') or target:IsA('Static') then
        return false
    end

    if target:IsA('Light') and target.Record and not target.Record.IsCarryable then
        return false
    end

    if target:IsA('Actor') and target:GetAttribute('CombatTarget') then
        return target:GetAttribute('Dead') or target:GetAttribute('Fleeing')
            or (target:IsA('NPC') and gameplay.AllowStealingFromKnockedOutActors and target:GetAttribute('KnockedDown'))
    end

    return true
end

function WorldTooltip:SetHighlight(highlight)
    if self.Highlight ~= highlight then
        self.Highlight = highlight
        UIService:SetCrosshairHighlighted(highlight)
    end
end

function WorldTooltip:Refresh(target)
    self.Visible = CanDescribe(target)
    self.Dirty = false

    if not self.Visible then
        self.Tooltip:Hide()
        self:SetHighlight(false)
        return
    end

    local restricted = not self.Ownership:CanUse(self.Player.Actor, target)
    local highlight = gameplay.HighlightOwnedItems and restricted
    self:SetHighlight(restricted and (gameplay.ShowOwned == 2 or gameplay.ShowOwned == 3))

    if target:IsA('Item') then
        self.View:RenderItem(target, true, highlight)
    else
        self.View:RenderTarget(target, highlight)
    end
end

local function ProjectTop(target)
    local minimum, maximum = target:GetBoundingBox()

    if not minimum or not maximum then
        return 0
    end

    local top = Vector3.new((minimum.X + maximum.X) / 2, (minimum.Y + maximum.Y) / 2, maximum.Z)
    local point = Services.RenderService:ViewportPointFromWorld(top)

    return if point then point.Y else 0
end

function WorldTooltip:Update()
    local target = self.Target

    if not target or not target.IsValid or UIService:IsInputCaptured() or UIService:IsNativeUIActive()
        or not UIService:IsHUDVisible() then
        if self.Visible then
            self.Visible = false
            self.Dirty = true
            self.Tooltip:Hide()
        end

        self:SetHighlight(false)
        return
    end

    local fullHelp = UIService:IsFullHelpEnabled()

    if self.Dirty or self.FullHelp ~= fullHelp then
        self.FullHelp = fullHelp
        self:Refresh(target)
    end

    if self.Visible then
        self.Tooltip:PlaceAbove(ProjectTop(target))
    end
end

return table.freeze(WorldTooltip)
