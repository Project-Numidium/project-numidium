local UI = Numidium.UI
local Services = Numidium.Services
local Controller = require('scripts.numidium-v2.morrowind.ui.inventory.controller')
local MapController = require('scripts.numidium-v2.morrowind.map_controller')
local controller = Controller.new(MapController.new())
local frame = 0

controller:Mount()

-- A deliberately oversized image tests both GUI scaling and clipping in the presented frame.
local clip = UI.Frame.new()
clip.Position = UI.LayoutVector.new(0, 8, 0, 8)
clip.Size = UI.LayoutVector.new(0, 24, 0, 16)
clip.Overlay = true
clip.ZIndex = 100
clip.Parent = UI.Root

local image = UI.ImageLabel.new()
image.Source = 'white'
image.ColorTint = Numidium.Colors:FromHex('#FF00FF')
image.Size = UI.LayoutVector.new(0, 48, 0, 32)
image.Parent = clip

Services.RunService.PreRender:Connect(function()
    frame += 1

    if frame == 5 then
        controller.Requested = true
    elseif frame == 25 then
        controller.Windows.PlayerWindow.Root:BringToFront()
        clip:BringToFront()
    elseif frame == 90 then
        local label = UI.TextLabel.new()
        local measured = Services.FontService:MeasureText('Ag')

        assert(label.TextSize <= 24 and measured.Y == label.TextSize, 'Font atlas scale leaked into layout')
        label:Destroy()

        local doll = controller.Windows.Doll
        local size = doll.Root.AbsoluteSize

        assert(doll.Root.Visible and size.X > 0 and math.abs(size.Y - 2 * size.X) <= 1)
        assert(doll.Viewport.Texture.Height == doll.Viewport.Texture.Width * 2)
        assert(doll.Viewport:Pick(0.5, 0.5), 'Character preview has no pickable model')
        print('PREVIEW_PASSED')
    end
end)
