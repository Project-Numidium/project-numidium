local Services = OpenMW.Services
local MenuService = Services.MenuService
local UserInputService = Services.UserInputService
local Options

local function IsPauseMenuVisible()
    return MenuService.IsMainMenuVisible() and not MenuService.IsTitleVisible()
end

MenuService.OptionsRequested:Connect(function()
    if not IsPauseMenuVisible() then return end
    if not Options then
        Options = require('scripts.omw-v2.ui.options.settings_shell').new()
        Options.Root.Parent = OpenMW.UI.Root
    end
    if not Options.IsOpen() then Options.Open() end
end)

local function OnBack()
    if Options and Options.IsOpen() and IsPauseMenuVisible() then Options.Back() end
end

UserInputService.KeyDown:Connect(function(Event)
    if Event.ScanCodeName == 'Escape' then OnBack() end
end)

UserInputService.GamepadButtonDown:Connect(function(Event)
    if Event.ButtonName == 'b' or Event.ButtonName == 'start' then OnBack() end
end)

Services.RunService.PreRender:Connect(function()
    if Options and Options.IsOpen() and not IsPauseMenuVisible() then Options.Close(false) end
end)
