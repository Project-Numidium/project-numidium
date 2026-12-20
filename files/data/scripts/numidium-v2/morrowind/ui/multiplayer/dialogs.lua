local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Localize = Numidium.Services.L10NService.GetContext('LuaV2Title')
local Layout = require('scripts.numidium-v2.ui.layout')
local Controls = require('scripts.numidium-v2.morrowind.ui.multiplayer.controls')

local Dialogs = {}
Dialogs.__index = Dialogs

function Dialogs.new(parent)
    return setmetatable({Parent = parent}, Dialogs)
end

function Dialogs:Close()
    if self.Modal then
        self.Modal.Close()
        self.Modal.Root:Destroy()
        self.Modal = nil
    end

    self.OnCancel = nil
    self.NameField = nil
    self.Accept = nil
    self.Error = nil
end

function Dialogs:Back()
    if not self.Modal then
        return false
    end

    local onCancel = self.OnCancel
    self:Close()

    if onCancel then
        onCancel()
    end

    return true
end

function Dialogs:Create(title, height)
    self:Close()
    self.Modal = UI.Morrowind.MessageModal.new(self.Parent, {Width = 446, Height = height, ZIndex = 20})

    local body = Layout.Column(self.Modal.Content, 8, UI.Insets.new(12, 8, 12, 10))
    local heading = Controls.CreateLabel(body, Localize(title))
    heading.TextAlignH = Numidium.Enum.Alignment.Center
    heading.TextColor = UI.Morrowind.Constants.TextColor

    return body
end

function Dialogs:Actions(body)
    local actions = Controls.CreateRow(body)
    actions.FlexJustifyContent = Numidium.Enum.Justification.Center

    return actions
end

function Dialogs:Confirm(title, message, action, confirm, cancel, back)
    local body = self:Create(title, 150)
    local text = Controls.CreateLabel(body, message)
    text.TextWrapped = true
    text.TextAlignH = Numidium.Enum.Alignment.Center
    text.FlexGrow = 1

    local actions = self:Actions(body)
    local cancelButton = Controls.CreateButton(actions, cancel or 'MPCancel', function() self:Back() end)
    self.OnCancel = back

    if action then
        self.Accept = Controls.CreateButton(actions, action, function()
            self:Close()
            confirm()
        end)
    end

    self.Modal.Open(cancelButton.Root)
end

function Dialogs:Name(title, hint, label, action, accept, initial)
    local body = self:Create(title, 204)
    local row = Controls.CreateRow(body)

    Controls.CreateLabel(row, Localize(label), 102)
    self.NameField = Controls.CreateField(row, 'NameEntry', initial or '')

    local description = Controls.CreateLabel(body, Localize(hint))
    description.Name = hint
    description.TextWrapped = true
    description.TextAlignH = Numidium.Enum.Alignment.Center
    description.FlexGrow = 1

    self.Error = Controls.CreateLabel(body, '')

    local actions = self:Actions(body)
    Controls.CreateButton(actions, 'MPCancel', function() self:Back() end)
    self.Accept = Controls.CreateButton(actions, action, function() self:AcceptName(accept) end)
    Controls.OnSubmit(self.NameField, function() self:AcceptName(accept) end)
    self.Modal.Open(self.NameField)
end

function Dialogs:AcceptName(accept)
    local name = self.NameField.Text

    if not Controls.ValidName(name) then
        self.Error.Text = Localize('MPInvalidName')
        self.NameField:Focus()
        return
    end

    self:Close()
    accept(name)
end

function Dialogs:Files(restore)
    local body = self:Create('MPContent', 336)
    local files = Numidium.Services.ContentService.GetFiles()
    local list = Controls.CreateList(body, #files)

    for index, name in files do
        local row = Controls.CreateLabel(list, tostring(index) .. '    ' .. name)
        row.Size = LayoutVector.new(1, 0, 0, UI.Morrowind.ListItem.GetHeight())
    end

    Controls.CreateLabel(body, Localize('MPLauncher'))
    local back = Controls.CreateButton(self:Actions(body), 'MPBack', function() self:Close() end)
    self.Modal.Open(back.Root, restore)
end

function Dialogs:Progress(title, destination, status, cancel)
    local body = self:Create(title, 170)
    local address = Controls.CreateLabel(body, destination)
    address.TextAlignH = Numidium.Enum.Alignment.Center

    local text = Controls.CreateLabel(body, status)
    text.TextAlignH = Numidium.Enum.Alignment.Center

    local box = UI.Morrowind.Box.new(body, LayoutVector.new(1, 0, 0, 10))
    local track = Layout.Row(box, 0, UI.Insets.new(3, 3, 3, 3))
    local space = UI.Frame.new()
    space.Parent = track

    local bar = UI.ImageLabel.new()
    bar.Source = 'white'
    bar.ColorTint = UI.Morrowind.Constants.ProgressBarColor
    bar.Size = LayoutVector.new(.25, 0, 1, 0)
    bar.Parent = track

    local button = Controls.CreateButton(self:Actions(body), 'MPCancel', function() self:Back() end)
    self.OnCancel = cancel
    self.Modal.Open(button.Root)

    local phase = 0
    Numidium.Services.RunService.PreRender:Connect(function(dt)
        phase += dt * 3
        space.Size = LayoutVector.new(.375 * (1 - math.cos(phase)), 0, 1, 0)
    end, bar)
end

return table.freeze(Dialogs)
