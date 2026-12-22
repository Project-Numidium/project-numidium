local Vector2 = Numidium.Vector2
local Vector3 = Numidium.Vector3
local Ray = Numidium.Ray
local InputActionService = Numidium.Services.InputActionService
local PhysicsService = Numidium.Services.PhysicsService
local Mode = Numidium.Enum.CameraMode
local CameraService = Numidium.Services.CameraService
local view = CameraService.CurrentCamera
local minDistance = 30
local holdThreshold = 0.25

local SettingsService = Numidium.Services.SettingsService

local Camera = {}
Camera.__index = Camera

function Camera.new()
    local self = setmetatable({}, Camera)
    self.Settings = SettingsService.Input

    return self
end

function Camera:OnLookInput(input)
    if self.DeathView then
        return
    end

    local scale = self.Settings.CameraSensitivity / 256
    local horizontal = if self.Settings.InvertXAxis then -scale else scale
    local vertical = if self.Settings.InvertYAxis then -scale else scale
    local yaw = input.X * horizontal + input.GyroYaw
    local pitch = input.Y * vertical * self.Settings.CameraYMultiplier + input.GyroPitch

    -- InputStep reads the character's facing before this frame's look input is applied.
    if self.OrbitReturn then
        self.OrbitReturn.LookYaw = yaw
        self.OrbitReturn.LookPitch = pitch
    end

    CameraService:Rotate(yaw, pitch)
end

local function NormalizeAngle(angle)
    return math.atan2(math.sin(angle), math.cos(angle))
end

function Camera:Reset(state)
    self.Session = state.Session
    self.DeathView = false
    self.IdleTime = 0
    self.HoldTime = 0
    self.Speed = 0
    self.Travel = 0
    self.BobWeight = 0
    self.Standing = false
    self.OrbitReturn = nil
    self.CharacterTurn = nil
    self.ForcedFirstPerson = false
    self.FreeMovement = false
    self.FaceView = false
    self.Shoulder = nil
    self.ThirdPerson = false

    view.FieldOfView = view.BaseFieldOfView
    view.PrimaryMode = if view.Mode == Mode.FirstPerson then Mode.FirstPerson else Mode.ThirdPerson
end

function Camera:UpdatePOV(state)
    local dt = state.DeltaTime

    if not view.ModeEnabled then
        self.HoldTime = 0
        return
    end

    local canToggle = state.Enabled and state.ViewEnabled

    if canToggle and InputActionService:IsPressed('TogglePOV') then
        self.HoldTime += dt
        self.IdleTime = 0

        if view.PrimaryMode == Mode.ThirdPerson or self.HoldTime >= holdThreshold then
            self.Standing = false
            view.Mode = Mode.Preview
        end

        return
    elseif self.HoldTime > 0 then
        if self.HoldTime < holdThreshold and canToggle then
            view.PrimaryMode = if view.PrimaryMode == Mode.FirstPerson then Mode.ThirdPerson else Mode.FirstPerson
            self.ForcedFirstPerson = false
        end

        view.Mode = view.PrimaryMode

        if view.Mode == Mode.Preview and view.QueuedMode == Mode.FirstPerson then
            view.Mode = Mode.ThirdPerson
            view.Mode = Mode.FirstPerson
        end

        self.HoldTime = 0
    end

    self.IdleTime = if state.Enabled and state.Idle and state.CurrentSpeed == 0 then self.IdleTime + dt else 0

    if state.VanityEnabled and self.IdleTime > state.VanityDelay and view.Mode ~= Mode.Vanity then
        view.Mode = Mode.Vanity
    end

    if view.Mode == Mode.Vanity then
        if self.IdleTime == 0 or not state.VanityEnabled then
            view.Mode = view.PrimaryMode
        else
            view.Yaw += math.rad(3) * dt
        end
    end
end

function Camera:UpdatePreview(state)
    local options = state.CameraSettings
    local free = options.Move360 and not state.InStance
    local standing = options.PreviewIfStandStill and view.PreviewEnabled and not state.InStance
        and state.CurrentSpeed == 0 and not free

    if view.Mode == Mode.ThirdPerson and (free or standing) then
        self.Standing = standing
        view.Mode = Mode.Preview
    elseif (self.FreeMovement or self.Standing) and not free and not standing and view.Mode == Mode.Preview then
        self.Standing = false
        view.Mode = view.PrimaryMode
    end

    self.FreeMovement = free
