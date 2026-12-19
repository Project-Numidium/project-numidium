local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Layout = require('scripts.numidium-v2.ui.layout')
local L10NService = Numidium.Services.L10NService
local LocalizeInterface = L10NService.GetContext('Interface')

local ClassTooltip = require('scripts.numidium-v2.morrowind.ui.class.tooltip')

local Picker = {}
Picker.__index = Picker

function Picker.new(name, width, height, background)
    local self = setmetatable({}, Picker)
    self.Modal = MorrowindUI.MessageModal.new(UI.Root, {
        Width = width,
        Height = height,
        DimBackground = false,
        Background = background,
        ZIndex = if background then 60 else 58,
    })
    self.Modal.Root.Name = name

    if background then
        self.Modal.Root:FindFirstDescendantByName('Background').Opacity = 1
    end

    self.Body = Layout.Column(self.Modal.Content, 0, UI.Insets.new(8, 8, 8, 8))
    return self
end

function Picker:Destroy()
    self.Modal.Close()
    self.Modal.Root:Destroy()
end

function Picker.CreateArtwork(parent, size, name)
    local frame = MorrowindUI.Box.new(parent, size)
    local image = UI.ImageLabel.new()
    image.Name = name or 'ClassImage'
    image.Size = LayoutVector.new(1, 0, 1, 0)
    image.Parent = Layout.Cell(frame, UI.Insets.new(2, 2, 2, 2))

    return image, frame
end

function Picker.GetArtworkPath(id)
    local art = 'textures/levelup/' .. id .. '.dds'

    if Numidium.Services.VFSService.FileExists(art) then
        return art
    end

    return 'textures/levelup/warrior.dds'
end

function Picker.CreateButton(parent, caption, width, onActivate)
    local button = MorrowindUI.Button.new({FitWidthToContent = true})
    button.Label.Text = caption
    button.Root.MinWidth = width
    button.Root.Size = LayoutVector.new(0, 0, 0, 24)
    button.Root.Parent = parent

    if onActivate then
        button.Activated:Connect(onActivate)
    else
        button.SetEnabled(false)
    end

    return button
end

function Picker.CreateLabel(parent, caption, centered)
    local label = MorrowindUI.Label.new(parent, caption, LayoutVector.new(1, 0, 0, 18))
    label.TextColor = Numidium.Colors:FromHex('#dfc99f')
    label.TextAlignH = if centered then Alignment.Center else Alignment.Start
    label.TextAlignV = Alignment.Center

    return label
end

function Picker.CreateItem(parent, caption, centered, onActivate)
    local item = MorrowindUI.ListItem.new()
    item.Label.Text = caption
    item.Label.TextAlignH = if centered then Alignment.Center else Alignment.Start
    item.Root.Size = LayoutVector.new(1, 0, 0, 18)
    item.Root.Parent = parent

    item.Activated:Connect(onActivate)
    return item
end

function Picker:BindTooltip(widget, entries, index)
    self.ClassTooltip = self.ClassTooltip or ClassTooltip.new(self.Modal.Root)
    self.ClassTooltip:Bind(widget, entries, index)
end

function Picker:BindHelp(widget, key)
    local text = L10NService:GetGameString(key, '')

    if text ~= '' then
        self:BindTooltip(widget, {{Help = text}}, 1)
    end
end

function Picker:HideTooltip()
    if self.ClassTooltip then
        self.ClassTooltip:Hide()
    end
end

function Picker:CreateTitle(title)
    local label = Picker.CreateLabel(self.Body, title, true)
    label.Size = LayoutVector.new(1, 0, 0, 30)
end

function Picker:CreateFooter()
    local footer = Layout.Row(self.Body, 6)
    footer.Size = LayoutVector.new(1, 0, 0, 24)
    footer.FlexJustifyContent = Numidium.Enum.Justification.End

    return footer
end

function Picker:ShowChoices(title, groups, onSelect, onCancel, restoreFocus)
    self:CreateTitle(title)

    local row = Layout.Row(self.Body, 8, UI.Insets.new(8, 0, 0, 0))
    row.Size = LayoutVector.new(1, 0, 0, 0)
    row.FlexGrow = 1

    local first
    for _, group in ipairs(groups) do
        local column = Layout.Column(row)
        column.Size = LayoutVector.new(0, 0, 1, 0)
        column.FlexGrow = 1

        if group.Title then
            Picker.CreateLabel(column, group.Title)
        end

        for index, choice in ipairs(group.Items) do
            local button = Picker.CreateItem(column, choice.Name, #groups == 1, function()
                onSelect(choice)
            end)

            button.Root.Name = choice.Id
            self:BindTooltip(button.Root, group.Items, index)
            first = first or button.Root
        end
    end

    local cancel = Picker.CreateButton(self:CreateFooter(), LocalizeInterface('Cancel'), 70, onCancel)
    self.Modal.Open(first or cancel.Root, restoreFocus)
end

function Picker:ShowDescription(text, onAccept, restoreFocus)
    self.Body.FlexGap = 8

    local editor = UI.TextBox.new()
    editor.Name = 'ClassDescription'
    editor.MultiLine = true
    editor.Text = text
    editor.Size = LayoutVector.new(1, 0, 0, 0)
    editor.FlexGrow = 1
    editor.Parent = self.Body

    self.Editor = editor
    local enter = L10NService:GetGameString('sInputMenu1', 'Enter')
    self.AcceptButton = Picker.CreateButton(self:CreateFooter(), enter, 64, function()
        if #editor.Text <= 512 then
            onAccept(editor.Text)
        else
            editor:Focus()
        end
    end)

    self.Modal.Open(editor, restoreFocus)
end

return table.freeze(Picker)
