local UI = Numidium.UI
local Enum = Numidium.Enum
local Layout = require('scripts.numidium-v2.ui.layout')
local Vitals = require('scripts.numidium-v2.morrowind.ui.hud.vitals')
local Weapon = require('scripts.numidium-v2.morrowind.ui.hud.weapon')
local Magic = require('scripts.numidium-v2.morrowind.ui.hud.magic')
local Sneak = require('scripts.numidium-v2.morrowind.ui.hud.sneak')
local EnemyHealth = require('scripts.numidium-v2.morrowind.ui.hud.enemy_health')
local SelectionName = require('scripts.numidium-v2.morrowind.ui.hud.selection_name')

local BottomLeft = {}
BottomLeft.__index = BottomLeft

function BottomLeft.new(parent, tooltip, view)
    local self = setmetatable({}, BottomLeft)
    self.Root = Layout.Column(parent, 3, UI.Insets.new(12, 0, 12, 11))
    self.Root.Name = 'BottomLeft'
    self.Root.FlexAlignItems = Enum.Alignment.Start
    self.Root.FlexJustifyContent = Enum.Justification.End
    self.Tooltip = tooltip
    self.Selection = SelectionName.new(self.Root)
    self.Enemy = EnemyHealth.new(self.Root)

    local row = Layout.Row(self.Root, 4)
    row.Size = UI.LayoutVector.new(1, 0, 0, 42)
    row.FlexAlignItems = Enum.Alignment.Start

    self.Vitals = Vitals.new(row, tooltip, view)
    self.Weapon = Weapon.new(row, tooltip, view, self.Selection)
    self.Magic = Magic.new(row, tooltip, view, self.Selection)
    self.Sneak = Sneak.new(row)

    return self
end

function BottomLeft:Update(actor, dt, showStats, showWeapon, showMagic)
    if self.Vitals.Root.Visible ~= showStats or self.Weapon.Root.Visible ~= showWeapon
        or self.Magic.Root.Visible ~= showMagic then
        self.Tooltip:Hide()
        self.Vitals.Root.Visible = showStats
        self.Weapon.Root.Visible = showWeapon
        self.Magic.Root.Visible = showMagic
    end

    if showStats then
        self.Vitals:Update(actor.Morrowind.Stats)
    end

    -- Equipping a weapon can clear a spell in the same frame. Show the weapon name last.
    self.Magic:Update(actor, dt)
    self.Weapon:Update(actor)
    self.Sneak:Update(actor)
    self.Enemy:Update(dt)
    self.Selection:Update(dt)
end

return table.freeze(BottomLeft)
