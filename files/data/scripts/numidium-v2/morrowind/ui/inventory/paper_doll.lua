local Vector3 = Numidium.Vector3
local Quaternion = Numidium.Quaternion
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local RenderTextureService = Numidium.Services.RenderTextureService
local Signal = require('scripts.numidium-v2.signal')

local PaperDoll = {}
PaperDoll.__index = PaperDoll

function PaperDoll.new()
    local self = setmetatable({}, PaperDoll)

    self.Root = UI.ImageLabel.new()
    self.Root.Name = 'PaperDoll'
    self.Root.Size = LayoutVector.new(1, 0, 1, 0)
    self.Root.AspectRatio = .5
    self.Root.DominantAxis = Numidium.Enum.DominantAxis.Y
    self.Root.GridAlignSelf = Numidium.Enum.Alignment.Center
    self.Root.GridJustifySelf = Numidium.Enum.Alignment.Center

    self.Activated = Signal.new()
    self.Highlighted = Signal.new()

    self.Root.PointerDown:Connect(function(event) self:OnPointerDown(event) end)
    self.Root.PointerEnter:Connect(function(event) self:OnPointerMove(event) end)
    self.Root.PointerMove:Connect(function(event) self:OnPointerMove(event) end)
    self.Root.PointerUp:Connect(function(event) self:OnPointerUp(event) end)
    self.Root.PointerLeave:Connect(function()
        self.Hover = nil
        self.Highlighted:Fire(nil)
    end)
    self.Root.InputCancelled:Connect(function() self.Press = nil end)
    self.Root.TouchTap:Connect(function(event) self.Activated:Fire(self:Pick(event)) end)

    return self
end

function PaperDoll:Update(equipment, preview)
    if not self.Viewport then
        -- Keep the projection stable while the window is laid out or resized.
        self.Viewport = RenderTextureService:CreateViewport(512, 1024)
        local camera = self.Viewport.Camera

        camera.Position = Vector3.new(0, 700, 71)
        camera.Target = Vector3.new(0, 0, 71)
        camera.FieldOfView = 12.3
        camera.NearPlane = 4

        self.Character = self.Viewport.Root:AddLocalPlayer()
        self.Root.Source = self.Viewport.Texture
        self.Angle = 0
    end

    local slots = preview and preview.HiddenSlots
    local hidden = if slots then table.concat(slots, ',') else ''

    if self.Equipment ~= equipment or self.Revision ~= equipment.Revision or self.Hidden ~= hidden then
        self.Hidden = hidden
        self.Equipment = equipment
        self.Revision = equipment.Revision
        self.Viewport:Refresh(slots)
        self.RefreshHover = true
    elseif self.RefreshHover and self.Hover and not self.Press then
        self.RefreshHover = false
        self.Highlighted:Fire(self:Pick(self.Hover))
    end
end

function PaperDoll:Pick(event)
    if not self.Viewport or not self.Equipment.IsValid then
        return nil
    end

    local size = self.Root.AbsoluteSize
    if size.X <= 0 or size.Y <= 0 then
        return nil
    end

    local hit = self.Viewport:Pick(event.LocalX / size.X, event.LocalY / size.Y)

    if hit and hit.EquipmentSlot then
        return self.Equipment:GetItem(hit.EquipmentSlot)
    end

    return nil
end

function PaperDoll:OnPointerDown(event)
    if event.ButtonName == 'Left' then
        self.Press = event.LocalX
        self.Turned = false
    end
end

function PaperDoll:OnPointerMove(event)
    if self.Press and self.Character then
        local delta = event.LocalX - self.Press

        if self.Turned or math.abs(delta) > 3 then
            if not self.Turned then
                self.Hover = nil
                self.Highlighted:Fire(nil)
            end

            self.Angle += delta * .02
            self.Character.Rotation = Quaternion.FromEulerAngles(0, 0, -self.Angle)
            self.Turned = true
            self.Press = event.LocalX
        end
    else
        self.Hover = event
        self.RefreshHover = false
        self.Highlighted:Fire(self:Pick(event))
    end
end

function PaperDoll:OnPointerUp(event)
    if event.ButtonName == 'Left' and self.Press then
        self.Press = nil

        if not self.Turned then
            self.Activated:Fire(self:Pick(event))
        end
    end
end

function PaperDoll:Release()
    if self.Viewport then
        self.Root.Source = nil
        self.Viewport:Destroy()
        self.Viewport = nil
        self.Character = nil
        self.Equipment = nil
        self.Hover = nil
        self.Press = nil
    end
end

return table.freeze({new = PaperDoll.new})
