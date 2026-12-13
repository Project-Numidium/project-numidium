local Box = require('scripts.omw-v2.ui.morrowind.box')
local DropdownButton = require('scripts.omw-v2.ui.morrowind.dropdown_button')
local ScrollPanel = require('scripts.omw-v2.ui.morrowind.scroll_panel')
local ListItem = require('scripts.omw-v2.ui.morrowind.list_item')

local UI = OpenMW.UI
local Services = OpenMW.Services
local LayoutVector = UI.LayoutVector
local Fill = LayoutVector.new(1, 0, 1, 0)
local Layout = require('scripts.omw-v2.ui.layout')
local BorderWidth, MaxHeight = 3, 200

local Picker = {}
Picker.__index = Picker

function Picker.new(Group, Options)
    local self = setmetatable({}, Picker)
    self.Group = Group
    self.Root = self.Group.Root
    self.RowHeight = self.Group.RowHeight
    local Name = Options.Name
    self.Choices = Options.Choices
    self.Trigger = DropdownButton.new()
    self.Trigger.Root.Name = Name
    self.Trigger.Root.Size = Options.Size
    if Options.Position then self.Trigger.Root.Position = Options.Position end
    self.Trigger.Root.Parent = Options.Parent or self.Root
    self.Trigger.SetEnabled(#self.Choices > 0)

    self.Popup = Box.new()
    self.Popup.Name = Name .. 'Choices'
    self.Popup.Overlay = true
    self.Popup.Visible = false
    self.Popup.ZIndex = 2
    self.Popup.Parent = self.Root
    local Background = UI.ImageLabel.new()
    Background.Source = 'black'
    local Inset = UI.Insets.new(BorderWidth, BorderWidth, BorderWidth, BorderWidth)
    local BackgroundLayer = UI.Frame.new()
    BackgroundLayer.Size, BackgroundLayer.Padding = Fill, Inset
    BackgroundLayer.Parent = self.Popup
    Background.Size = Fill
    Background.Parent = BackgroundLayer
    self.View = ScrollPanel.new({WheelStep = self.RowHeight})
    self.View.Root.ZIndex = 1
    local ViewLayer = UI.Frame.new()
    ViewLayer.Size, ViewLayer.Padding = Fill, Inset
    ViewLayer.ZIndex = 1
    ViewLayer.Parent = self.Popup
    self.View.Root.Parent = ViewLayer
    self.View.Content.Size = LayoutVector.new(1, 0, 0, #self.Choices * self.RowHeight)
    local Content = Layout.Column(self.View.Content)

    self.Buttons = {}

    for Index, Choice in self.Choices do
        local Button = ListItem.new()
        Button.Root.Name = Choice.Name
        Button.Root.Size = LayoutVector.new(1, 0, 0, self.RowHeight)
        Button.Root.Parent = Content
        Button.Label.Text = Choice.Label
        self.View.RevealOnFocus(Button.Root)
        Button.Activated:Connect(function()
            if not self.Popup.Visible then return end
            self.Group:ClosePicker(true)
            if Index ~= self.Selected then Options.Select(Choice.Value, self.Trigger.Root) end
        end)
        self.Buttons[Index] = Button
    end

    self.Trigger.Activated:Connect(function() self:OpenPicker() end)
    Services.RunService.PreRender:Connect(function()
        if self.Popup.Visible then self:ResizePopup() end
    end, self.Popup)
    return table.freeze({
        Root = self.Trigger.Root,
        Open = function() self:OpenPicker() end,
        SetValue = function(Value, Fallback) self:SetValue(Value, Fallback) end,
        SetEnabled = function(Enabled)
            self.Trigger.SetEnabled(Enabled and #self.Choices > 0)
        end,
    })
end

function Picker:SetValue(Value, Fallback)
    self.Selected = nil
    for Index, Choice in self.Choices do
        local IsSelected = Choice.Value == Value
        self.Buttons[Index].SetSelected(IsSelected)
        if IsSelected then self.Selected = Index end
    end
    self.Trigger.Label.Text = (self.Selected and self.Choices[self.Selected].Label) or Fallback or ''
end

function Picker:ResizePopup()
    local PageHeight = self.Root.AbsoluteSize.Y
    local TriggerTop = self.Trigger.Root.AbsolutePosition.Y - self.Root.AbsolutePosition.Y
    local TriggerLeft = self.Trigger.Root.AbsolutePosition.X - self.Root.AbsolutePosition.X
    local Below = TriggerTop + self.Trigger.Root.AbsoluteSize.Y
    local Desired = math.min(#self.Choices * self.RowHeight + 2 * BorderWidth, MaxHeight)
    local OpenBelow = PageHeight - Below >= Desired or PageHeight - Below >= TriggerTop
    local Height = math.max(0, math.min(Desired, if OpenBelow then PageHeight - Below else TriggerTop))
    self.Popup.Size = LayoutVector.new(0, self.Trigger.Root.AbsoluteSize.X, 0, Height)
    self.Popup.Position = LayoutVector.new(0, TriggerLeft, 0, if OpenBelow then Below else TriggerTop - Height)
end

function Picker:OpenPicker()
    if not self.Trigger.Root.Enabled or self.Group.Active == self then return end
    self.Group:ClosePicker(false)
    self.Group.Active = self
    self:ResizePopup()
    if self.Group.OnOpenChanged then self.Group.OnOpenChanged(true) end
    self.Group.DismissArea.Visible = true
    self.Popup.Visible = true
    local Index = self.Selected or 1
    self.View.SetPosition(0, 0)
    self.View.Reveal(self.Buttons[Index].Root)
    self.Buttons[Index].Root:Focus()
end

local Dropdown = {}
Dropdown.__index = Dropdown

function Dropdown.new(Root, OnOpenChanged)
    local self = setmetatable({}, Dropdown)
    self.Root = Root
    self.OnOpenChanged = OnOpenChanged
    self.RowHeight = ListItem.GetHeight()

    self.DismissArea = UI.Frame.new()
    self.DismissArea.Size = Fill
    self.DismissArea.Visible = false
    self.DismissArea.ZIndex = 1
    self.DismissArea.Parent = self.Root

    self.DismissArea.PointerDown:Connect(function(Event)
        if Event.ButtonName == 'Left' then self:ClosePicker(true) end
    end)
    self.DismissArea.TouchDown:Connect(function() self:ClosePicker(true) end)

    return table.freeze({
        Add = function(Options) return Picker.new(self, Options) end,
        Close = function(RestoreFocus) return self:ClosePicker(RestoreFocus) end,
    })
end

function Dropdown:ClosePicker(RestoreFocus)
    if not self.Active then return false end
    local Current = self.Active
    self.Active = nil
    Current.Popup.Visible = false
    self.DismissArea.Visible = false
    if self.OnOpenChanged then self.OnOpenChanged(false) end
    if RestoreFocus then Current.Trigger.Root:Focus() end
    return true
end

return table.freeze({new = Dropdown.new})
