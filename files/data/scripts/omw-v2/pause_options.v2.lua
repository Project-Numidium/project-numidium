local Services = OpenMW.Services
local MenuService = Services.MenuService
local UserInputService = Services.UserInputService
local options

local function IsPauseMenuVisible()
    return MenuService.IsMainMenuVisible() and not MenuService.IsTitleVisible()
end

MenuService.OptionsRequested:Connect(function()
    if not IsPauseMenuVisible() then
        return
    end

    if not options then
        options = require('scripts.omw-v2.ui.options.settings_shell').new()
        options.Root.Parent = OpenMW.UI.Root
    end

    if not options.IsOpen() then
        options.Open()
    end
end)

local function OnBack()
    if options and options.IsOpen() and IsPauseMenuVisible() then
        options.Back()
    end
end

UserInputService.KeyDown:Connect(function(event)
    if event.ScanCodeName == 'Escape' then
        OnBack()
    end
end)

UserInputService.GamepadButtonDown:Connect(function(event)
    if event.ButtonName == 'b' or event.ButtonName == 'start' then
        OnBack()
    end
end)

Services.RunService.PreRender:Connect(function()
    if options and options.IsOpen() and not IsPauseMenuVisible() then
        options.Close(false)
    end
end)
