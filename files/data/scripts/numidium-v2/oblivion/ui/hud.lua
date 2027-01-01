local Services = Numidium.Services
local UI = Numidium.UI
local Vector3 = Numidium.Vector3
local Alignment = Numidium.Enum.Alignment
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local StatusStrip = require('scripts.numidium-v2.oblivion.ui.status_strip')
local Session = require('scripts.numidium-v2.oblivion.session')
local InventoryMenu = require('scripts.numidium-v2.oblivion.ui.inventory')
local Interaction = require('scripts.numidium-v2.oblivion.ui.interaction')
local character = Session.Movement()
local eyeOffset = Vector3.new(0, 0, character.EyeHeight)
local Activation = Services.ActivationService
local rejection = table.freeze({
    Progression = 'You cannot use this yet.',
    Reach = 'That is out of reach.',
    Travel = 'The destination is blocked or unavailable.',
    Stale = 'That has already changed.',
})

local sounds = {}
local pending = {}
local function PlaySequence(event)
    local keys = Services.AnimationService:GetSequenceEvents(event.TargetId, event.Action)
    local scheduled = false
    for _, key in keys or {} do
        local name = key.Text:match('^sound:%s*(.+)$')
        if name then
            local sound = sounds[name] or Services.RecordService:GetByEditorId('SOUN', name)
            if sound and sound.File ~= '' then
                sounds[name] = sound
                table.insert(pending, {Target = event.TargetId, Delay = key.Time, Path = 'sound/' .. sound.File})
                scheduled = true
            end
        end
    end
    return scheduled
end

local function PlayActivation(event)
    local record = event.Record

    if not record then
        return
    end

    for index = #pending, 1, -1 do
        if pending[index].Target == event.TargetId then
            table.remove(pending, index)
        end
    end
    if PlaySequence(event) then
        return
    end
    if event.TargetType == 'Door' and event.Action ~= 'Handled' then
        local id = if event.Action == 'Close' then record.CloseSoundId else record.OpenSoundId
        local sound = id and Services.RecordService:GetRecord(id)

        if sound and sound.File and sound.File ~= '' then
            Theme.PlaySound('sound/' .. sound.File)
        end
    end
end

local controlFadeSeconds = 0.25
local HUD = {}
HUD.__index = HUD

function HUD.new()
    local self = setmetatable({}, HUD)
    self.FeedbackTime = 0
    self.Root = UI.Frame.new()
    self.Root.Name = 'OblivionHUD'
    self.Root.Size = Artwork.Layout(1, 0, 1, 0)

    self.Reticle = UI.ImageLabel.new()
    self.Reticle.Source = Theme.Reticle
    self.Reticle.Opacity = 0.5
    self.Reticle.Parent = self.Root

    self.Status = StatusStrip.new(self.Root)
    self.Action = UI.Frame.new()
    self.Action.Parent = self.Root
    self.Icon = Artwork.Image(self.Action, Theme.ActivateIcons, 0, 0, 512, 32)
    self.Lock = UI.Frame.new()
    self.Lock.Parent = self.Root
    self.LockIcon = Artwork.Image(self.Lock, Theme.SmallIcons, 0, 0, 512, 32)

    local function Label(name)
        local label = UI.TextLabel.new()
        label.Name = name
        label.TextAlignH = Alignment.End
        label.TextAlignV = Alignment.Center
        label.TextColor = Theme.Highlight
        label.Font = 'Oblivion.Shadowed'
        label.Parent = self.Root
        return label
    end

    self.Prompt = Label('FocusPrompt')
    self.Detail = Label('FocusDetail')
    return self
end

function HUD:Focus()
    local actor = Services.PlayerService.LocalPlayer.Actor
    local eyes = actor.Position + eyeOffset
    local rotation = actor.Rotation:ToEulerAngles()
    local horizontal = math.cos(rotation.X)
    local direction = Vector3.new(math.sin(rotation.Z) * horizontal, math.cos(rotation.Z) * horizontal, -math.sin(rotation.X))
    return Services.PhysicsService:Raycast(eyes, eyes + direction * Session.ActivationReach, {
        IgnoreActors = false,
        Exclude = {actor},
    })
end

function HUD:Activate(state)
    if not state.Enabled or Services.UIService:IsInputCaptured() then
        return
    end
    if Services.InputActionService:WasPressed('Oblivion.Inventory') then
        self.Inventory:ShowBag(false)
        return
    end
    if state.Stance == 'Weapon' and Services.InputActionService:WasPressed('Oblivion.Attack') then
        self.Interaction.Request:FireServer('Attack')
        return
    end
    if not Services.InputActionService:WasPressed('Activate') then
        return
    end

    local hit = self:Focus()
    local target = hit and hit.Object

    if target and target:IsA('Item') then
        Services.InventoryService:Request('Pickup', target, target.Count, nil, nil, hit.Position)
    elseif target and target:IsA('Container') then
        Services.InventoryService:Request('Open', target)
    elseif target and (target:IsA('Door') or target:IsA('Activator') or target:IsA('NPC')) then
        Activation:Request(target.Id, hit.Position)
    end
end

local function ActionIndex(target)
    if target:IsA('Door') then
        return 7
    elseif target:IsA('Actor') then
        return 6
    elseif target:IsA('Container') then
        return 1
    elseif target:IsA('Activator') or target:IsA('Item') then
        return 0
    end

    return nil
