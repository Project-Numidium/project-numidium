local UI = Numidium.UI
local Services = Numidium.Services
local Layout = require('scripts.numidium-v2.ui.layout')
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')

local Vitals = {}
Vitals.__index = Vitals

function Vitals.new(parent, tooltip, view)
    local self = setmetatable({}, Vitals)
    self.Root = Layout.Column(parent, 3)
    self.Root.Name = 'Vitals'
    self.Root.Size = UI.LayoutVector.new(0, 65, 0, 42)
    self.Bars = {}

    for _, stat in StatBar.Vitals do
        local bar = StatBar.Compact(Numidium.Colors:FromHex(stat.Color), 65, 12)
        bar.Root.Name = stat.Id
        bar.Root.Parent = self.Root
        self.Bars[stat.Id] = bar

        bar.Root.PointerDown:Connect(Vitals.OnPress)
        bar:BindVitalTooltip(bar.Root, tooltip, function() view:RenderVital(stat, bar) end)
    end

    return self
end

function Vitals.OnPress(event)
    if event.ButtonName == 'Left' then
        Numidium.MorrowindServices.InventoryViewService:ToggleVisible('Stats')
    end
end

function Vitals:Update(stats)
    for id, bar in self.Bars do
        bar:SetVital(id, stats[id])
    end
end

return table.freeze(Vitals)