end

function Camera:UpdateOrbitReturn(state, previousMode)
    if view.Mode ~= Mode.ThirdPerson then
        self.OrbitReturn = nil
        return
    end

    if previousMode == Mode.Preview or previousMode == Mode.Vanity then
        self.OrbitReturn = {
            Yaw = NormalizeAngle(view.Yaw - state.Yaw),
            Pitch = view.Pitch - state.Pitch,
            LookYaw = 0,
            LookPitch = 0,
        }

        -- Clear the renderer's saved orbit angle before driving the return ourselves.
        view:InstantTransition()
    end

    local orbit = self.OrbitReturn

    if not orbit then
        return
    end

    local distance = math.sqrt(orbit.Yaw ^ 2 + orbit.Pitch ^ 2)
    local step = (distance + 1) * 3 * state.DeltaTime
    local remaining = if step >= distance then 0 else 1 - step / distance
    local yaw = state.Yaw + orbit.LookYaw
    local pitch = state.Pitch + orbit.LookPitch

    if state.CameraSettings.DeferredPreviewRotation and state.Enabled then
        self.CharacterTurn = {
            Yaw = NormalizeAngle(yaw + orbit.Yaw * (1 - remaining)),
            Pitch = math.clamp(pitch + orbit.Pitch * (1 - remaining), -1.56, 1.56),
            RemainingYaw = orbit.Yaw * remaining,
        }

        view.Yaw = yaw + orbit.Yaw
        view.Pitch = pitch + orbit.Pitch
    else
        view.Yaw = yaw + orbit.Yaw * remaining
        view.Pitch = pitch + orbit.Pitch * remaining
    end

    orbit.Yaw *= remaining
    orbit.Pitch *= remaining
    orbit.LookYaw = 0
    orbit.LookPitch = 0

    if remaining == 0 then
        self.OrbitReturn = nil
    end
end

function Camera:Zoom(state)
    local delta = state.ZoomDelta

    if delta == 0 or not state.ViewEnabled or not state.Enabled or not view.ZoomEnabled then
        return
    end

    if view.Mode == Mode.FirstPerson then
        if delta < 0 and view.ModeEnabled then
            view.PrimaryMode = Mode.ThirdPerson
            view.Mode = if self.FreeMovement then Mode.Preview else Mode.ThirdPerson
            view.BaseDistance = minDistance
        end

        return
    end

    local canSwitch = view.Mode ~= Mode.Preview or self.Standing or (self.FreeMovement and self.HoldTime == 0)
    local obstruction = view.TargetDistance - view.Distance

    if delta > 0 and view.BaseDistance == minDistance and canSwitch and view.ModeEnabled then
        self.FaceView = self.FreeMovement
        view.PrimaryMode = Mode.FirstPerson
        view.Mode = Mode.FirstPerson
    elseif delta > 0 or obstruction < -delta then
        view.BaseDistance = math.clamp(view.BaseDistance - delta - obstruction, minDistance,
            math.max(minDistance, state.CameraSettings.MaxDistance))
    end
end

local function Clearance(right, forward, pitch, yaw)
    local origin = view.TrackedPosition
    local horizontal = forward * math.cos(pitch)
    local direction = Vector3.new(
        right * math.cos(yaw) + horizontal * math.sin(yaw),
        -right * math.sin(yaw) + horizontal * math.cos(yaw),
        -forward * math.sin(pitch)
    )

    if direction.Magnitude == 0 then
        return math.huge
    end

    local hit = PhysicsService:Raycast(Ray.new(origin, direction))
    return if hit then hit.Distance else math.huge
end

