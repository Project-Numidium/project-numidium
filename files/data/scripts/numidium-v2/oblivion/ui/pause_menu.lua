local Services = Numidium.Services
local Run = Services.RunService
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Lighting = Services.LightingService
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local Button = require('scripts.numidium-v2.oblivion.ui.components.button')
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local Confirmation = require('scripts.numidium-v2.oblivion.ui.components.confirmation')
local Localize = Services.L10NService.GetContext('LuaV2Title')

local Choices = require('scripts.numidium-v2.oblivion.ui.components.choices')
local Saves = require('scripts.numidium-v2.oblivion.ui.saves')
local Multiplayer = require('scripts.numidium-v2.oblivion.ui.multiplayer')
local Network = Services.NetworkService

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

    self.Heading = UI.TextLabel.new()
    self.Heading.Font = Theme.GetSmallFont()
    self.Heading.TextAlignH = Alignment.Center
    self.Heading.TextAlignV = Alignment.Center
    self.Heading.TextColor = Theme.PauseTitle
    self.Heading.ZIndex = 1
    self.Heading.Parent = self.Panel
    self.Buttons = {}

    self.Menu = Choices.new(self)

    for _, name in {'ReturnGame', 'Save', 'Load', 'MPSession', 'Options', 'Quit'} do
        local label = if name == 'ReturnGame' then 'PauseReturn' elseif name == 'MPSession' then 'Multiplayer' else name
        local button = Button.new(name, Localize(label))
        button.Root.ZIndex = 1
        button.Root.Parent = self.Panel
        if name == 'ReturnGame' or name == 'Quit' then
            button.ClickSound = Theme.Sounds.Cancel
        end
        self.Buttons[name] = button
    end

    self.Dialog = Confirmation.new(self.Root)
    self.Dialog.Confirm.ClickSound = Theme.Sounds.Cancel
    self.Dialog.Confirmed:Connect(function() self:Leave() end)
    self.Buttons.ReturnGame.Activated:Connect(function() self:Close() end)
    self.Buttons.Quit.Activated:Connect(function() self:ShowQuit() end)
    self.Buttons.Options.Activated:Connect(function() self:ShowOptions() end)
    self.Buttons.Save.Activated:Connect(function() Saves.Save(self.Menu) end)
    self.Buttons.Load.Activated:Connect(function() Saves.Load(self.Menu) end)
    self.Buttons.MPSession.Activated:Connect(function() Multiplayer.Info(self.Menu) end)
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
    local w, h = math.round(328 * scale), math.round((170 + 64 * #self.VisibleButtons) * scale)

    self.Panel.Size = LayoutVector.new(0, w, 0, h)
    self.Panel.Position = LayoutVector.new(0.5, -math.floor(w / 2), 0.5, -math.floor(h / 2))

    if self.Paper then
        self.Paper:Destroy()
    end

    self.Paper = UI.Frame.new()
    self.Paper.Size = self.Root.Size
    self.Paper.Parent = self.Panel
    Artwork.Panel(self.Paper, w, h, scale)

    local function Pixels(value)
        return math.round(value * scale)
    end

    self.Heading.TextSize = Pixels(22)
    Artwork.Place(self.Heading, Pixels(44), Pixels(54), Pixels(240), Pixels(48))
    local titleWidth = Services.FontService:MeasureText(self.Heading.Text, {
        Font = self.Heading.Font, TextSize = self.Heading.TextSize,
    }).X
    local gap = math.ceil(titleWidth / 2) + Pixels(14)
    local center = math.floor(w / 2)

    Artwork.Image(self.Paper, Theme.TitleLeft, center - gap - Pixels(35), Pixels(70), Pixels(64), Pixels(32))
    Artwork.Image(self.Paper, Theme.TitleRight, center + gap, Pixels(70), Pixels(64), Pixels(32))

    for index, button in self.VisibleButtons do
        local size = Pixels(28)
        local textWidth = Services.FontService:MeasureText(button.Label.Text, {TextSize = size}).X

        size = math.max(1, math.floor(size * math.min(1, Pixels(210) / math.max(1, textWidth))))
        local buttonWidth = Button.ResizeChoice(button, size, scale)
        button.Root.Position = LayoutVector.new(0.5, -math.floor(buttonWidth / 2), 0, Pixels(48 + index * 64))
    end

    if self.Modal and self.Modal.Root.Visible then
        self.Modal:Resize(width, height)
    end
end

function PauseMenu:Open()
    if not self.InWorld or self.Leaving or Services.UIService:IsInputCaptured() then
        return
    end

    self.Session = Network:GetSessionInfo()
    self.VisibleButtons = {}
    self.Heading.Text = Localize(if self.Session then 'PauseMenu' else 'Paused')
    local order = if self.Session then {'ReturnGame', 'MPSession', 'Options', 'Quit'}
        else {'ReturnGame', 'Save', 'Load', 'Options', 'Quit'}

    for name, button in self.Buttons do
        button.Root.Visible = table.find(order, name) ~= nil
    end
    for _, name in order do
        table.insert(self.VisibleButtons, self.Buttons[name])
    end

    self.Scale = nil
    self.Root.Visible = true
    self:Resize()
    if Lighting then
        Lighting:SetMonochromeTint(Theme.PauseTint)
    end
    self.Capture = Services.UIService:CaptureInput(self.Root, {
        Pause = self.Session == nil,
        InitialFocus = self.Buttons.ReturnGame.Root,
        CursorMode = Numidium.Enum.CursorMode.Free,
    })
end

function PauseMenu:Close()
    self.Binding = nil
    if self.Capture then
        if self.Modal then
            self.Modal:Close(false)
        end
        self.Capture:Release()
        self.Capture = nil
        self.Root.Visible = false
        if Lighting then
            Lighting:SetMonochromeTint(nil)
        end
    end
end

function PauseMenu:ShowQuit()
    self.Menu:Show(Localize('Quit'), {
        {Text = Localize('ReturnToTitle'), Select = function() self:Confirm(false) end},
        {Text = Localize('ExitGame'), Select = function() self:Confirm(true) end},
    })
end

function PauseMenu:ShowBindings(set)
    local actions = Services.InputActionService
    local rows = {}

    for _, name in {'Ready', 'Attack', 'Block', 'View', 'Inventory'} do
        local id = 'Oblivion.' .. name
        local binding = actions:GetActionBinding(id, set)

        table.insert(rows, {
            Text = Localize('Bind' .. name) .. '  ' .. binding,
            Select = function()
                self.Binding = {Id = id, Set = set}
                self.Menu:Show(Localize('BindPrompt'), {}, function()
                    self.Binding = nil
                    self:ShowBindings(set)
                end)
            end,
        })
    end

    table.insert(rows, {
        Text = Localize('BindReset'),
        Select = function()
            for _, name in {'Ready', 'Attack', 'Block', 'View', 'Inventory'} do
                actions:SetActionBinding('Oblivion.' .. name, set, nil)
            end
            self:ShowBindings(set)
        end,
    })
    self.Menu:Show(Localize('Bind' .. set), rows, function() self:ShowOptions() end)
end

function PauseMenu:Bind(set, token)
    local binding = self.Binding
    if not binding or binding.Set ~= set then
        return
    end

    self.Binding = nil
    Services.InputActionService:SetActionBinding(binding.Id, set, token)
    self.Menu:Close()
    self:ShowBindings(set)
end

function PauseMenu:ShowOptions()
    local input = Services.SettingsService.Input
    local rows = {}

    for _, key in {'InvertXAxis', 'InvertYAxis'} do
        table.insert(rows, {
            Text = Localize('Pause' .. key) .. '  ' .. Localize(if input[key] then 'PauseOn' else 'PauseOff'),
            Select = function()
                input[key] = not input[key]
                Services.SettingsService:Save()
                self:ShowOptions()
            end,
        })
    end

    for _, direction in {-1, 1} do
        table.insert(rows, {
            Text = string.format('%s  %s', Localize('PauseSensitivity'), if direction < 0 then '-' else '+'),
            Select = function()
                input.CameraSensitivity = math.clamp(input.CameraSensitivity + direction * 0.1, 0.2, 5)
                Services.SettingsService:Save()
                self:ShowOptions()
            end,
        })
    end
    for _, set in {'KeyboardMouse', 'Controller'} do
        table.insert(rows, {Text = Localize('Bind' .. set), Select = function() self:ShowBindings(set) end})
    end
    self.Menu:Show(Localize('Options'), rows, nil, nil,
        string.format('%s  %.2f', Localize('PauseSensitivity'), input.CameraSensitivity), Localize('PauseReturn'))
end

function PauseMenu:Confirm(quit)
    self.Modal = self.Dialog
    self.Quit = quit
    if self.Session then
        self.Dialog:Open(Localize(if self.Session.IsHost then 'MPCheckpointHint' else 'MPLeaveHint'),
            Localize(if quit then 'ExitGame' elseif self.Session.IsHost then 'MPCheckpointEnd' else 'MPLeave'))
        return
    end
    self.Dialog:Open(Localize(if quit then 'ExitGamePrompt' else 'ReturnToTitlePrompt'),
        Localize(if quit then 'ExitGame' else 'ReturnToTitle'))
end

function PauseMenu:Leave()
    if self.Session and self.Session.IsHost then
        if not pcall(Network.SaveAndEnd, Network) then
            self.Menu:Prompt(Localize('MPSaveError'))
            return
        end
    elseif self.Session or not self.Quit then
        Network:Disconnect()
    end

    self.Leaving = true
    if self.Quit then
        Services.MenuService.Quit()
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
    elseif self.Modal and self.Modal.Root.Visible then
        self.Modal:OnInput(key)
    elseif toggle or key == 'b' then
        self.Buttons.ReturnGame:FireActivated()
    elseif key == 'Up' or key == 'dpup' or key == 'Down' or key == 'dpdown' or key == 'Tab' then
        local step = if key == 'Up' or key == 'dpup' then -1 else 1

        for index, button in self.VisibleButtons do
            if button.Focused then
                self.VisibleButtons[(index - 1 + step) % #self.VisibleButtons + 1].Root:Focus()
                return
            end
        end
    end
end

function PauseMenu:Mount()
    self.Root.Parent = UI.Root
    self.AutosaveNotice = Saves.MountNotice()
    Run.WorldEntered:Connect(function() self.InWorld = true end)
    Run.WorldLeft:Connect(function()
        self.InWorld = false
        self.Leaving = false
        self:Close()
    end)
    Run.Stopping:Connect(function() self:Close() end)
    Run.PreRender:Connect(function() self:Resize() end)
    local input = Services.UserInputService
    input.KeyDown:Connect(function(event)
        if self.Binding and event.ScanCodeName ~= 'Escape' then
            self:Bind('KeyboardMouse', 'Key:' .. event.ScanCodeName)
        else
            self:OnInput(event.ScanCodeName)
        end
    end)
    input.PointerDown:Connect(function(event)
        if self.Binding then
            self:Bind('KeyboardMouse', 'Mouse:' .. tostring(event.Button))
        end
    end)
    input.GamepadButtonDown:Connect(function(event)
        if self.Binding and event.ButtonName ~= 'start' then
            self:Bind('Controller', 'Button:' .. event.ButtonName)
        else
            self:OnInput(event.ButtonName)
        end
    end)
    input.GamepadAxisChanged:Connect(function(event)
        if self.Binding and event.Value > 0.7 then
            self:Bind('Controller', 'Axis:' .. event.AxisName)
        end
    end)
end

return table.freeze(PauseMenu)
