local Startup = {}
Startup.Dialogs = require('scripts.omw-v2.morrowind.ui.dialogs')

function Startup.StartLoading()
    local LoadingScreen = require('scripts.omw-v2.morrowind.ui.loading_screen')
    local loading = LoadingScreen.new()

    loading:Mount()

    local Services = OpenMW.Services

    if Services.LoadingService.SkipMenu then
        return
    end

    local logo = Services.L10NService:GetFallbackString('Movies_Company_Logo')

    if logo ~= '' then
        loading:PlayStartupVideo('video/' .. logo)
    end
end

function Startup.StartControls()
    local PlayerControls = require('scripts.omw-v2.morrowind.player_controls')
    local Camera = require('scripts.omw-v2.morrowind.camera')
    local controls = PlayerControls.new()
    local camera = Camera.new()

    OpenMW.Services.CameraService.LookInput:Connect(function(input)
        camera:OnLookInput(input)
    end)

    OpenMW.Services.PlayerControlService.InputStep:Connect(function(state)
        camera:OnInputStep(state)
        controls:OnInputStep(state, camera)
    end)
end

-- Native windows can open without a Luau input capture.
local function WatchNativeMenus()
    local Services = OpenMW.Services
    local wasOpen = false
    local pause

    Services.RunService.PreRender:Connect(function()
        local open = Services.UIService:IsNativeUIActive()

        if open == wasOpen then
            return
        end

        wasOpen = open

        if open then
            pause = Services.TimeService:Pause()
        elseif pause then
            pause:Release()
            pause = nil
        end
    end)
end

function Startup.StartWorldUI()
    local ActivationSounds = require('scripts.omw-v2.morrowind.activation_sounds')

    ActivationSounds.Mount()

    if OpenMW.Services.AnimationService then
        local AnimationController = require('scripts.omw-v2.morrowind.animation_controller')
        local animations = AnimationController.new()

        animations:Mount()
    end

    local InventoryController = require('scripts.omw-v2.morrowind.ui.inventory.controller')
    local inventory = InventoryController.new()

    inventory:Mount()

    local Dialogue = require('scripts.omw-v2.morrowind.ui.dialogue')
    local dialogue = Dialogue.new()

    dialogue:Mount()

    if OpenMW.Services.CombatService then
        local CombatFeedback = require('scripts.omw-v2.morrowind.combat_feedback')
        local feedback = CombatFeedback.new()

        feedback:Mount()
    end

    if OpenMW.Services.TimeService then
        local Music = require('scripts.omw-v2.morrowind.music')
        local music = Music.new()

        WatchNativeMenus()
        music:Mount()
    end
end

function Startup.StartPauseMenu()
    local PauseMenu = require('scripts.omw-v2.morrowind.ui.pause_menu')
    local menu = PauseMenu.new()

    menu:Mount()
end

function Startup.StartTitle()
    local TitleScreen = require('scripts.omw-v2.morrowind.ui.title_screen')
    local title = TitleScreen.new()

    title:Mount()
end

return table.freeze(Startup)
