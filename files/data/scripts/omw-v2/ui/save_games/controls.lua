local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local LocalizeInterface = OpenMW.Services.L10NService.GetContext('Interface')
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.omw-v2.ui.layout')
local GridTrack = UI.GridTrack
local center = OpenMW.Enum.Alignment.Center

local function CreateLayout(content)
    local shell = Layout.Grid(content, {GridTrack.Fraction(1)},
        {GridTrack.Pixels(24), GridTrack.Pixels(8), GridTrack.Fraction(1), GridTrack.Pixels(8), GridTrack.Pixels(24)},
        UI.Insets.new(8, 6, 8, 6))

    local header = Layout.Cell(shell)
    header.GridRow = 1

    local body = Layout.Grid(shell, {GridTrack.Fraction(.54), GridTrack.Fraction(.46)}, {GridTrack.Fraction(1)})
    body.GridRow = 3
    body.GridColumnGap = 8

    local footer = Layout.Row(shell, 8)
    footer.Name = 'Footer'
    footer.GridRow = 5
    footer.FlexAlignItems = center

    return header, body, footer
end

local function CreateButton(container, name, caption, width)
    local item = MorrowindUI.Button.new({FitWidthToContent = width == nil})
    item.Root.Name = name
    item.Root.Size = LayoutVector.new(0, width or 0, 0, 24)
    item.Root.Parent = container
    item.Label.Text = caption

    return item
end

local function CreateConfirmation(window, content)
    local modal = MorrowindUI.MessageModal.new(window.Root, {Width = 440, Height = 112, Background = content})
    modal.Root.Name = 'SaveConfirmation'

    local body = Layout.Grid(modal.Content,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(60), GridTrack.Fraction(1), GridTrack.Pixels(24)},
        UI.Insets.new(8, 4, 8, 6))

    local message = MorrowindUI.Label.new()
    message.Name = 'SaveConfirmationText'
    message.Parent = body
    message.TextAlignH, message.TextAlignV = center, center

    local actions = Layout.Row(body, 12)
    actions.GridRow = 3
    actions.FlexJustifyContent = OpenMW.Enum.Justification.Center

    local yes = CreateButton(actions, 'ConfirmSaveAction', LocalizeInterface('Yes'), 70)
    local no = CreateButton(actions, 'CancelSaveAction', LocalizeInterface('No'), 70)
    local dismiss = CreateButton(actions, 'DismissSaveError', LocalizeInterface('OK'), 70)
    local onYes

    local function CloseConfirmation()
        onYes = nil
        return modal.Close()
    end

    yes.Activated:Connect(function()
        local callback = onYes

        if CloseConfirmation() and callback then
            callback()
        end
    end)
    no.Activated:Connect(CloseConfirmation)
    dismiss.Activated:Connect(CloseConfirmation)

    return table.freeze({
        Open = function(caption, action, returnFocus)
            window.CancelDrag()

            onYes = action
            message.Text = caption
            yes.Root.Visible, no.Root.Visible, dismiss.Root.Visible = action ~= nil, action ~= nil, action == nil

            local initialFocus = if action then no.Root else dismiss.Root

            modal.Open(initialFocus, returnFocus)
        end,
        Close = CloseConfirmation,
        IsOpen = function() return modal.Root.Visible end,
    })
end

return table.freeze({
    CreateLayout = CreateLayout,
    CreateButton = CreateButton,
    CreateConfirmation = CreateConfirmation,
})
