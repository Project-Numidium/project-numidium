local MenuService = OpenMW.Services.MenuService
local UserInputService = OpenMW.Services.UserInputService
local TitleScreen = require('scripts.omw-v2.ui.title_screen')

local title = TitleScreen.new()
title.Root.Parent = OpenMW.UI.Root

if not MenuService.ClaimTitle() then
    title.Root:Destroy()
    return
end

local connections = {}

local function OnFrame()
    if not MenuService.IsTitleVisible() then
        return
    end

    local success, message = pcall(title.Update, title)

    if not success then
        for _, connection in connections do
            connection:Disconnect()
        end

        title.Root:Destroy()
        MenuService.ReleaseTitle()
        error(message)
    end
end

connections.Frame = OpenMW.Events.OnFrame:Connect(OnFrame)
connections.State = OpenMW.Events.OnStateChanged:Connect(function() title:OnStateChanged() end)
connections.Keyboard = UserInputService.KeyDown:Connect(function(event) title:OnKeyDown(event) end)
connections.Gamepad = UserInputService.GamepadButtonDown:Connect(function(event) title:OnGamepadButtonDown(event) end)
