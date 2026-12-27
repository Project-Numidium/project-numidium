local Services = Numidium.Services
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Vector3 = Numidium.Vector3
local Alignment = Numidium.Enum.Alignment
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local Session = require('scripts.numidium-v2.oblivion.session')
local character = Session.Movement()
local eyeOffset = Vector3.new(0, 0, character.EyeHeight)
local reach = 192

local HUD = {}
HUD.__index = HUD

function HUD.new()
    local self = setmetatable({}, HUD)
    self.Actor = Services.PlayerService.LocalPlayer.Actor
    self.Root = UI.Frame.new()
    self.Root.Name = 'OblivionHUD'
    self.Root.Size = LayoutVector.new(1, 0, 1, 0)

    self.Reticle = UI.ImageLabel.new()
    self.Reticle.Source = Theme.Reticle
    self.Reticle.Parent = self.Root

    self.Prompt = UI.TextLabel.new()
    self.Prompt.Name = 'FocusPrompt'
    self.Prompt.TextAlignH = Alignment.Center
    self.Prompt.TextAlignV = Alignment.Center
    self.Prompt.TextColor = Theme.Highlight
    self.Prompt.Font = 'Oblivion.Shadowed'
    self.Prompt.Parent = self.Root
    return self
end

function HUD:Update()
    self.Root.Visible = not Services.UIService:IsInputCaptured()

    if not self.Root.Visible then
        return
    end

    local width, height = UI.GetViewportSize()
    local size = math.max(12, math.round(math.min(width / 1280, height / 960) * 32))

    if size ~= self.Size then
        self.Size = size
        self.Reticle.Size = LayoutVector.new(0, size, 0, size)
        -- The stock 64-pixel texture has its center mark at (18, 18).
        local center = math.round(size * 18 / 64)
        self.Reticle.Position = LayoutVector.new(0.5, -center, 0.5, -center)

        self.Prompt.TextSize = size
        self.Prompt.Size = LayoutVector.new(1, 0, 0, size * 2)
        self.Prompt.Position = LayoutVector.new(0, 0, 0.5, size)
    end

    local eyes = self.Actor.Position + eyeOffset
    local rotation = self.Actor.Rotation:ToEulerAngles()
    local horizontal = math.cos(rotation.X)
    local direction = Vector3.new(math.sin(rotation.Z) * horizontal, math.cos(rotation.Z) * horizontal, -math.sin(rotation.X))
    local hit = Services.PhysicsService:Raycast(eyes, eyes + direction * reach)
    local target = hit and hit.Object
    local record = target and target.Record

    -- Unnamed scenery uses the content key as its internal name.
    self.Prompt.Text = if target and (not record or target.Name ~= record.RecordId) then target.Name else ''
end

function HUD:Mount()
    self.Root.Parent = UI.Root
    Services.RunService.PreRender:Connect(function() self:Update() end)
    Services.RunService.Stopping:Connect(function() self.Root:Destroy() end)
end

return table.freeze(HUD)
