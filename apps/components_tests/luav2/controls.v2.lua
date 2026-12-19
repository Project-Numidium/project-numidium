local services = require('devices').Services
local actions = services.InputActionService
local controls = require('player_controls').new()
local camera = require('camera').new()

local state = {
    Session = 1,
    Enabled = true,
    FightingEnabled = true,
    Grounded = true,
    Swimming = false,
    Sneaking = false,
    AlwaysRun = false,
    ToggleSneak = false,
    SmoothControllerMovement = true,
    WalkSpeed = 100,
    RunSpeed = 200,
}

local function Step()
    services.PlayerControlService.Request = nil
    controls:OnInputStep(state)
    table.clear(actions.Pressed)

    return assert(services.PlayerControlService.Request)
end

actions.Pressed.AutoMove = true
actions.Pressed.Jump = true
local first = Step()
assert(first.Forward == 1 and first.Jump)
local held = Step()
assert(held.Forward == 1 and not held.Jump)

actions.Held.MoveBackward = true
assert(Step().Forward == -1)
actions.Held.MoveBackward = false
assert(Step().Forward == 0)

actions.Pressed.AutoMove = true
assert(Step().Forward == 1)
state.Session += 1
assert(Step().Forward == 0)

actions.Held.MoveForward = true
state.AlwaysRun = true
assert(Step().Run)
actions.Held.Run = true
assert(not Step().Run)

state.Enabled = false
actions.Pressed.Jump = true
local stopped = Step()
assert(stopped.Forward == 0 and not stopped.Jump and not stopped.Run)

state.Enabled = true
state.ToggleSneak = true
actions.Pressed.Sneak = true
assert(Step().Sneak)
state.Sneaking = true
assert(Step().Sneak)
actions.Pressed.Sneak = true
assert(not Step().Sneak)

table.clear(actions.Held)
state.Sneaking = false
actions.Axes.MoveForwardBackward = -0.25
local walk = Step()
assert(walk.Forward == 0.5 and not walk.Run)
actions.Axes.MoveForwardBackward = -0.5
local run = Step()
assert(run.Forward == 0.5 and run.Run)
actions.Axes.MoveLeftRight = 1
local diagonal = Step()
assert(math.abs(diagonal.Forward ^ 2 + diagonal.Right ^ 2 - 1) < 0.00001)
state.Swimming = true
assert(Step().Forward == 0.5 and Step().Right == 1)

local input = { X = 128, Y = 64, GyroYaw = 0.125, GyroPitch = -0.125 }
camera:OnLookInput(input)
assert(services.CameraService.Yaw == 1.125 and services.CameraService.Pitch == 0.125)
services.SettingsService.Input.InvertXAxis = true
services.SettingsService.Input.InvertYAxis = true
camera:OnLookInput(input)
assert(services.CameraService.Yaw == -0.875 and services.CameraService.Pitch == -0.375)

local Mode = require('devices').Enum.CameraMode
local view = services.CameraService.CurrentCamera
state.CameraEnabled = true
state.Private = true
state.UiEnabled = true
state.Window = 'None'
state.Stance = 'Nothing'
state.DeltaTime = 0.1
state.ViewEnabled = true
state.VanityEnabled = true
state.VanityDelay = 10
state.Yaw = 0
state.Pitch = 0
state.CurrentSpeed = 0
state.Swimming = false
state.ZoomDelta = 0
state.CameraSettings = {
    MaxDistance = 800, Move360TurnSpeed = 5, Height = 3, Roll = 0.2, Step = 90,
    ShoulderOffsetX = 30, ShoulderOffsetY = -10, ZoomOutWhenMoveCoef = 20,
}

-- Ready Weapon requires both inventory access and permission to fight.
local function ToggleWeapon()
    actions.Pressed.ToggleWeapon = true
    Step()
    return services.PlayerControlService.Actions.Stance
end

state.InventoryEnabled = false
assert(ToggleWeapon() == nil)
state.Stance = 'Weapon'
actions.Held.Use = true
assert(ToggleWeapon() == 'Nothing')
assert(not services.PlayerControlService.Actions.Use)
actions.Held.Use = false
state.Stance = 'Nothing'
state.InventoryEnabled = true
state.FightingEnabled = false
assert(ToggleWeapon() == nil)
state.FightingEnabled = true
assert(ToggleWeapon() == 'Weapon')
state.Stance = 'Weapon'
assert(ToggleWeapon() == 'Nothing')
state.FightingEnabled = false
Step()
assert(services.PlayerControlService.Actions.Stance == 'Nothing')
state.FightingEnabled = true
state.Stance = 'Nothing'

-- Character creation locks every route into third person, even when movement is enabled.
state.InventoryEnabled = false
view.Mode = Mode.ThirdPerson
view.QueuedMode = Mode.Preview
camera:OnInputStep(state)
assert(view.Mode == Mode.FirstPerson and view.PrimaryMode == Mode.FirstPerson and not view.QueuedMode)

state.ZoomDelta = -10
camera:OnInputStep(state)
assert(view.Mode == Mode.FirstPerson and view.BaseDistance == 192)
state.ZoomDelta = 0

for _, frames in {1, 5} do
    actions.Held.TogglePOV = true

    for _ = 1, frames do
        camera:OnInputStep(state)
        assert(view.Mode == Mode.FirstPerson)
    end

    actions.Held.TogglePOV = false
    camera:OnInputStep(state)
    assert(view.Mode == Mode.FirstPerson)
