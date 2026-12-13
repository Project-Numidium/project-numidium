local Services = OpenMW.Services
local MenuService = Services.MenuService
local UserInputService = Services.UserInputService
local Dialog

local function IsPauseMenuVisible()
    return MenuService.IsMainMenuVisible() and not MenuService.IsTitleVisible()
end

MenuService.LoadRequested:Connect(function()
    if Dialog or not IsPauseMenuVisible() then return end
    Dialog = require('scripts.omw-v2.ui.load_game.dialog').new()
    Dialog.Root.Parent = OpenMW.UI.Root
    Dialog.Closed:Connect(function() Dialog = nil end)
    Dialog.Open()
end)

UserInputService.KeyDown:Connect(function(Event)
    if Event.ScanCodeName == 'Escape' and Dialog and IsPauseMenuVisible() then Dialog.Back() end
end)

UserInputService.GamepadButtonDown:Connect(function(Event)
    if not Dialog or not IsPauseMenuVisible() then return end
    if Event.ButtonName == 'b' or Event.ButtonName == 'start' then
        Dialog.Back()
    elseif Event.ButtonName == 'y' then
        Dialog.OpenCharacterPicker()
    end
end)

Services.RunService.PreRender:Connect(function()
    if Dialog and not IsPauseMenuVisible() then Dialog.Close(false) end
end)
