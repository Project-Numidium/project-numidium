local InputActionService = Numidium.Services.InputActionService
local PlayerControlService = Numidium.Services.PlayerControlService

local SaveService = Numidium.Services.SaveService
local Network = Numidium.Services.NetworkService
local PlayerControls = {}
PlayerControls.__index = PlayerControls

function PlayerControls.new()
    local self = setmetatable({}, PlayerControls)
    self.AutoMove = false

    return self
end

function PlayerControls.GetDirection(action, axis, smooth)
    if axis > 0 then
        return if smooth then axis else 1
    end

    return if InputActionService:IsPressed(action) then 1 else 0
end

function PlayerControls.GetStickMovement(state)
    local forward = -InputActionService:GetValue('MoveForwardBackward')
    local right = InputActionService:GetValue('MoveLeftRight')
    local magnitude = math.sqrt(forward * forward + right * right)

    if not state.SmoothControllerMovement or magnitude == 0 then
        local run = InputActionService:IsPressed('Run') or magnitude > 0.5
        return forward, right, run ~= state.AlwaysRun
    end

    if state.Sneaking or not state.Grounded or state.Swimming then
        return forward, right, true
    end

    -- The lower half of stick travel selects walking speed. Start running at the same speed.
    if magnitude < 0.5 then
        return forward * 2, right * 2, false
    end

    local walkRatio = if state.RunSpeed > 0 then state.WalkSpeed / state.RunSpeed else 1
    local speed = walkRatio + (magnitude - 0.5) * 2 * (1 - walkRatio)
    local scale = math.min(speed, 1) / magnitude

    return forward * scale, right * scale, true
end

function PlayerControls.GetWindowRequest(state)
    if not state.UiEnabled then
        return nil
    end

    if InputActionService:WasPressed('Inventory') then
        if state.Window == 'None' then
            return 'Inventory'
        elseif state.Window == 'Inventory' or state.Window == 'Container' then
            return 'Close'
        end
    elseif InputActionService:WasPressed('Journal') then
        if state.Window == 'Journal' then
            return 'Close'
        elseif state.JournalEnabled then
            return 'Journal'
        end
    elseif InputActionService:WasPressed('QuickKeysMenu') then
        return if state.Window == 'QuickKeys' then 'Close' else 'QuickKeys'
    end

    return nil
end

function PlayerControls.GetAttackType()
    if Numidium.Services.SettingsService.Gameplay.BestAttack then
        return 'best'
    end

    local forward = InputActionService:GetValue('MoveForwardBackward')
    local right = InputActionService:GetValue('MoveLeftRight')

    if InputActionService:IsPressed('MoveLeft') or InputActionService:IsPressed('MoveRight')
        or math.abs(right) > math.abs(forward) then
        return 'slash'
    elseif InputActionService:IsPressed('MoveForward') or InputActionService:IsPressed('MoveBackward')
        or forward ~= 0 then
        return 'thrust'
    end

    return 'chop'
end

function PlayerControls.GetStanceRequest(state)
    if state.Dead then
        return 'Nothing'
    end

    local canReadyWeapon = state.InventoryEnabled and state.FightingEnabled

    if state.Stance == 'Weapon' and not canReadyWeapon then
        return 'Nothing'
    end

    if not state.Enabled then
        return nil
    end

    if InputActionService:WasPressed('ToggleSpell') then
        return if state.Stance == 'Spell' then 'Nothing' else 'Spell'
    elseif canReadyWeapon and InputActionService:WasPressed('ToggleWeapon') then
        return if state.Stance == 'Weapon' then 'Nothing' else 'Weapon'
    end

    return nil
end

function PlayerControls:UpdateActions(state)
    local held = InputActionService:IsPressed('Use')
    local pressed = InputActionService:WasPressed('Use') or (held and not self.Using)
    local stance = PlayerControls.GetStanceRequest(state)

    self.Using = held

    local active = stance or state.Stance
    local use = (active == 'Spell' and pressed) or (active == 'Weapon' and held)

    PlayerControlService:RequestActions({
        Use = state.Enabled and use,
        UsePressed = state.Enabled and pressed,
        AttackType = if active == 'Weapon' and pressed then PlayerControls.GetAttackType() else nil,
        Stance = stance,
        Window = PlayerControls.GetWindowRequest(state),
    })
end

function PlayerControls:OnInputStep(state, camera)
    if state.Session ~= self.Session then
        self.Session = state.Session
        self.AutoMove = false
        self.Using = false
    end

    if Network and state.Enabled and SaveService:CanSnapshot() then
        if InputActionService:WasPressed('QuickSave') then
            local localize = Numidium.Services.L10NService.GetContext('LuaV2Title')
            SaveService:SaveSnapshot(localize('QuickSnapshot'), 'Quick')
        elseif InputActionService:WasPressed('QuickLoad') then
            local snapshots = SaveService:GetSnapshots(Network:GetWorldId(), Network:GetCharacterId())

            if snapshots[1] then
                local Compatibility = require('scripts.numidium-v2.morrowind.ui.save_games.compatibility')
                local slot = snapshots[1]
                Compatibility.Confirm(slot.Files, function()
                    SaveService:PlayWorld(slot.WorldId, slot.CharacterId, slot.Id)
                end)
                return
            end
        end
    end

    if state.Dead then
        self.AutoMove = false
    end

    self:UpdateActions(state)

    if not state.Enabled then
        PlayerControlService:RequestMovement({
            Forward = 0,
            Right = 0,
            Run = false,
            Sneak = state.Sneaking,
            Jump = false,
        })
        return
    end

    local forwardAxis, rightAxis, run = PlayerControls.GetStickMovement(state)
    local smooth = state.SmoothControllerMovement
    local forward = PlayerControls.GetDirection('MoveForward', forwardAxis, smooth)
        - PlayerControls.GetDirection('MoveBackward', -forwardAxis, smooth)
    local right = PlayerControls.GetDirection('MoveRight', rightAxis, smooth)
        - PlayerControls.GetDirection('MoveLeft', -rightAxis, smooth)

    if InputActionService:WasPressed('AutoMove') then
        self.AutoMove = not self.AutoMove
    end

    if forward ~= 0 then
        self.AutoMove = false
    elseif self.AutoMove then
        forward = 1
    end

    local sneak = InputActionService:IsPressed('Sneak')

    if state.ToggleSneak then
        sneak = state.Sneaking ~= InputActionService:WasPressed('Sneak')
    end

    local movement = {
        Forward = forward,
        Right = right,
        Run = run,
        Sneak = sneak,
        Jump = InputActionService:WasPressed('Jump'),
    }

    if camera then
        camera:OrientMovement(state, movement)
    end

    PlayerControlService:RequestMovement(movement)
end

return PlayerControls
