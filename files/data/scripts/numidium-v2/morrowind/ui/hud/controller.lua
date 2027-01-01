local Services = Numidium.Services
local InventoryViewService = Numidium.MorrowindServices.InventoryViewService
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Theme = UI.Morrowind
local Enum = Numidium.Enum
local Layout = require('scripts.numidium-v2.ui.layout')
local BottomLeft = require('scripts.numidium-v2.morrowind.ui.hud.bottom_left')
local HitFader = require('scripts.numidium-v2.morrowind.ui.hud.hit_fader')
local Minimap = require('scripts.numidium-v2.morrowind.ui.hud.minimap')
local Effects = require('scripts.numidium-v2.morrowind.ui.components.active_effects')
local View = require('scripts.numidium-v2.morrowind.ui.tooltips.view')

local cellNameDuration = 5
local effectInterval = 0.25

local HUD = {}
HUD.__index = HUD

-- Closing a panel inside inventory does not disable its HUD counterpart.
local function ShowIndicator(panel)
    return InventoryViewService:IsAllowed(panel)
        and (not InventoryViewService:IsPinned(panel) or InventoryViewService:IsForcedHidden(panel))
end

function HUD.new(mapController, parent)
    local self = setmetatable({}, HUD)
    self.MapController = mapController
    self.EffectTimer = 0
    self.NameTimer = 0

    self.Root = UI.Frame.new()
    self.Root.Name = 'HUD'
    self.Root.Size = LayoutVector.new(1, 0, 1, 0)
    self.Root.Visible = false
    self.Root.Parent = parent or UI.Root
    self.Tooltip = Theme.Tooltip.new()

    self.Hit = HitFader.new(self.Root)
    self.View = View.new(self.Tooltip)
    self.BottomLeft = BottomLeft.new(self.Root, self.Tooltip, self.View)
    self:CreateBottomRight()
    return self
end

function HUD:CreateBottomRight()
    local corner = Layout.Column(self.Root, 13, UI.Insets.new(12, 0, 12, 11))
    corner.Name = 'BottomRight'
    corner.FlexAlignItems = Enum.Alignment.End
    corner.FlexJustifyContent = Enum.Justification.End

    self.CellName = Theme.Label.new(corner, '', LayoutVector.new(1, 0, 0, 24))
    self.CellName.TextAlignH = Enum.Alignment.End
    self.CellName.Name = 'CellName'

    local row = Layout.Row(corner, 4)
    row.Size = LayoutVector.new(1, 0, 0, 65)
    row.FlexAlignItems = Enum.Alignment.End
    row.FlexJustifyContent = Enum.Justification.End

    self.Effects = Effects.new(row, self.Tooltip, self.View, true)
    self.Minimap = Minimap.new(row, self.MapController, self.Tooltip, self.View)
end

function HUD:Mount()
    local damage = Services.ReplicationService:GetEvent('Numidium.Damage')
    damage.OnClientEvent:Connect(function(interrupt)
        self.Hit:Play(interrupt)
    end)
    Services.RunService.PreRender:Connect(function(dt) self:Update(dt) end, self.Root)
end

function HUD:Update(dt)
    local player = Services.PlayerService.LocalPlayer
    local actor = player and player.IsValid and player.Actor

    if not actor or not Services.UIService:IsHUDVisible() then
        self.Hit:Clear()
        if self.Root.Visible then
            self.Root.Visible = false
            self.Tooltip:Hide()
        end

        return
    end

    if not self.Root.Visible then
        self.Root.Visible = true
    end

    self.Hit:Update(dt)
    self.BottomLeft:Update(actor, dt, ShowIndicator('Stats'), ShowIndicator('Inventory'), ShowIndicator('Magic'))
    self:UpdateBottomRight(actor, dt)
end

function HUD:UpdateBottomRight(actor, dt)
    local state = self.MapController.State
    local showMap = state ~= nil and ShowIndicator('Map')
    local showEffects = ShowIndicator('Magic') and actor.Morrowind ~= nil

    if self.Minimap.Root.Visible ~= showMap or self.Effects.Frame.Visible ~= showEffects then
        self.Tooltip:Hide()
        self.Minimap.Root.Visible = showMap
        self.Effects.Frame.Visible = showEffects
        self.EffectTimer = 0
    end

    if state and state.Name ~= self.LastName then
        self.LastName = state.Name
        self.CellName.Text = state.Name
        self.NameTimer = if showMap then cellNameDuration else 0
    end

    self.NameTimer = math.max(self.NameTimer - dt, 0)
    self.CellName.Visible = showMap and self.NameTimer > 0

    if showMap then
        self.Minimap.Canvas:Update(state)
    end

    self.EffectTimer -= dt

    if showEffects and self.EffectTimer <= 0 then
        self.EffectTimer = effectInterval
        self.Effects:Update(actor)
    end
end

return table.freeze(HUD)
