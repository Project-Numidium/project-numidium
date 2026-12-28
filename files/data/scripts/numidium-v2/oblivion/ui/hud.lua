local Services = Numidium.Services
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Vector3 = Numidium.Vector3
local Alignment = Numidium.Enum.Alignment
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local Session = require('scripts.numidium-v2.oblivion.session')
local Opening = require('scripts.numidium-v2.oblivion.ui.opening')
local character = Session.Movement()
local eyeOffset = Vector3.new(0, 0, character.EyeHeight)
local Activation = Services.ActivationService
local rejection = table.freeze({
    Locked = 'This door is locked.',
    Progression = 'You cannot use this yet.',
    Reach = 'That is out of reach.',
    Travel = 'The destination is blocked or unavailable.',
    Stale = 'That has already changed.',
})

local function PlayActivation(event)
    local record = event.Record

    if not record then
        return
    end

    if event.TargetType == 'Door' and event.Action ~= 'Handled' then
        local id = if event.Action == 'Close' then record.CloseSoundId else record.OpenSoundId
        local sound = id and Services.RecordService:GetRecord(id)

        if sound and sound.File and sound.File ~= '' then
            Theme.PlaySound('sound/' .. sound.File)
        end
    elseif event.Action == 'Open' and record.RecordId == 'oblivion.esm:0x4e90c' then
        Theme.PlaySound('sound/fx/doors/drs_prisonsecretwallopen.wav')
    end
end

local HUD = {}
HUD.__index = HUD

function HUD.new()
    local self = setmetatable({}, HUD)
    self.FeedbackTime = 0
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

function HUD:Focus()
    local actor = Services.PlayerService.LocalPlayer.Actor
    local eyes = actor.Position + eyeOffset
    local rotation = actor.Rotation:ToEulerAngles()
    local horizontal = math.cos(rotation.X)
    local direction = Vector3.new(math.sin(rotation.Z) * horizontal, math.cos(rotation.Z) * horizontal, -math.sin(rotation.X))
    return Services.PhysicsService:Raycast(eyes, eyes + direction * Session.ActivationReach)
end

function HUD:Activate(state)
    if not state.Enabled or Services.UIService:IsInputCaptured() or not Services.InputActionService:WasPressed('Activate') then
        return
    end

    if self.Opening:Activate() then
        return
    end

    local hit = self:Focus()
    local target = hit and hit.Object

    if target and (target:IsA('Door') or target:IsA('Activator')) then
        Activation:Request(target.Id, hit.Position)
    end
end

function HUD:Update(dt)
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

    if self.FeedbackTime > 0 then
        self.FeedbackTime -= dt
        return
    end

    local hit = self:Focus()
    local target = hit and hit.Object
    local record = target and target.Record

    -- Unnamed scenery uses the content key as its internal name.
    self.Prompt.Text = if target and (not record or target.Name ~= record.RecordId) then target.Name else ''
end

function HUD:Mount()
    self.Root.Parent = UI.Root
    self.Opening = Opening.new()
    self.Opening:Mount()
    Services.PlayerControlService.InputStep:Connect(function(state) self:Activate(state) end)
    Activation.Activated:Connect(PlayActivation)
    Activation.Resolved:Connect(function(result)
        if result.Result == 'Rejected' then
            self.FeedbackTime = 2
            self.Prompt.Text = rejection[result.Reason] or 'You cannot use that now.'
        else
            self.FeedbackTime = 0
        end
    end)
    Services.RunService.PreRender:Connect(function(dt) self:Update(dt) end)
    Services.RunService.Stopping:Connect(function() self.Root:Destroy() end)
end

return table.freeze(HUD)
