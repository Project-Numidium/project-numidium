local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local LocalizeInterface = OpenMW.Services.L10NService.GetContext('Interface')
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.omw-v2.ui.layout')
local GridTrack = UI.GridTrack
local center = OpenMW.Enum.Alignment.Center

local DialogControls = require('scripts.omw-v2.morrowind.ui.save_games.controls')

local SaveConfirmation = {}
SaveConfirmation.__index = SaveConfirmation

function SaveConfirmation.new(window, content)
    local self = setmetatable({}, SaveConfirmation)
    self.Window = window

    self.Modal = MorrowindUI.MessageModal.new(window.Root, {Width = 440, Height = 112, Background = content})
    self.Modal.Root.Name = 'SaveConfirmation'

    local body = Layout.Grid(self.Modal.Content,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(60), GridTrack.Fraction(1), GridTrack.Pixels(24)},
        UI.Insets.new(8, 4, 8, 6))

    self.Message = MorrowindUI.Label.new()
    self.Message.Name = 'SaveConfirmationText'
    self.Message.Parent = body
    self.Message.TextAlignH, self.Message.TextAlignV = center, center

    local actions = Layout.Row(body, 12)
    actions.GridRow = 3
    actions.FlexJustifyContent = OpenMW.Enum.Justification.Center

    self.Yes = DialogControls.CreateButton(actions, 'ConfirmSaveAction', LocalizeInterface('Yes'), 70)
    self.No = DialogControls.CreateButton(actions, 'CancelSaveAction', LocalizeInterface('No'), 70)
    self.Dismiss = DialogControls.CreateButton(actions, 'DismissSaveError', LocalizeInterface('OK'), 70)

    self.Yes.Activated:Connect(function() self:OnAccept() end)
    self.No.Activated:Connect(function() self:Close() end)
    self.Dismiss.Activated:Connect(function() self:Close() end)

    return self
end

function SaveConfirmation:Open(caption, action, returnFocus)
    self.Window.CancelDrag()

    self.OnYes = action
    self.Message.Text = caption
    self.Yes.Root.Visible = action ~= nil
    self.No.Root.Visible = action ~= nil
    self.Dismiss.Root.Visible = action == nil

    local initialFocus = if action then self.No.Root else self.Dismiss.Root
    self.Modal.Open(initialFocus, returnFocus)
end

function SaveConfirmation:OnAccept()
    local callback = self.OnYes

    if self:Close() and callback then
        callback()
    end
end

function SaveConfirmation:Close()
    self.OnYes = nil
    return self.Modal.Close()
end

function SaveConfirmation:IsOpen()
    return self.Modal.Root.Visible
end

return table.freeze(SaveConfirmation)
