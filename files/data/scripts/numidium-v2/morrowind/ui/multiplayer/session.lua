local UI = Numidium.UI
local Services = Numidium.Services
local Network = Services.NetworkService
local Menu = Services.MenuService
local Localize = Services.L10NService.GetContext('LuaV2Title')
local Controls = require('scripts.numidium-v2.morrowind.ui.multiplayer.controls')
local Dialogs = require('scripts.numidium-v2.morrowind.ui.multiplayer.dialogs')

local Session = {}
Session.__index = Session

function Session.new(parent, resume)
    local self = setmetatable({}, Session)
    self.Parent = parent
    self.OnResume = resume
    self.Dialogs = Dialogs.new(parent)
    self.Elapsed = 0

    return self
end

function Session:Open(confirmLeave, quit)
    if self.Root then
        return
    end

    local info = Network:GetSessionInfo()

    if not info then
        return
    end

    self.Host = info.IsHost

    local root, body = Controls.CreateWindow('MPSession', 570, 370)
    self.Root = root
    self.Root.Parent = self.Parent

    local heading = Controls.CreateRow(body)
    local name = Controls.CreateLabel(heading, info.Name, 0)
    name.FlexGrow = 1

    if info.IsHost then
        Controls.CreateLabel(heading, Localize('MPHosting'), 85)
    end

    self:CreateEndpoint(body, info)

    if info.IsHost then
        self:CreateInvitation(body)
    end

    Controls.CreateLabel(body, Localize('MPPlayers'))
    self.PlayerArea = Controls.Grow(UI.Frame.new())
    self.PlayerArea.Parent = body
    self:UpdatePlayers(info.Players)

    local footer = Controls.CreateRow(body)
    local leave = if self.Host then 'MPEnd' else 'MPLeave'
    self.Leave = Controls.CreateButton(footer, leave, function() self:ConfirmLeave(false) end)
    Controls.Spacer(footer)
    local resume = Controls.CreateButton(footer, 'ReturnGame', function() self:Resume() end)
    resume.Root:Focus()

    if confirmLeave then
        self:ConfirmLeave(quit)
    end
end

function Session:CreateEndpoint(body, info)
    local row = Controls.CreateRow(body)
    Controls.CreateLabel(row, Localize('MPAddress'), 95)

    local addresses = {}
    local ipv4 = info.Address == '0.0.0.0'

    if ipv4 or info.Address == '::' then
        for _, address in Network:GetListenAddresses() do
            local isIPv4 = not address:find(':', 1, true)

            if isIPv4 == ipv4 then
                table.insert(addresses, {Name = 'Endpoint_' .. address, Value = address, Label = address})
            end
        end
    else
        table.insert(addresses, {Value = info.Address})
    end

    if #addresses > 1 then
        self.Dropdowns = UI.Morrowind.Dropdown.new(self.Root)
        local picker
        picker = self.Dropdowns.Add({
            Name = 'ShareAddress', Parent = row, Choices = addresses,
            Size = UI.LayoutVector.new(0, 0, 0, 24),
            Select = function(value) picker.SetValue(value) end,
        })
        picker.Root.FlexGrow = 1
        picker.SetValue(addresses[1].Value)
    else
        local address = if addresses[1] then addresses[1].Value else Localize('MPNoAddress')
        local host = Controls.CreateLabel(row, address, 0)
        host.FlexGrow = 1
    end

    Controls.CreateLabel(row, Localize('MPPort') .. '  ' .. info.Port, 110)
end

function Session:CreateInvitation(body)
    local code = Network:GetInviteCode()

    if not code then
        Controls.CreateLabel(body, Localize('MPLocalHint'))
        return
    end

    local row = Controls.CreateRow(body)
    Controls.CreateLabel(row, Localize('MPInvite'), 95)
    self.Code = Controls.CreateField(row, 'SessionInvite', code)
    self.Code.Masked = true

    self.Code.TextChanged:Connect(function()
        if self.Code and self.Code.Text ~= code then
            self.Code.Text = code
        end
    end)
    self.Toggle = Controls.CreateButton(row, 'MPShow', function() self:ToggleInvite() end)
    self.Copy = Controls.CreateButton(row, 'MPCopy', function() self:CopyInvite() end)
