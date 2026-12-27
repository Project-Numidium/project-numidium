local Compatibility = require('scripts.numidium-v2.morrowind.ui.save_games.compatibility')
local UI = Numidium.UI
local Services = Numidium.Services
local Localize = Services.L10NService.GetContext('LuaV2Title')
local Controls = require('scripts.numidium-v2.morrowind.ui.multiplayer.controls')
local Dialogs = require('scripts.numidium-v2.morrowind.ui.multiplayer.dialogs')
local Join = require('scripts.numidium-v2.morrowind.ui.multiplayer.join')
local Host = require('scripts.numidium-v2.morrowind.ui.multiplayer.host')
local Characters = require('scripts.numidium-v2.morrowind.ui.multiplayer.characters')

local Menu = {}
Menu.__index = Menu

function Menu.new(controller)
    local self = setmetatable({}, Menu)
    self.Controller = controller
    self.Root = UI.Frame.new()
    self.Root.Size = UI.LayoutVector.new(1, 0, 1, 0)
    self.Root.ZIndex = 8
    self.Root.Name = 'MultiplayerMenu'

    local window, body = Controls.CreateWindow('Multiplayer', 628, 388)
    self.Window = window
    self.Window.Parent = self.Root
    self.Dialogs = Dialogs.new(self.Root)

    local tabs = Controls.CreateRow(body)
    self.JoinTab = Controls.CreateButton(tabs, 'MPJoinGame', function() self:SelectTab(false) end)
    self.HostTab = Controls.CreateButton(tabs, 'MPHostGame', function() self:SelectTab(true) end)

    local panel = Controls.Grow(UI.Morrowind.Box.new())
    panel.Parent = body
    self.Page = UI.Frame.new()
    self.Page.Size = UI.LayoutVector.new(1, 0, 1, 0)
    self.Page.Padding = UI.Insets.new(12, 12, 12, 12)
    self.Page.Parent = panel

    self.Join = Join.new(self.Page, self)

    local footer = Controls.CreateRow(body)
    Controls.CreateButton(footer, 'MPBack', function() self:Back() end)
    self.Error = Controls.CreateLabel(footer, '', 0)
    self.Error.FlexGrow = 1
    self.Error.TextAlignH = Numidium.Enum.Alignment.Center
    self.Submit = Controls.CreateButton(footer, 'MPJoin', function() self:SubmitForm() end)

    self:SelectTab(false)
    return self
end

function Menu:SelectTab(hosting)
    if self.Hosting == hosting then
        return
    end

    self.Hosting = hosting
    self.JoinTab.SetSelected(not hosting)
    self.HostTab.SetSelected(hosting)
    self.Error.Text = ''
    self.Join:MaskInvite()
    self.Join.Root.Visible = not hosting

    if hosting and not self.Host then
        self.Host = Host.new(self.Page, self)
    end

    if self.Host then
        self.Host.Root.Visible = hosting
    end

    if hosting then
        self.Host:Select(self.Host.Selected)
        self.Host.New.Root:Focus()
    else
        self.Submit.SetEnabled(true)
        self.Submit.Label.Text = Localize('MPJoin')
        self.Join.Address:Focus()
    end
end

function Menu:Invalid(key, field)
    self.Error.Text = Localize(key)
    field:Focus()
end

function Menu:SubmitForm()
    if self.Hosting then
        self.Host:Submit()
    else
        self.Join:Submit()
    end
end

function Menu:ShowFiles(restore)
    self.Dialogs:Files(restore)
end

function Menu:Busy(status)
    local title = if self.Hosting then 'MPStarting' else 'MPJoining'

    local destination = if self.Hosting then self.Host.Caption.Text else self.Join.Address.Text

    if self.Hosting and not self.Host.Selected then
        destination = self.Host.Name.Text
    end

    self.Dialogs:Progress(title, destination, Localize(status), function() self.Controller:Cancel() end)
end

function Menu:ChooseCharacter()
    self.Dialogs:Close()
    self.Window.Visible = false
    self.Picker = Characters.new(self)
end

function Menu:ReturnToForm()
    self.Dialogs:Close()

    if self.Picker then
        self.Picker.Root:Destroy()
        self.Picker = nil
    end

    if self.Hosting then
        self.Host:RefreshWorlds()
    end

    self.Window.Visible = true
    self.Root.Visible = true
    self.Submit.Root:Focus()
end

function Menu:Failed(code, lost)
    self:ReturnToForm()
    local title = if lost then 'MPLost' else 'MPFailed'
    local message = Localize('MP' .. code)

    if code == 'InvalidInvite' or code == 'Stopped' then
        self.Join.Invite.Text = ''
        self.Dialogs:Confirm(title, message, nil, nil, 'MPBack', function() self.Join.Invite:Focus() end)
    elseif code == 'ContentMismatch' then
        self.Dialogs:Confirm(title, message, 'MPFiles', function() self:ShowFiles(self.Submit.Root) end, 'MPBack')
    elseif lost and not self.Hosting then
        self.Dialogs:Confirm(title, message, 'MPReconnect', function() self.Controller:Reconnect() end, 'MPBack')
    else
        self.Dialogs:Confirm(title, message, nil, nil, 'MPBack')
    end
end

function Menu:Back()
    if Compatibility.Cancel() or self.Controller.State == 'Cancelling' or self.Dialogs:Back() then
        return
    end

    if self.Picker then
        self.Picker:Back()
    elseif not (self.Host and self.Host.Dropdowns.Close(true)) then
        self.Controller:Close()
    end
end

function Menu:Destroy()
    self.Dialogs:Close()
    self.Root:Destroy()
end

return table.freeze(Menu)
