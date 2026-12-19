local Services = Numidium.Services
local Menu, UI
local frames = 0
local menu

local function Choose(name)
    for _, button in menu.Actions.Buttons do
        if button.Root.Name == name then
            button:FireActivated({})
            return
        end
    end

    error('Missing pause action ' .. name)
end

local function TestFrame()
    if not Menu.IsGameRunning() then
        return
    end

    frames += 1

    if frames == 24 then
        assert(not UI:IsInputCaptured())
        menu:OnKeyDown({ScanCodeName = 'Escape'})
    elseif frames == 28 then
        assert(menu.Root.Visible and UI:IsInputCaptured() and UI:IsPaused())
        assert(menu.Actions.Root.AbsoluteSize.Y > 0)
        assert(not menu.Actions.Multiplayer and not UI:IsNativeUIActive())
        assert(Services.RunService:GetGameState() == 'Running')
        Choose('Options')
    elseif frames == 32 then
        assert(menu.Options.IsOpen() and UI:IsPaused())
        menu:OnGamepadButtonDown({ButtonName = 'b'})
    elseif frames == 36 then
        assert(not menu.Options.IsOpen() and menu.Area.Visible and UI:IsPaused())
        Choose('Exit')
    elseif frames == 40 then
        assert(menu.Confirmation:IsOpen())
        menu:OnKeyDown({ScanCodeName = 'Escape'})
    elseif frames == 44 then
        assert(not menu.Confirmation:IsOpen() and UI:IsPaused())
        menu:OnGamepadButtonDown({ButtonName = 'start'})
    elseif frames == 48 then
        assert(not menu.Root.Visible and not UI:IsInputCaptured() and not UI:IsPaused())
        menu:OnGamepadButtonDown({ButtonName = 'start'})
    elseif frames == 52 then
        assert(UI:IsPaused() and menu.Root.Visible)
        Choose('ReturnGame')
    elseif frames == 56 then
        assert(not menu.Root.Visible and not UI:IsPaused())
        print('PAUSE_MENU_PASSED')
    end
end

Services.RunService.EngineReady:Connect(function()
    Menu = Services.MenuService
    UI = Services.UIService

    local PauseMenu = require('scripts.numidium-v2.morrowind.ui.pause_menu')
    menu = PauseMenu.new()
    menu:Mount()

    Services.RunService.PreRender:Connect(TestFrame)
end)
