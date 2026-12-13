local ui = OpenMW.UI
local theme = ui.Morrowind
local interface = OpenMW.Services.L10NService.GetContext('Interface')
local layout = ui.LayoutVector.new
local flow = require('scripts.omw-v2.ui.layout')
local pixels, fraction = ui.GridTrack.Pixels, ui.GridTrack.Fraction
local center = OpenMW.Enum.Alignment.Center

local function button(name, caption, width, container)
    local item = theme.Button.new()
    item.Root.Name = name
    item.Root.Size = layout(0, width, 0, 24)
    item.Root.Parent = container
    item.Label.Text = caption
    return item
end

local function confirmation(window, content)
    local modal = theme.MessageModal.new(window.Root, {Width = 440, Height = 112, Background = content})
    modal.Root.Name = 'SaveConfirmation'
    local body = flow.Grid(modal.Content, {fraction(1)}, {pixels(60), fraction(1), pixels(24)},
        ui.Insets.new(8, 4, 8, 6))
    local message = theme.Label.new(body, '', nil, nil, 'SaveConfirmationText')
    message.TextAlignH, message.TextAlignV = center, center
    local actions = flow.Row(body, 12)
    actions.GridRow = 3
    actions.FlexJustifyContent = OpenMW.Enum.Justification.Center
    local yes = button('ConfirmSaveAction', interface('Yes'), 70, actions)
    local no = button('CancelSaveAction', interface('No'), 70, actions)
    local dismiss = button('DismissSaveError', interface('OK'), 70, actions)
    local onYes

    local function close()
        onYes = nil
        return modal.Close()
    end
    yes.Activated:Connect(function()
        local callback = onYes
        if close() and callback then callback() end
    end)
    no.Activated:Connect(close)
    dismiss.Activated:Connect(close)

    return table.freeze({
        Open = function(caption, action, returnFocus)
            window.CancelDrag()
            onYes = action
            message.Text = caption
            yes.Root.Visible, no.Root.Visible, dismiss.Root.Visible = action ~= nil, action ~= nil, action == nil
            modal.Open(if action then no.Root else dismiss.Root, returnFocus)
        end,
        Close = close,
        IsOpen = function() return modal.Root.Visible end,
    })
end

return table.freeze({button = button, confirmation = confirmation})
