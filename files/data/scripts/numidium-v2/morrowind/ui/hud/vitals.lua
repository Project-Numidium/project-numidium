local UI = Numidium.UI
local Services = Numidium.Services
local Layout = require('scripts.numidium-v2.ui.layout')
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')
local Description = require('scripts.numidium-v2.morrowind.ui.tooltips.description')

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
        tooltip:Bind(bar.Root, function()
            local title = Services.L10NService:GetGameString(stat.Key, stat.Id)
            local info = Description.new(title)
            info.Icon = Textures.StatIcons[stat.Id]

            info:Line(Services.L10NService:GetGameString(stat.Help, ''))
            info:Line(bar.Current .. ' / ' .. bar.Maximum)
            view:Render(info)
        end)
    end

    return self
end

function Vitals.OnPress(event)
    if event.ButtonName == 'Left' then
        Services.InventoryViewService:ToggleVisible('Stats')
    end
end

function Vitals:Update(stats)
    for id, bar in self.Bars do
        local vital = stats[id]
        local current = math.modf(vital.Current or 0)

        if id ~= 'Fatigue' then
            current = math.max(0, current)
        end

        bar:SetValue(current, math.floor(vital.Maximum or 0))
    end
end

return table.freeze(Vitals)
