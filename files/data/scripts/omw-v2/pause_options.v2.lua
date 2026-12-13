local services = OpenMW.Services
local menu = services.MenuService
local input = services.UserInputService
local options

local function pauseMenuVisible()
    return menu.IsMainMenuVisible() and not menu.IsTitleVisible()
end

menu.OptionsRequested:Connect(function()
    if not pauseMenuVisible() then return end
    if not options then
        options = require('scripts.omw-v2.ui.options.settings_shell').new(OpenMW.UI.Root)
    end
    if not options.IsOpen() then options.Open() end
end)

local function back()
    if options and options.IsOpen() and pauseMenuVisible() then options.Back() end
end

input.KeyDown:Connect(function(event)
    if event.ScanCodeName == 'Escape' then back() end
end)

input.GamepadButtonDown:Connect(function(event)
    if event.ButtonName == 'b' or event.ButtonName == 'start' then back() end
end)

services.RunService.PreRender:Connect(function()
    if options and options.IsOpen() and not pauseMenuVisible() then options.Close(false) end
end)
