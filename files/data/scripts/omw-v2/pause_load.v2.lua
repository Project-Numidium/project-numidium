local services = OpenMW.Services
local menu = services.MenuService
local input = services.UserInputService
local dialog

local function pauseMenuVisible()
    return menu.IsMainMenuVisible() and not menu.IsTitleVisible()
end

menu.LoadRequested:Connect(function()
    if dialog or not pauseMenuVisible() then return end
    dialog = require('scripts.omw-v2.ui.load_game.dialog').new(OpenMW.UI.Root, function() dialog = nil end)
end)

input.KeyDown:Connect(function(event)
    if event.ScanCodeName == 'Escape' and dialog and pauseMenuVisible() then dialog.Back() end
end)

input.GamepadButtonDown:Connect(function(event)
    if not dialog or not pauseMenuVisible() then return end
    if event.ButtonName == 'b' or event.ButtonName == 'start' then
        dialog.Back()
    elseif event.ButtonName == 'y' then
        dialog.OpenCharacterPicker()
    end
end)

services.RunService.PreRender:Connect(function()
    if dialog and not pauseMenuVisible() then dialog.Close(false) end
end)
