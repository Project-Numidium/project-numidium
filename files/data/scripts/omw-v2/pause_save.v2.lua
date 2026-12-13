local Services = OpenMW.Services
local MenuService = Services.MenuService
local UserInputService = Services.UserInputService
local dialog

local function IsPauseMenuVisible()
    return MenuService.IsMainMenuVisible() and not MenuService.IsTitleVisible()
end

MenuService.SaveRequested:Connect(function()
    if dialog or not IsPauseMenuVisible() or not Services.SaveService:CanSave() then
        return
    end

    dialog = require('scripts.omw-v2.ui.save_game.dialog').new()
    dialog.Root.Parent = OpenMW.UI.Root

    dialog.Closed:Connect(function() dialog = nil end)
    dialog.Open()
end)

UserInputService.KeyDown:Connect(function(event)
    if event.ScanCodeName == 'Escape' and dialog and IsPauseMenuVisible() then
        dialog.Back()
    end
end)

UserInputService.GamepadButtonDown:Connect(function(event)
    if not dialog or not IsPauseMenuVisible() then
        return
    end

    if event.ButtonName == 'b' or event.ButtonName == 'start' then
        dialog.Back()
    end
end)

Services.RunService.PreRender:Connect(function()
    if dialog and not IsPauseMenuVisible() then
        dialog.Close()
    end
end)
