local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local NetworkService = Numidium.Services.NetworkService
local Localize = Numidium.Services.L10NService.GetContext('LuaV2Title')
local Layout = require('scripts.numidium-v2.ui.layout')
local Controls = require('scripts.numidium-v2.morrowind.ui.multiplayer.controls')

local Host = {}
Host.__index = Host

function Host.new(parent, menu)
    local self = setmetatable({}, Host)
    self.Menu = menu
    self.Root = Layout.Column(parent, 6)
    self.Items = {}

    local columns = Controls.Grow(Layout.Row(self.Root, 14))
    local worlds = Controls.Grow(Layout.Column(columns, 4))
    Controls.CreateLabel(worlds, Localize('World'))

    local details = Layout.Column(columns, 4)
    details.Size = LayoutVector.new(0.5, 0, 1, 0)

    self.Caption = Controls.CreateLabel(details, Localize('MPWorldName'))
    self.Name = Controls.CreateField(details, 'WorldName', '', 1)
    self.Name.Size = LayoutVector.new(1, 0, 0, 24)
    self.Area = Controls.CreateLabel(details, '')
    self.Content = Controls.CreateLabel(details, '')
    self.LastPlayed = Controls.CreateLabel(details, '')
    self.View = Controls.CreateButton(details, 'MPFiles', function() menu:ShowFiles(self.View.Root) end)
    self.PortableCharacters = false
    self.Portable = Controls.CreateButton(details, 'MPPortableOff', function()
        self.PortableCharacters = not self.PortableCharacters
        self.Portable.Label.Text = Localize(if self.PortableCharacters then 'MPPortableOn' else 'MPPortableOff')
    end)

    Controls.OnSubmit(self.Name, function() self:Submit() end)

    self.Worlds = worlds
    self:RefreshWorlds()
    self:CreateEndpoint()

    return self
end

function Host:RefreshWorlds()
    if self.List then
        self.List:Destroy()
        self.Items = {}
    end

    self.List = Controls.Grow(UI.Flex.new())
    self.List.FlexDirection = Numidium.Enum.FlexDirection.Column
    self.List.FlexAlignItems = Numidium.Enum.Alignment.Stretch
    self.List.Parent = self.Worlds

    local catalogue = NetworkService:GetWorlds()
    local column, scroll = Controls.CreateList(self.List, #catalogue + 1)
    local selected

    self.New = Controls.CreateItem(column, scroll, 'NewWorld', Localize('MPNewWorld'))
    self.New.Activated:Connect(function() self:Select(nil) end)

    for _, world in catalogue do
        local suffix = if world.IsPrivate then Localize('MPPrivate') else nil
        local item = Controls.CreateItem(column, scroll, 'World_' .. world.Id, world.Name, suffix)
        self.Items[world.Id] = item

        item.Activated:Connect(function() self:Select(world) end)

        if self.Selected and world.Id == self.Selected.Id then
            selected = world
        end
    end

    self:Select(selected)
end

function Host:CreateEndpoint()
    local endpoint = Controls.CreateRow(self.Root)
    Controls.CreateLabel(endpoint, Localize('MPListen'), 86)

    local choices = {{Name = 'LocalOnly', Value = '127.0.0.1', Label = Localize('MPLocalOnly')}}

    for _, address in NetworkService:GetListenAddresses() do
        table.insert(choices, {Name = 'Address_' .. address, Value = address, Label = address})
    end

    table.insert(choices, {Name = 'AllIPv4', Value = '0.0.0.0', Label = Localize('MPAll')})
    table.insert(choices, {Name = 'Custom', Value = '', Label = Localize('MPCustom')})

    self.Dropdowns = UI.Morrowind.Dropdown.new(self.Menu.Window)
    self.Picker = self.Dropdowns.Add({
        Name = 'ListenAddress', Parent = endpoint, Choices = choices,
        Size = LayoutVector.new(0, 0, 0, 24),
        Select = function(value) self:ChooseAddress(value) end,
    })
    self.Picker.Root.FlexGrow = 1
    Controls.CreateLabel(endpoint, Localize('MPPort'), 38)
    self.Port = Controls.CreateField(endpoint, 'HostPort', '25565', 74)
    Controls.OnSubmit(self.Port, function() self:Submit() end)

    self.Manual = Controls.CreateField(self.Root, 'CustomAddress', '', 1)
    self.Manual.Size = LayoutVector.new(1, 0, 0, 24)
    self.Hint = Controls.CreateLabel(self.Root, '')
    self:ChooseAddress('127.0.0.1')
end

function Host:ChooseAddress(value)
    self.Address = value
    self.Picker.SetValue(value)
    self.Manual.Visible = value == ''
    self.Hint.Visible = value ~= ''
    self.Hint.Text = Localize(if value == '127.0.0.1' then 'MPLocalHint' else 'MPRemoteHint')
end

function Host:Select(world)
    self.Selected = world
    self.New.SetSelected(world == nil)

    for id, item in self.Items do
        item.SetSelected(world ~= nil and world.Id == id)
    end

    local files = if world then world.Files else Numidium.Services.ContentService.GetFiles()
    local cell = if world then world.StartingCell else self.Menu.Controller.StartingCell

    self.Name.Visible = world == nil
    self.Caption.Text = if world then world.Name else Localize('MPWorldName')
    self.Area.Text = if cell == self.Menu.Controller.StartingCell then Localize('MPStart') else cell
    self.Content.Text = files[1] or ''
    self.LastPlayed.Text = if world and world.LastPlayedText then Localize('MPLast') .. '  ' .. world.LastPlayedText else ''
    self.LastPlayed.Visible = world ~= nil

    local status = if world then world.Status else ''

    self.Menu.Error.Text = if status == '' then '' else Localize('MP' .. status)
    self.Menu.Submit.SetEnabled(status == '')
    self.Menu.Submit.Label.Text = Localize(if world and world.IsPrivate then 'MPHostCopy' else 'MPHost')
end

function Host:Submit()
    local port = Controls.Port(self.Port)
    local address = if self.Address == '' then self.Manual.Text else self.Address
    local world = self.Selected

    if not port then
        self.Menu:Invalid('MPInvalidPort', self.Port)
        return
    end

    if not NetworkService:IsValidAddress(address, true) then
        self.Menu:Invalid('MPInvalidAddress', self.Manual)
        return
    end

    if not world and not Controls.ValidName(self.Name.Text) then
        self.Menu:Invalid('MPInvalidName', self.Name)
        return
    end

    if world and world.Status ~= '' then
        return
    end

    if world and world.IsPrivate then
        local copyName = world.Name .. Localize('MPCopySuffix')

        self.Menu.Dialogs:Name('MPHostCopy', 'MPCopyHint', 'MPWorldName', 'MPCreateHost',
            function(name) self.Menu.Controller:Host(address, port, world, name, self.PortableCharacters) end, if #copyName <= 64 then copyName else '')
    else
        self.Menu.Controller:Host(address, port, world, self.Name.Text, self.PortableCharacters)
    end
end

return table.freeze(Host)