end

state.Idle = true
for _ = 1, 110 do
    camera:OnInputStep(state)
end
assert(view.Mode == Mode.FirstPerson and view.Crosshair)

state.InventoryEnabled = true
camera:OnInputStep(state)
assert(view.Mode == Mode.FirstPerson)
state.Idle = false

actions.Held.TogglePOV = true
camera:OnInputStep(state)
actions.Held.TogglePOV = false
camera:OnInputStep(state)
assert(view.Mode == Mode.ThirdPerson and view.Instant and not view.Crosshair)

actions.Held.TogglePOV = true
for _ = 1, 3 do
    camera:OnInputStep(state)
end
assert(view.Mode == Mode.Preview)
actions.Held.TogglePOV = false
camera:OnInputStep(state)
assert(view.Mode == Mode.ThirdPerson)

state.CameraSettings.ViewOverShoulder = true
state.VanityDelay = 0.2

local function CheckReturn(expectedX)
    local yaw, pitch = view.Yaw, view.Pitch

    camera:OnInputStep(state)
    assert(view.Mode == Mode.ThirdPerson and view.FocalOffset.X == expectedX)
    assert(view.Yaw > 0 and view.Yaw < yaw)
    assert(math.abs(view.Pitch) <= math.abs(pitch))

    state.Idle = false
    for _ = 1, 10 do
        camera:OnInputStep(state)
    end

    assert(view.Yaw == state.Yaw and view.Pitch == state.Pitch)
end

for _, inStance in {false, true} do
    state.InStance = inStance
    local expectedX = if inStance then 0 else state.CameraSettings.ShoulderOffsetX

    -- Holding the binding still counts as preview when the pointer stops moving.
    actions.Held.TogglePOV = true
    state.Idle = true
    for _ = 1, 5 do
        camera:OnInputStep(state)
        assert(view.Mode == Mode.Preview)
    end

    view.Yaw, view.Pitch = 2, -0.75
    actions.Held.TogglePOV = false
    CheckReturn(expectedX)

    state.Idle = true
    for _ = 1, 150 do
        camera:OnInputStep(state)
    end

    assert(view.Mode == Mode.Vanity and view.Yaw > 0)
    state.Idle = false
    CheckReturn(expectedX)
end

-- When deferred rotation is enabled, turn the character along the shortest arc instead.
state.CameraSettings.DeferredPreviewRotation = true
state.Yaw = 3
actions.Held.TogglePOV = true
for _ = 1, 3 do
    camera:OnInputStep(state)
end

view.Yaw, view.Pitch = -2, 0.4
actions.Held.TogglePOV = false
for _ = 1, 10 do
    camera:OnInputStep(state)
    local movement = { Forward = 1, Right = 1 }
    camera:OrientMovement(state, movement)

    if movement.Yaw then
        assert(math.abs(movement.Right) <= 1 and math.abs(movement.Forward) <= 1)
        state.Yaw, state.Pitch = movement.Yaw, movement.Pitch
    end
end

assert(math.abs(state.Yaw + 2) < 0.0001 and math.abs(state.Pitch - 0.4) < 0.0001)
state.CameraSettings.DeferredPreviewRotation = false
state.Yaw, state.Pitch = 0, 0
view.Yaw, view.Pitch = 0, 0

actions.Held.TogglePOV = true
camera:OnInputStep(state)
state.Enabled = false
actions.Held.TogglePOV = false
camera:OnInputStep(state)
assert(view.Mode == Mode.ThirdPerson)

state.Enabled = true
state.InStance = false
state.CameraSettings.ViewOverShoulder = false
view.Yaw = 0

state.CameraSettings.PovAutoSwitch = true
services.PhysicsService.Hit = { Fraction = 0.25 }
view.Distance = 20
camera:OnInputStep(state)
assert(view.Mode == Mode.FirstPerson)
services.PhysicsService.Hit = nil
camera:OnInputStep(state)
assert(view.Mode == Mode.ThirdPerson)

state.CameraSettings.PovAutoSwitch = false
state.CameraSettings.Move360 = true
view.Yaw = math.pi / 2
camera:OnInputStep(state)
local move = { Forward = 1, Right = 0 }
camera:OrientMovement(state, move)
assert(move.Right > 0.99 and math.abs(move.Forward) < 0.001 and move.Yaw > 0)

state.CameraSettings.Move360 = false
view.Mode = Mode.Static
state.ZoomDelta = 10
camera:OnInputStep(state)
assert(view.Mode == Mode.Static and view.BaseDistance == 192)

state.Stance = 'Spell'
actions.Held.Use = true
Step()
assert(services.PlayerControlService.Actions.Use)
Step()
assert(not services.PlayerControlService.Actions.Use)
state.Stance = 'Weapon'
Step()
assert(services.PlayerControlService.Actions.Use)
actions.Pressed.Inventory = true
Step()
assert(services.PlayerControlService.Actions.Window == 'Inventory')
state.Window = 'Container'
actions.Pressed.Inventory = true
Step()
assert(services.PlayerControlService.Actions.Window == 'Close')
state.Window = 'None'
actions.Pressed.Journal = true
Step()
assert(not services.PlayerControlService.Actions.Window)
state.JournalEnabled = true
actions.Pressed.Journal = true
Step()
assert(services.PlayerControlService.Actions.Window == 'Journal')
