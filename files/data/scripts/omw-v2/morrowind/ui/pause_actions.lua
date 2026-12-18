local UI = OpenMW.UI
local Services = OpenMW.Services
local MenuService = Services.MenuService
local LayoutVector = UI.LayoutVector
local Alignment = OpenMW.Enum.Alignment
local TitleColumn = require('scripts.omw-v2.ui.title_column')
local MenuButton = require('scripts.omw-v2.morrowind.ui.menu_button')

local PauseActions = {}
PauseActions.__index = PauseActions

function PauseActions.new(menu)
    local self = setmetatable({}, PauseActions)
    self.Column = TitleColumn.new()
    self.Buttons = {}

    self.Root = self.Column.Root
    self.Root.Name = 'PauseActions'
    self.Root.Size = LayoutVector.new(1, 0, 0, 0)
    self.Root.MaxWidth = 300
    self.Root.GridAlignSelf = Alignment.Center

    local network = Services.NetworkService
    local connected = network and network:IsConnected()
    self.Multiplayer = connected and network:GetSessionInfo() ~= nil

    if MenuService.IsGameRunning() then
        self:Add('ReturnGame', function() menu:Resume() end)
    end

    if self.Multiplayer then
        self:Add('Multiplayer', function() menu:OpenSession() end)
    end

    if connected then
        self:Add('ReturnToTitle', function() menu:ReturnToTitle() end)
    else
        self:Add('NewGame', function() menu:ConfirmNewGame() end)
    end

    if (connected and Services.SaveService:CanSnapshot()) or Services.SaveService:CanSave() then
        self:Add('SaveGame', function() menu:OpenSave() end)
    end

    if (connected and not self.Multiplayer) or (not connected and MenuService.HasSaves()) then
        self:Add('LoadGame', function() menu:OpenLoad() end)
    end

    self:Add('Options', function() menu:OpenOptions() end)
    self:Add('Exit', function() menu:ConfirmQuit() end)

    return self
end

function PauseActions:Add(key, callback)
    local button = MenuButton.new(self.Column, key)
    local index = #self.Buttons + 1

    self.Buttons[index] = button
    button.Root.Name = key

    button.Activated:Connect(function()
        Services.SoundService.playSound('Menu Click')
        callback()
    end)

    button.Root.GamepadButtonDown:Connect(function(event)
        self:Navigate(index, event.ButtonName)
    end)

    button.Root.KeyDown:Connect(function(event)
        self:Navigate(index, event.ScanCodeName)
    end)
end

function PauseActions:Navigate(index, key)
    if key == 'Up' or key == 'dpup' then
        self.Buttons[(index - 2) % #self.Buttons + 1].Root:Focus()
    elseif key == 'Down' or key == 'dpdown' then
        self.Buttons[index % #self.Buttons + 1].Root:Focus()
    end
end

return table.freeze(PauseActions)