end

local difficulties = table.freeze({'Very Easy', 'Easy', 'Average', 'Hard', 'Very Hard'})

local function LockText(target)
    if not target.Locked then
        return ''
    end

    local level = target.LockLevel or 0
    if level >= 100 then
        return 'Needs a key'
    end

    return difficulties[math.clamp(math.ceil(level / 20), 1, #difficulties)]
end

function HUD:ShowTarget(target, scale)
    local record = target and target.Record
    local name = if target and (not record or target.Name ~= record.RecordId) then target.Name else ''
    local index = if name ~= '' then ActionIndex(target) else nil
    local owner = target and target.OwnerId
    local crime = owner and owner ~= '' and owner ~= 'oblivion.esm:0x7'
    local detail = if index then LockText(target) else ''
    local prompt = if self.FeedbackTime > 0 then self.Feedback else name
    if self.FeedbackTime > 0 then
        detail = ''
    end

    if self.Scale == scale and self.Prompt.Text == prompt and self.Detail.Text == detail
        and self.ActionIndex == index and self.Crime == crime then
        return
    end

    self.Scale = scale
    self.ActionIndex = index
    self.Crime = crime
    self.Reticle.Visible = index == nil
    self.Reticle.Size = Artwork.Layout(0, 37 * scale, 0, 37 * scale)
    local center = math.round(37 * scale * 18 / 64)
    self.Reticle.Position = Artwork.Layout(0.5, -center, 0.5, -center)
    self.Action.Visible = index ~= nil
    if index then
        self.Action.Position = Artwork.Layout(0.5, -17 * scale, 0.5, -16 * scale)
        self.Action.Size = Artwork.Layout(0, 34 * scale, 0, 32 * scale)
        Artwork.Place(self.Icon, -34 * index * scale, 0, 512 * scale, 32 * scale)
        self.Icon.ColorTint = if crime then Theme.Crime else Theme.Normal
    end

    local size = math.round(32 * scale)
    self.Prompt.Text = prompt
    self.Detail.Text = detail
    for i, label in {self.Prompt, self.Detail} do
        label.TextSize = size
        label.Size = Artwork.Layout(1, -36 * scale, 0, 36 * scale)
        label.Position = Artwork.Layout(0, 0, 1, (36 * (i - 1) - 106) * scale)
    end

    self.Lock.Visible = detail ~= ''
    if self.Lock.Visible then
        local width = Services.FontService:MeasureText(detail, {Font = 'Oblivion.Shadowed', TextSize = size}).X
        self.Lock.Position = Artwork.Layout(1, -width - 76 * scale, 1, -68 * scale)
        self.Lock.Size = Artwork.Layout(0, 32 * scale, 0, 32 * scale)
        Artwork.Place(self.LockIcon, -192 * scale, 0, 512 * scale, 32 * scale)
    end
end

-- Fade the gameplay layer only. Dialogue, subtitles and menus are siblings.
function HUD:UpdateControlFade(disabled, dt)
    if disabled and not self.NormalOpacity then
        self.NormalOpacity = self.Root.Opacity
        self.Fade = 1
    end
    if not self.NormalOpacity then
        return
    end

    local delta = dt / controlFadeSeconds
    local fade = math.clamp(self.Fade + (if disabled then -delta else delta), 0, 1)
    if fade ~= self.Fade then
        self.Fade = fade
        self.Root.Opacity = fade * self.NormalOpacity
    end
    if fade == 1 and not disabled then
        self.NormalOpacity = nil
    end
end

function HUD:Update(dt)
    for index = #pending, 1, -1 do
        local cue = pending[index]
        cue.Delay -= dt
        if cue.Delay <= 0 then
            Theme.PlaySound(cue.Path)
            table.remove(pending, index)
        end
    end

    local actor = Services.PlayerService.LocalPlayer.Actor
    self:UpdateControlFade(actor.ControlsDisabled == true, dt)
    self.Root.Visible = self.Root.Opacity > 0 and not Services.UIService:IsInputCaptured()

    if not self.Root.Visible then
        return
    end

    local width, height = UI.GetViewportSize()
    local scale = math.min(width / 1280, height / 960)
    local yaw = Services.CameraService:GetSceneYaw() or actor.Rotation:ToEulerAngles().Z

    self.Status:Update(actor, yaw, scale)
    self.FeedbackTime = math.max(0, self.FeedbackTime - dt)
    local hit = self:Focus()
    self:ShowTarget(hit and hit.Object, scale)
end

function HUD:Mount()
    self.Root.Parent = UI.Root
    self.Inventory = InventoryMenu.new()
    self.Interaction = Interaction.new()
    self.Interaction:Mount()
    Services.PlayerControlService.InputStep:Connect(function(state) self:Activate(state) end)
    Activation.Activated:Connect(PlayActivation)
    Activation.Resolved:Connect(function(result)
        if result.Result == 'Rejected' and result.Reason ~= 'Locked' then
            self.FeedbackTime = 2
            self.Feedback = rejection[result.Reason] or 'You cannot use that now.'
        else
            self.FeedbackTime = 0
        end
    end)
    Services.RunService.PreRender:Connect(function(dt) self:Update(dt) end)
    Services.RunService.Stopping:Connect(function() self.Root:Destroy() end)
end

return table.freeze(HUD)
