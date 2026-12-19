local Services = Numidium.Services
local Layout = require('scripts.numidium-v2.ui.layout')
local Controls = require('scripts.numidium-v2.morrowind.ui.multiplayer.controls')
local Localize = Services.L10NService.GetContext('LuaV2Title')

local Join = {}
Join.__index = Join

function Join.new(parent, menu)
    local self = setmetatable({}, Join)
    self.Menu = menu
    self.Root = Layout.Column(parent, 24)
    self.Root.FlexJustifyContent = Numidium.Enum.Justification.Center

    local endpoint = Controls.CreateRow(self.Root)
    Controls.CreateLabel(endpoint, Localize('MPAddress'), 92)
    self.Address = Controls.CreateField(endpoint, 'ServerAddress', '')
    Controls.CreateLabel(endpoint, Localize('MPPort'), 38)
    self.Port = Controls.CreateField(endpoint, 'JoinPort', '25565', 74)

    local secret = Controls.CreateRow(self.Root)
    Controls.CreateLabel(secret, Localize('MPInvite'), 92)
    self.Invite = Controls.CreateField(secret, 'InviteCode', '')
    self.Invite.Masked = true
    self.Toggle = Controls.CreateButton(secret, 'MPShow', function() self:ToggleInvite() end)

    local files = Controls.CreateRow(self.Root)
    Controls.CreateLabel(files, Localize('MPContent'), 125)

    local content = Services.ContentService.GetFiles()
    local summary = Controls.CreateLabel(files, content[1] or '', 0)
    summary.FlexGrow = 1

    self.View = Controls.CreateButton(files, 'MPFiles', function() menu:ShowFiles(self.View.Root) end)
    self.Invite.SelectionLost:Connect(function() self:MaskInvite() end)
    self.Toggle.Root.SelectionLost:Connect(function() self:MaskInvite() end)

    for _, field in {self.Address, self.Port, self.Invite} do
        Controls.OnSubmit(field, function() self:Submit() end)
    end

    return self
end

function Join:MaskInvite()
    self.Invite.Masked = true
    self.Toggle.Label.Text = Localize('MPShow')
end

function Join:ToggleInvite()
    if self.Invite.Masked then
        self.Invite.Masked = false
        self.Toggle.Label.Text = Localize('MPHide')
    else
        self:MaskInvite()
    end
end

function Join:Submit()
    local address = self.Address.Text:match('^%s*(.-)%s*$')
    local code = self.Invite.Text:match('^%s*(.-)%s*$'):lower()

    if not Services.NetworkService:IsValidAddress(address) then
        return self.Menu:Invalid('MPInvalidAddress', self.Address)
    end

    local port = Controls.Port(self.Port)

    if not port then
        return self.Menu:Invalid('MPInvalidPort', self.Port)
    end

    local localHost = address == 'localhost' or address == '127.0.0.1' or address == '::1'

    if not (localHost and code == '') and (#code ~= 96 or not code:match('^%x+$')) then
        return self.Menu:Invalid('MPInvalidInvite', self.Invite)
    end

    self:MaskInvite()
    self.Menu.Controller:Join(address, port, code)
end

return table.freeze(Join)
