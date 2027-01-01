local Services = Numidium.Services
local Actions = Services.InputActionService
local Camera = Services.CameraService
local Controls = Services.PlayerControlService
local Settings = Services.SettingsService.Input

local PlayerControls = {}
PlayerControls.__index = PlayerControls

function PlayerControls.new()
    return setmetatable({}, PlayerControls)
end

local function Axis(positive, negative, analog)
    local plus = if Actions:IsPressed(positive) then 1 else 0
    local minus = if Actions:IsPressed(negative) then 1 else 0

    return math.clamp(plus - minus + analog, -1, 1)
end

function PlayerControls:OnInputStep(state)
    if self.Session ~= state.Session then
        self.Session = state.Session
        self.AlwaysRun = false
    end

    if not state.Enabled or Services.UIService:IsInputCaptured() then
        return
    end

    local ready = (state.Stance == 'Weapon') ~= Actions:WasPressed('Oblivion.Ready')
    Controls:RequestActions({
        Use = false,
        Stance = if ready then 'Weapon' else 'Nothing',
        Blocking = ready and Actions:IsPressed('Oblivion.Block'),
    })

    if Actions:WasPressed('AlwaysRun') then
        self.AlwaysRun = not self.AlwaysRun
    end

    local forward = -Actions:GetValue('MoveForwardBackward')
    local right = Actions:GetValue('MoveLeftRight')
    local running = self.AlwaysRun or forward * forward + right * right > 0.25

    Controls:RequestMovement({
        ThirdPerson = state.ThirdPerson ~= Actions:WasPressed('Oblivion.View'),
        Forward = Axis('MoveForward', 'MoveBackward', forward),
        Right = Axis('MoveRight', 'MoveLeft', right),
        Run = running ~= Actions:IsPressed('Run'),
        Sneak = Actions:IsPressed('Sneak'),
        Jump = state.Grounded and Actions:WasPressed('Jump'),
    })
end

local function Look(input)
    if Services.UIService:IsInputCaptured() then
        Camera:Rotate(0, 0)
        return
    end

    local scale = Settings.CameraSensitivity / 256
    local horizontal = if Settings.InvertXAxis then -scale else scale
    local vertical = if Settings.InvertYAxis then -scale else scale

    Camera:Rotate(input.X * horizontal + input.GyroYaw,
        input.Y * vertical * Settings.CameraYMultiplier + input.GyroPitch)
end

function PlayerControls:Mount()
    Actions:RegisterAction('Oblivion.Ready', 'Key:F', 'Button:west')
    Actions:RegisterAction('Oblivion.View', 'Mouse:2', 'Button:rightstick')
    Actions:RegisterAction('Oblivion.Attack', 'Mouse:1', 'Axis:righttrigger')
    Actions:RegisterAction('Oblivion.Block', 'Mouse:3', 'Axis:lefttrigger')
    Camera.LookInput:Connect(Look)
    Controls.InputStep:Connect(function(state) self:OnInputStep(state) end)
end

return table.freeze(PlayerControls)
