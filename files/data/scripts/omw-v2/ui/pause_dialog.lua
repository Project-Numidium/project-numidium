local Services = OpenMW.Services
local MenuService = Services.MenuService
local UserInputService = Services.UserInputService

local PauseDialog = {}
PauseDialog.__index = PauseDialog

function PauseDialog.new(request, options)
    local self = setmetatable({}, PauseDialog)
    self.Options = options
    self.IsOpen = false

    request:Connect(function() self:Open() end)
    UserInputService.KeyDown:Connect(function(event) self:OnKeyDown(event) end)
    UserInputService.GamepadButtonDown:Connect(function(event) self:OnGamepadButtonDown(event) end)
    Services.RunService.PreRender:Connect(function() self:OnPreRender() end)

    return self
end

function PauseDialog.IsPauseMenuVisible()
    return MenuService.IsMainMenuVisible() and not MenuService.IsTitleVisible()
end

function PauseDialog:Open()
    if self.IsOpen or not PauseDialog.IsPauseMenuVisible() then
        return
    end

    if self.Options.CanOpen and not self.Options.CanOpen() then
        return
    end

    if not self.Dialog then
        self.Dialog = self.Options.Create()
        self.Dialog.Root.Parent = OpenMW.UI.Root
        self.Dialog.Closed:Connect(function() self:OnClosed() end)
    end

    self.IsOpen = true
    self.Dialog.Open()
end

function PauseDialog:OnClosed()
    self.IsOpen = false

    if not self.Options.Reuse then
        self.Dialog = nil
    end
end

function PauseDialog:OnKeyDown(event)
    if self.IsOpen and event.ScanCodeName == 'Escape' and PauseDialog.IsPauseMenuVisible() then
        self.Dialog.Back()
    end
end

function PauseDialog:OnGamepadButtonDown(event)
    if not self.IsOpen or not PauseDialog.IsPauseMenuVisible() then
        return
    end

    if event.ButtonName == 'b' or event.ButtonName == 'start' then
        self.Dialog.Back()
    elseif event.ButtonName == 'y' and self.Dialog.OpenCharacterPicker then
        self.Dialog.OpenCharacterPicker()
    end
end

function PauseDialog:OnPreRender()
    if self.IsOpen and not PauseDialog.IsPauseMenuVisible() then
        self.Dialog.Close(false)
    end
end

return table.freeze(PauseDialog)
