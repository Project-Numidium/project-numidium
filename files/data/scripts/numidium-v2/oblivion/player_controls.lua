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
        self.Ready = false
        self.ThirdPerson = state.ThirdPerson
    end

    if not state.Enabled or Services.UIService:IsInputCaptured() then
        self.ToggleView = false
        self.BlockHeld = false
        return
    end

    if self.ToggleView or Actions:WasPressed('TogglePOV') then
        self.ThirdPerson = not self.ThirdPerson
        self.ToggleView = false
    end

    if Actions:WasPressed('ToggleWeapon') then
        self.Ready = not self.Ready
    end

    if Actions:WasPressed('AlwaysRun') then
        self.AlwaysRun = not self.AlwaysRun
    end

    local forward = -Actions:GetValue('MoveForwardBackward')
    local right = Actions:GetValue('MoveLeftRight')
    local running = self.AlwaysRun or forward * forward + right * right > 0.25

    Controls:RequestMovement({
        ThirdPerson = self.ThirdPerson,
        Stance = if self.Ready then 'Weapon' else 'Nothing',
        Blocking = self.Ready and self.BlockHeld == true,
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
    local input = Services.UserInputService
    input.PointerDown:Connect(function(event)
        if Services.UIService:IsInputCaptured() then
            return
        end

        if event.ButtonName == 'Middle' then
            self.ToggleView = true
        elseif event.ButtonName == 'Right' then
            self.BlockHeld = true
        end
    end)
    input.PointerUp:Connect(function(event)
        if event.ButtonName == 'Right' then
            self.BlockHeld = false
        end
    end)
    local function ReleasePointer()
        self.BlockHeld = false
        self.ToggleView = false
    end

    input.FocusLost:Connect(ReleasePointer)
    Services.RunService.WorldLeft:Connect(ReleasePointer)
    -- A paused world skips InputStep and the modal receives the button release.
    Services.RunService.PreRender:Connect(function()
        if (self.BlockHeld or self.ToggleView) and Services.UIService:IsInputCaptured() then
            ReleasePointer()
        end
    end)
    Camera.LookInput:Connect(Look)
    Controls.InputStep:Connect(function(state) self:OnInputStep(state) end)
end

return table.freeze(PlayerControls)
