local actions = { Axes = {}, Held = {}, Pressed = {} }
local controls = {}
local view = {
    BaseDistance = 192, TargetDistance = 192, Distance = 192, Mode = 1, Pitch = 0, Yaw = 0,
    ModeEnabled = true, ZoomEnabled = true, PreviewEnabled = true, OffsetEnabled = true, BobbingEnabled = true,
    FocalOffset = Numidium.Vector2.Zero, TrackedPosition = Numidium.Vector3.new(0, 0, 100),
}
local camera = { CurrentCamera = view }
local physics = {}

function physics:Raycast(ray)
    assert(typeof(ray) == "Ray")

    if self.Hit then
        return { Distance = ray.Length * self.Hit.Fraction }
    end
end

function view:SetMode(mode)
    self.Mode = mode
    self.QueuedMode = nil
end

function view:InstantTransition()
    self.Instant = true
end

function view:SetCollision(includeVisual, deferred)
    self.Visual = includeVisual
end

function view:ShowCrosshair(visible)
    self.Crosshair = visible
end

function controls:RequestActions(request)
    self.Actions = request
end

function actions:GetValue(action)
    return self.Axes[action] or 0
end

function actions:IsPressed(action)
    return self.Held[action] == true
end

function actions:WasPressed(action)
    return self.Pressed[action] == true
end

function controls:RequestMovement(request)
    self.Request = request
end

function camera:Rotate(yaw, pitch)
    self.Yaw = yaw
    self.Pitch = pitch
end

return {
    Vector2 = Numidium.Vector2,
    Vector3 = Numidium.Vector3,
    Ray = Numidium.Ray,
    Morrowind = { Enum = { WeaponType = { Arrow = 12, Bolt = 13 } }, Records = {} },
    Enum = { CameraMode = { Static = 0, FirstPerson = 1, ThirdPerson = 2, Vanity = 3, Preview = 4 } },
    MorrowindServices = {},
    Services = {
        RunService = {},
        AnimationService = { BlendMask = { All = 15, LowerBody = 1 } },
        InputActionService = actions,
        PlayerControlService = controls,
        SettingsService = { Input = { CameraSensitivity = 2, CameraYMultiplier = 0.5 } },
        CameraService = camera,
        PhysicsService = physics,
    },
}
