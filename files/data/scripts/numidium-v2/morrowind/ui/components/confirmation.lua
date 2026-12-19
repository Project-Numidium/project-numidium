local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local LocalizeInterface = Numidium.Services.L10NService.GetContext('Interface')
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.numidium-v2.ui.layout')
local GridTrack = UI.GridTrack
local center = Numidium.Enum.Alignment.Center

local Confirmation = {}
Confirmation.__index = Confirmation

function Confirmation.new(parent, content, cancelDrag)
    local self = setmetatable({}, Confirmation)
    self.CancelDrag = cancelDrag

    self.Modal = MorrowindUI.MessageModal.new(parent, {Width = 440, Height = 112, Background = content})
    self.Modal.Root.Name = 'Confirmation'

    local body = Layout.Grid(self.Modal.Content,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(60), GridTrack.Fraction(1), GridTrack.Pixels(24)},
        UI.Insets.new(8, 4, 8, 6))

    self.Message = MorrowindUI.Label.new()
    self.Message.Name = 'ConfirmationText'
    self.Message.Size = LayoutVector.new(1, 0, 1, 0)
    self.Message.TextWrapped = true
    self.Message.Parent = body
    self.Message.TextAlignH, self.Message.TextAlignV = center, center

    local actions = Layout.Row(body, 12)
    actions.GridRow = 3
    actions.FlexJustifyContent = Numidium.Enum.Justification.Center

    self.Yes = Confirmation.CreateButton(actions, 'ConfirmSaveAction', LocalizeInterface('Yes'))
    self.No = Confirmation.CreateButton(actions, 'CancelSaveAction', LocalizeInterface('No'))
    self.Dismiss = Confirmation.CreateButton(actions, 'DismissSaveError', LocalizeInterface('OK'))

    self.Yes.Activated:Connect(function() self:OnAccept() end)
    self.No.Activated:Connect(function() self:Close() end)
    self.Dismiss.Activated:Connect(function() self:Close() end)

    return self
end

function Confirmation.CreateButton(parent, name, caption)
    local button = MorrowindUI.Button.new()
    button.Root.Name = name
    button.Root.Size = LayoutVector.new(0, 70, 0, 24)
    button.Root.Parent = parent
    button.Label.Text = caption

    return button
end

function Confirmation:Open(caption, action, returnFocus)
    if self.CancelDrag then
        self.CancelDrag()
    end

    self.OnYes = action
    self.Message.Text = caption
    self.Yes.Root.Visible = action ~= nil
    self.No.Root.Visible = action ~= nil
    self.Dismiss.Root.Visible = action == nil

    local initialFocus = if action then self.No.Root else self.Dismiss.Root
    self.Modal.Open(initialFocus, returnFocus)
end

function Confirmation:OnAccept()
    local callback = self.OnYes

    if self:Close() and callback then
        callback()
    end
end

function Confirmation:Close()
    self.OnYes = nil
    return self.Modal.Close()
end

function Confirmation:IsOpen()
    return self.Modal.Root.Visible
end

return table.freeze(Confirmation)