end

function Session:ToggleInvite()
    self.Code.Masked = not self.Code.Masked
    self.Toggle.Label.Text = Localize(if self.Code.Masked then 'MPShow' else 'MPHide')
end

function Session:CopyInvite()
    if Network:CopyInviteCode() then
        self.Copy.Label.Text = Localize('MPCopied')
        self.ResetCopy = 2
    else
        self.Code.Masked = false
        self.Toggle.Label.Text = Localize('MPHide')
        self.Code:Focus()
    end
end

function Session:UpdatePlayers(players)
    local names = {}

    for index, player in players do
        local suffix = if player.IsHost then Localize('MPHost') else ''

        if player.IsLocal then
            suffix ..= '  ' .. Localize('MPYou')
        end

        names[index] = {Name = player.Name, Suffix = suffix}
    end

    if self.Players and #names == #self.Players then
        local changed = false

        for index, player in names do
            local previous = self.Players[index]

            if player.Name ~= previous.Name or player.Suffix ~= previous.Suffix then
                changed = true
                break
            end
        end

        if not changed then
            return
        end
    end

    self.Players = names

    if self.List then
        self.List:Destroy()
    end

    local container = UI.Flex.new()
    container.Size = UI.LayoutVector.new(1, 0, 1, 0)
    container.FlexDirection = Numidium.Enum.FlexDirection.Column
    container.FlexAlignItems = Numidium.Enum.Alignment.Stretch
    container.Parent = self.PlayerArea
    self.List = container

    local column = Controls.CreateList(container, #names)

    for _, player in names do
        local row = Controls.CreateRow(column, UI.Morrowind.ListItem.GetHeight())
        local label = Controls.CreateLabel(row, player.Name, 0)
        label.FlexGrow = 1
        Controls.CreateLabel(row, player.Suffix, 120)
    end
end

function Session:Update(dt)
    if not self.Root then
        return
    end

    if not Network:IsConnected() then
        self:Close()
        return
    end

    if self.ResetCopy then
        self.ResetCopy -= dt

        if self.ResetCopy <= 0 then
            self.Copy.Label.Text = Localize('MPCopy')
            self.ResetCopy = nil
        end
    end

    self.Elapsed += dt

    if self.Elapsed >= .5 then
        self.Elapsed = 0
        self:UpdatePlayers(Network:GetSessionInfo().Players)
    end
end

function Session:ConfirmLeave(quit)
    local title = if self.Host then 'MPEnd' else 'MPLeave'
    local message = if self.Host then 'MPEndHint' else 'MPLeaveHint'
    local action = if self.Host then 'MPSaveEnd' else 'MPLeave'

    if quit then
        title = 'Exit'
        action = if self.Host then 'MPSaveQuit' else 'Exit'
    end

    self.Dialogs:Confirm(title, Localize(message), action, function() self:LeaveGame(quit) end)
end

function Session:LeaveGame(quit)
    if self.Host then
        local success = pcall(Network.SaveAndEnd, Network)

        if not success then
            self.Dialogs:Confirm('MPEnd', Localize('MPSaveError'), 'MPRetry', function() self:LeaveGame(quit) end)
            return
        end
    else
        Network:Disconnect()
    end

    self:Close()

    if quit then
        Menu.Quit()
    end
end

function Session:Back()
    if not self.Root or self.Dialogs:Back() or (self.Dropdowns and self.Dropdowns.Close(true)) then
        return
    end

    self:Close()
end

function Session:Resume()
    self.OnResume()
end

function Session:Close()
    self.Dialogs:Close()
    self.Root:Destroy()
    self.Root = nil
    self.Dropdowns = nil
    self.Code = nil
    self.List = nil
    self.Players = nil
    self.ResetCopy = nil
end

return table.freeze(Session)
