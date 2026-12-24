local Box = require('scripts.numidium-v2.morrowind.ui.components.box')
local DropdownButton = require('scripts.numidium-v2.morrowind.ui.components.dropdown_button')
local ScrollPanel = require('scripts.numidium-v2.morrowind.ui.components.scroll_panel')
local ListItem = require('scripts.numidium-v2.morrowind.ui.components.list_item')

local UI = Numidium.UI
local Services = Numidium.Services
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)
local Layout = require('scripts.numidium-v2.ui.layout')
local borderWidth, maxHeight = 3, 200

local Picker = {}
Picker.__index = Picker

function Picker.new(group, options)
    local self = setmetatable({}, Picker)
    self.Group = group
    self.Root = self.Group.Root
    self.RowHeight = self.Group.RowHeight

    local name = options.Name
    self.Choices = options.Choices
    self.Select = options.Select

    self.Trigger = options.Trigger or DropdownButton.new()
    self.Trigger.Root.Name = name
    self.Trigger.Root.Size = options.Size

    if options.Position then
        self.Trigger.Root.Position = options.Position
    end

    self.Trigger.Root.Parent = options.Parent or self.Root

    self.Popup = Box.new()
    self.Popup.Name = name .. 'Choices'
    self.Popup.Overlay = true
    self.Popup.Visible = false
    self.Popup.ZIndex = 2
    self.Popup.Parent = self.Root

    local background = UI.ImageLabel.new()
    background.Source = 'black'

    local inset = UI.Insets.new(borderWidth, borderWidth, borderWidth, borderWidth)

    local backgroundLayer = UI.Frame.new()
    backgroundLayer.Size, backgroundLayer.Padding = fill, inset
    backgroundLayer.Parent = self.Popup

    background.Size = fill
    background.Parent = backgroundLayer

    self.View = ScrollPanel.new({WheelStep = self.RowHeight})
    self.View.Root.ZIndex = 1

    local viewLayer = UI.Frame.new()
    viewLayer.Size, viewLayer.Padding = fill, inset
    viewLayer.ZIndex = 1
    viewLayer.Parent = self.Popup

    self.View.Root.Parent = viewLayer
    self.Anchor = options.Anchor or self.Trigger.Root
    self:SetChoices(self.Choices)

    self.Trigger.Activated:Connect(function() self:OpenPicker() end)
    Services.RunService.PreRender:Connect(function()
        if self.Popup.Visible then
            self:ResizePopup()
        end
    end, self.Popup)

    return table.freeze({
        Root = self.Trigger.Root,
        Open = function() self:OpenPicker() end,
        SetChoices = function(choices) self:SetChoices(choices) end,
        SetValue = function(value, fallback) self:SetValue(value, fallback) end,
        SetEnabled = function(enabled)
            self.Trigger.SetEnabled(enabled and #self.Choices > 0)
        end,
    })
end

function Picker:SetChoices(choices)
    if self.Group.Active == self then
        self.Group:ClosePicker(false)
    end

    if self.Content then
        self.Content:Destroy()
    end

    self.Selected = nil
    self.Choices = choices
    self.Trigger.SetEnabled(#choices > 0)
    self.View.Content.Size = LayoutVector.new(1, 0, 0, #self.Choices * self.RowHeight)

    local content = Layout.Column(self.View.Content)

    self.Buttons = {}
    self.Content = content

    for index, choice in self.Choices do
        local button = ListItem.new()
        button.Root.Name = choice.Name
        button.Root.Size = LayoutVector.new(1, 0, 0, self.RowHeight)
        button.Root.Parent = content
        button.Label.Text = choice.Label

        self.View.RevealOnFocus(button.Root)

        button.Activated:Connect(function() self:OnChoiceActivated(index, choice) end)

        self.Buttons[index] = button
    end

    self.View.SetPosition(0, 0)
end

function Picker:OnChoiceActivated(index, choice)
    if not self.Popup.Visible then
        return
    end

    self.Group:ClosePicker(true)

    if index ~= self.Selected then
        self.Select(choice.Value, self.Trigger.Root)
    end
end

function Picker:SetValue(value, fallback)
    self.Selected = nil

    for index, choice in self.Choices do
        local isSelected = choice.Value == value
        self.Buttons[index].SetSelected(isSelected)

        if isSelected then
            self.Selected = index
        end
    end

    if self.Trigger.Label then
        self.Trigger.Label.Text = (self.Selected and self.Choices[self.Selected].Label) or fallback or ''
    end
end

function Picker:ResizePopup()
    local pageHeight = self.Root.AbsoluteSize.Y
    local triggerTop = self.Anchor.AbsolutePosition.Y - self.Root.AbsolutePosition.Y
    local triggerLeft = self.Anchor.AbsolutePosition.X - self.Root.AbsolutePosition.X
    local below = triggerTop + self.Anchor.AbsoluteSize.Y
    local desired = math.min(#self.Choices * self.RowHeight + 2 * borderWidth, maxHeight)
    local openBelow = pageHeight - below >= desired or pageHeight - below >= triggerTop

    local availableHeight = if openBelow then pageHeight - below else triggerTop

    local height = math.max(0, math.min(desired, availableHeight))
    local top = if openBelow then below else triggerTop - height

    self.Popup.Size = LayoutVector.new(0, self.Anchor.AbsoluteSize.X, 0, height)
    self.Popup.Position = LayoutVector.new(0, triggerLeft, 0, top)
end

function Picker:OpenPicker()
    if not self.Trigger.Root.Enabled or self.Group.Active == self then
        return
    end

    self.Group:ClosePicker(false)
    self.Group.Active = self
    self:ResizePopup()

    if self.Group.OnOpenChanged then
        self.Group.OnOpenChanged(true)
    end

    self.Group.DismissArea.Visible = true
    self.Popup.Visible = true

    local index = self.Selected or 1

    self.View.SetPosition(0, 0)
    self.View.Reveal(self.Buttons[index].Root)
    self.Buttons[index].Root:Focus()
end

local Dropdown = {}
Dropdown.__index = Dropdown

function Dropdown.new(root, onOpenChanged)
    local self = setmetatable({}, Dropdown)
    self.Root = root
    self.OnOpenChanged = onOpenChanged
    self.RowHeight = ListItem.GetHeight()

    self.DismissArea = UI.Frame.new()
    self.DismissArea.Size = fill
    self.DismissArea.Visible = false
    self.DismissArea.ZIndex = 1
    self.DismissArea.Parent = self.Root

    self.DismissArea.PointerDown:Connect(function(event)
        if event.ButtonName == 'Left' then
            self:ClosePicker(true)
        end
    end)
    self.DismissArea.TouchDown:Connect(function() self:ClosePicker(true) end)

    return table.freeze({
        Add = function(options) return Picker.new(self, options) end,
        Close = function(restoreFocus) return self:ClosePicker(restoreFocus) end,
    })
end

function Dropdown:ClosePicker(restoreFocus)
    if not self.Active then
        return false
    end

    local current = self.Active
    self.Active = nil
    current.Popup.Visible = false
    self.DismissArea.Visible = false

    if self.OnOpenChanged then
        self.OnOpenChanged(false)
    end

    if restoreFocus then
        current.Trigger.Root:Focus()
    end

    return true
end

return table.freeze({new = Dropdown.new})
