local Services = Numidium.Services
local Run = Services.RunService
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local Button = require('scripts.numidium-v2.oblivion.ui.components.button')
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local Confirmation = require('scripts.numidium-v2.oblivion.ui.components.confirmation')
local Localize = Services.L10NService.GetContext('LuaV2Title')

local PauseMenu = {}
PauseMenu.__index = PauseMenu

function PauseMenu.new()
    local self = setmetatable({}, PauseMenu)
    self.Root = UI.Frame.new()
    self.Root.Name = 'OblivionPause'
    self.Root.Size = LayoutVector.new(1, 0, 1, 0)
    self.Root.Visible = false

    self.Panel = UI.Frame.new()
    self.Panel.Parent = self.Root

    self.Buttons = {}

    for _, name in {'ReturnGame', 'ReturnToTitle', 'ExitGame'} do
        local button = Button.new(name, Localize(name))
        button.Root.ZIndex = 1
        button.Root.Parent = self.Panel
        button.ClickSound = Theme.Sounds.Cancel
        table.insert(self.Buttons, button)
    end

    self.Dialog = Confirmation.new(self.Root)
    self.Dialog.Confirm.ClickSound = Theme.Sounds.Cancel
    self.Dialog.Confirmed:Connect(function() self:Leave() end)
    self.Buttons[1].Activated:Connect(function() self:Close() end)
    self.Buttons[2].Activated:Connect(function() self:Confirm(false) end)
    self.Buttons[3].Activated:Connect(function() self:Confirm(true) end)
    return self
end

function PauseMenu:Resize()
    if not self.Root.Visible then
        return
    end

    local width, height = UI.GetViewportSize()
    local scale = math.min(width / 1280, height / 960)

    if self.Scale == scale then
        return
    end

    self.Scale = scale
    local w, h = math.round(580 * scale), math.round(300 * scale)

    self.Panel.Size = LayoutVector.new(0, w, 0, h)
    self.Panel.Position = LayoutVector.new(0.5, -math.floor(w / 2), 0.5, -math.floor(h / 2))

    if self.Paper then
        self.Paper:Destroy()
    end

    self.Paper = UI.Frame.new()
    self.Paper.Size = self.Root.Size
    self.Paper.Parent = self.Panel
    Artwork.Panel(self.Paper, w, h, scale)

    for index, button in self.Buttons do
        local size = Button.ResizeChoice(button, math.max(1, math.round(32 * scale)), scale)
        button.Root.Position = LayoutVector.new(0.5, -math.floor(size / 2), 0, math.round(index * 61 * scale))
    end

    if self.Dialog.Root.Visible then
        self.Dialog:Resize(width, height)
    end
end

function PauseMenu:Open()
    if not self.InWorld or self.Leaving or Services.UIService:IsInputCaptured() then
        return
    end

    self.Root.Visible = true
    self:Resize()
    self.Capture = Services.UIService:CaptureInput(self.Root, {
        Pause = true,
        InitialFocus = self.Buttons[1].Root,
        CursorMode = Numidium.Enum.CursorMode.Free,
    })
end

function PauseMenu:Close()
    if self.Capture then
        self.Dialog:Close(false)
        self.Capture:Release()
        self.Capture = nil
        self.Root.Visible = false
    end
end

function PauseMenu:Confirm(quit)
    self.Quit = quit
    self.Dialog:Open(Localize(if quit then 'ExitGamePrompt' else 'ReturnToTitlePrompt'),
        Localize(if quit then 'ExitGame' else 'ReturnToTitle'))
end

function PauseMenu:Leave()
    self.Leaving = true

    if self.Quit then
        Services.MenuService.Quit()
    else
        Services.NetworkService:Disconnect()
    end
end

function PauseMenu:OnInput(key)
    local toggle = key == 'Escape' or key == 'start'

    if self.Leaving then
        return
    elseif not self.Capture then
        if toggle then
            self:Open()
        end
    elseif self.Dialog.Root.Visible then
        self.Dialog:OnInput(if toggle then 'Escape' else key)
    elseif toggle or key == 'b' then
        self.Buttons[1]:FireActivated()
    elseif key == 'Up' or key == 'dpup' or key == 'Down' or key == 'dpdown' or key == 'Tab' then
        local step = if key == 'Up' or key == 'dpup' then -1 else 1

        for index, button in self.Buttons do
            if button.Focused then
                self.Buttons[(index - 1 + step) % #self.Buttons + 1].Root:Focus()
                return
            end
        end
    end
end

function PauseMenu:Mount()
    self.Root.Parent = UI.Root
    Run.WorldEntered:Connect(function() self.InWorld = true end)
    Run.WorldLeft:Connect(function()
        self.InWorld = false
        self.Leaving = false
        self:Close()
    end)
    Run.Stopping:Connect(function() self:Close() end)
    Run.PreRender:Connect(function() self:Resize() end)
    Services.UserInputService.KeyDown:Connect(function(event) self:OnInput(event.ScanCodeName) end)
    Services.UserInputService.GamepadButtonDown:Connect(function(event) self:OnInput(event.ButtonName) end)
end

return table.freeze(PauseMenu)