function Camera:UpdateObstruction(state)
    if view.Mode ~= Mode.FirstPerson then
        self.ForcedFirstPerson = false
    end

    local enabled = state.CameraSettings.PovAutoSwitch and state.ViewEnabled and view.ModeEnabled

    if not enabled then
        if self.ForcedFirstPerson then
            self.ForcedFirstPerson = false
            view.Mode = Mode.ThirdPerson
        end

        return
    end

    local close = view.Mode == Mode.ThirdPerson and view.Distance < 40
        and math.abs(NormalizeAngle(view.Yaw - state.Yaw)) < math.rad(10)

    if close or self.ForcedFirstPerson then
        local distance = math.min(Clearance(-30, -65, view.Pitch, view.Yaw), Clearance(30, -65, view.Pitch, view.Yaw))

        if close and distance <= 40 then
            view:SetMode(Mode.FirstPerson, true)
            self.ForcedFirstPerson = true
        elseif self.ForcedFirstPerson and distance > 65 then
            view.Mode = Mode.ThirdPerson
            self.ForcedFirstPerson = false
        end
    end
end

function Camera:ChooseShoulder(state)
    local options = state.CameraSettings
    local preferred = math.sign(options.ShoulderOffsetX)

    if state.Swimming or (state.InStance and view.Mode == Mode.ThirdPerson) then
        return 0
    end

    if not options.AutoSwitchShoulder then
        return preferred
    end

    local right = math.min(Clearance(301, 0, 0, view.Yaw), Clearance(0, 301, 0, view.Yaw + math.rad(30)))
    local left = math.min(Clearance(-301, 0, 0, view.Yaw), Clearance(0, 301, 0, view.Yaw - math.rad(30)))

    if left < 120 and right > 300 then
        return 1
    elseif right < 120 and left > 300 then
        return -1
    elseif self.Shoulder and self.Shoulder ~= 0 and math.min(left, right) <= 300 then
        return self.Shoulder
    end

    return preferred
end

function Camera:UpdateDistance(state)
    if view.Mode == Mode.FirstPerson then
        self.ThirdPerson = false
        return
    end

    local options = state.CameraSettings
    local distance = view.BaseDistance

    if options.ViewOverShoulder then
        distance += math.max(view.Pitch, 0) * 50 + self.Speed ^ 2 / (self.Speed ^ 2 + 300 ^ 2) * options.ZoomOutWhenMoveCoef
    end

    if view.OffsetEnabled then
        local shoulder = if options.ViewOverShoulder then self:ChooseShoulder(state) else nil
        local x = if shoulder then shoulder * math.abs(options.ShoulderOffsetX) else 0
        local y = if shoulder == 0 then 15 elseif shoulder then options.ShoulderOffsetY else 0

        if not self.ThirdPerson or view.FocalOffset.X ~= x or view.FocalOffset.Y ~= y then
            local combat = shoulder == 0 or self.Shoulder == 0

            view.TransitionSpeed = if view.Mode == Mode.Vanity then 0.2 elseif combat then 5 else 1
            view.FocalOffset = Vector2.new(x, y)
            self.Shoulder = shoulder
        end
    end

    view.TargetDistance = math.max(0, distance)

    if options.SlowViewChange or (options.ViewOverShoulder and self.ThirdPerson) then
        distance = math.min(distance, view.Distance + state.DeltaTime * (100 + view.BaseDistance))
    end

    view.PreferredDistance = math.max(0, distance)

    if not self.ThirdPerson then
        view:InstantTransition()
        self.ThirdPerson = true
    end
end

function Camera:UpdateBobbing(state)
    local options = state.CameraSettings
    local speed = state.CurrentSpeed / (1 + state.CurrentSpeed / 500)
    local limit = 300 * state.DeltaTime

    self.Speed += math.clamp(speed - self.Speed, -limit, limit)
    self.Travel += speed * state.DeltaTime

    if not options.HeadBobbingEnabled or not view.BobbingEnabled or view.Mode ~= Mode.FirstPerson then
        self.BobWeight = 0
        view.FirstPersonHeight = 0
        view.ExtraRoll = 0
        return
    end

    local change = if state.Grounded then 5 else -5
    self.BobWeight = math.clamp(self.BobWeight + state.DeltaTime * change, 0, 1)

    local phase = self.Travel / math.max(2, options.Step * 2) % 1
    local step = math.abs(phase * 4 - 2) - 1
    local arc = (1 - math.cos(step * math.pi / 6)) / (1 - math.cos(math.pi / 6))
    local weight = math.min(self.Speed / 300, 1) * self.BobWeight

    view.FirstPersonHeight = (0.5 - arc) * weight * options.Height
    view.ExtraRoll = math.sign(step) * arc * weight * math.rad(options.Roll)
