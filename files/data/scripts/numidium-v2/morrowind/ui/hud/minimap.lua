local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Theme = UI.Morrowind
local InventoryViewService = Numidium.Services.InventoryViewService
local MapCanvas = require('scripts.numidium-v2.morrowind.ui.map.canvas')
local View = require('scripts.numidium-v2.morrowind.ui.tooltips.view')

local Minimap = {}
Minimap.__index = Minimap

function Minimap.new(parent, controller, tooltip)
    local self = setmetatable({}, Minimap)
    self.Tooltip = tooltip
    self.View = View.new(tooltip)
    self.Root = Theme.Box.new(parent, LayoutVector.new(0, 65, 0, 65))
    self.Root.Name = 'Minimap'
    self.Canvas = MapCanvas.new(self.Root, controller, {
        FixedZoom = 0.5,
        Tooltip = tooltip,
        BindMarker = function(root, name) self:BindMarker(root, name) end,
    })

    local viewport = self.Canvas.Viewport
    viewport.Size = LayoutVector.new(1, -4, 1, -4)
    viewport.Position = LayoutVector.new(0, 2, 0, 2)
    viewport.PointerDown:Connect(Minimap.OnPress)

    return self
end

function Minimap.OnPress(event)
    if event.ButtonName == 'Left' then
        InventoryViewService:ToggleVisible('Map')
    end
end

function Minimap:BindMarker(root, name)
    root.PointerDown:Connect(Minimap.OnPress)
    self.Tooltip:Bind(root, function() self.View:RenderMessage(name) end)
end

return table.freeze(Minimap)