end

function Camera:LockFirstPerson()
    self.HoldTime = 0
    self.IdleTime = 0
    self.Standing = false
    self.FreeMovement = false
    self.ForcedFirstPerson = false
    self.FaceView = false
    self.OrbitReturn = nil

    if view.PrimaryMode ~= Mode.FirstPerson then
        view.PrimaryMode = Mode.FirstPerson
    end

    if view.Mode ~= Mode.FirstPerson or view.QueuedMode then
        view:SetMode(Mode.FirstPerson, true)
    end
end

function Camera:ShowDeath(state)
    self.DeathView = true
    self.HoldTime = 0
    self.IdleTime = 0
    self.OrbitReturn = nil
    self.FreeMovement = false
    self.Standing = false
    self.FaceView = false

    if view.Mode ~= Mode.ThirdPerson or view.QueuedMode then
        view:SetMode(Mode.ThirdPerson, true)
    end

    self:UpdateBobbing(state)
    self:UpdateDistance(state)
    view:ShowCrosshair(false)
end

function Camera:OnInputStep(state)
    self.CharacterTurn = nil

    if state.Session ~= self.Session then
        self:Reset(state)
    end

    if state.Dead then
        self:ShowDeath(state)
        return
    elseif self.DeathView then
        self.DeathView = false
        view:SetMode(view.PrimaryMode, true)
    end

    if view.Mode == Mode.Static then
        return
    end

    if not state.InventoryEnabled then
        self:LockFirstPerson()
    end

    if not state.CameraEnabled then
        return
    end

    local options = state.CameraSettings
    view:SetCollision(options.IgnoreNC, options.DeferredPreviewRotation)

    if state.InventoryEnabled then
        local previousMode = view.Mode

        -- An obstruction changes the displayed view temporarily, not the player's saved preference.
        if not self.ForcedFirstPerson and not view.QueuedMode
            and (previousMode == Mode.FirstPerson or previousMode == Mode.ThirdPerson) then
            view.PrimaryMode = previousMode
        end

        self:UpdatePOV(state)
        self:UpdatePreview(state)
        self:Zoom(state)
        self:UpdateOrbitReturn(state, previousMode)
        self:UpdateObstruction(state)
    end

    self:UpdateBobbing(state)
    self:UpdateDistance(state)

    local crosshair = view.Mode == Mode.FirstPerson
        or (options.ViewOverShoulder and (view.Mode == Mode.ThirdPerson or self.Standing))

    if self.FreeMovement and view.Mode == Mode.Preview and self.HoldTime == 0 then
        crosshair = view.FocalOffset.Magnitude > 5
    end

    view:ShowCrosshair(crosshair)
end

local function RotateMovement(movement, yaw)
    local forward = movement.Forward * math.cos(yaw) - movement.Right * math.sin(yaw)
    local right = movement.Right * math.cos(yaw) + movement.Forward * math.sin(yaw)
    local scale = math.max(1, math.abs(forward), math.abs(right))

    movement.Right = right / scale
    movement.Forward = forward / scale
end

function Camera:OrientMovement(state, movement)
    if self.CharacterTurn then
        movement.Yaw = self.CharacterTurn.Yaw
        movement.Pitch = self.CharacterTurn.Pitch
        RotateMovement(movement, self.CharacterTurn.RemainingYaw)
        return
    end

    if self.FaceView then
        self.FaceView = false
        movement.Yaw = NormalizeAngle(view.Yaw)
        movement.Pitch = view.Pitch
        return
    end

    if not self.FreeMovement or view.Mode ~= Mode.Preview or self.HoldTime > 0 then
        return
    end

    local yawDelta = view.Yaw - state.Yaw
    RotateMovement(movement, yawDelta)

    local delta = math.atan2(movement.Right, movement.Forward)
    local limit = math.max(delta, 1) * math.max(0, state.CameraSettings.Move360TurnSpeed) * state.DeltaTime

    movement.Pitch = view.Pitch * math.cos(yawDelta)
    movement.Yaw = state.Yaw

    if movement.Forward ^ 2 + movement.Right ^ 2 > 0.05 ^ 2 then
        movement.Yaw = NormalizeAngle(state.Yaw + math.clamp(delta, -limit, limit))
    end
end

return Camera
