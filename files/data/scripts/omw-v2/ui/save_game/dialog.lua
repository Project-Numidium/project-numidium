local ui = OpenMW.UI
local theme = ui.Morrowind
local services = OpenMW.Services
local saves = services.SaveService
local menu = services.MenuService
local text = services.L10NService.GetContext('OMWEngine')
local interface = services.L10NService.GetContext('Interface')
local title = services.L10NService.GetContext('LuaV2Title')
local layout = ui.LayoutVector.new
local enum = OpenMW.Enum
local panes = require('scripts.omw-v2.ui.save_games.panes')
local controls = require('scripts.omw-v2.ui.save_games.controls')

local function new(parent, onClose)
    local window = theme.TitledWindow.new(title('SaveGame'), {
        InitialWidth = 680, InitialHeight = 470, MinimumWidth = 500, MinimumHeight = 365, ViewportMargin = 12,
    })
    local root = window.Root
    root.Name = 'SaveGameDialog'
    root.ZIndex = 4
    root.Parent = parent
    local content = root:FindFirstDescendantByName('InnerContent')
    local header, body, footer = panes.newLayout(content)
    local setPreview = panes.newPreview(body)
    local modal = controls.confirmation(window, content)
    local newSave = controls.button('NewSave', title('NewSave'), 124, header)
    newSave.Root.GridJustifySelf = enum.Alignment.Start

    local caption = theme.Label.new(footer, title('SaveName'), layout(0, 0, 0, 24), nil, 'SaveNameLabel')
    caption.FitWidthToContent = true
    caption.TextAlignV = enum.Alignment.Center
    local name = ui.TextBox.new()
    name.Name = 'SaveName'
    name.Size = layout(0, 0, 0, 24)
    name.FlexGrow = 1
    name.Parent = footer

    local function footerButton(name, caption)
        local button = theme.Button.new({FitWidthToContent = true})
        button.Root.Name = name
        button.Root.Size = layout(0, 0, 0, 24)
        button.Label.Text = caption
        button.Root.Parent = footer
        return button
    end
    local submit = footerButton('SubmitSave', title('Save'))
    local cancel = footerButton('CancelSave', interface('Cancel'))

    local list
    local pending, closed = false, false

    local function startNewSave()
        local suggestedName = saves:GetSuggestedName()
        name.Text = suggestedName or ''
        if suggestedName then submit.Root:Focus() else name:Focus() end
    end

    local function close()
        if closed or pending then return end
        closed = true
        menu.SetMenuOverlayOpen(false)
        root:Destroy()
        if onClose then onClose() end
    end

    local function refresh()
        local character = saves:GetCurrentCharacter()
        list.SetSlots(if character then saves:GetSaves(character) else {})
    end

    local function errorMessage(reason)
        local context = if reason == 'EmptySaveNameError' or reason == 'SaveGameDenied' then text else title
        modal.Open(context(reason), nil, name)
    end

    local function submitSave()
        if pending or modal.IsOpen() then return end
        local description = name.Text
        if not description:find('%S') then
            errorMessage('EmptySaveNameError')
            return
        end
        local slot = list.GetSelected()
        local function request()
            local operation, reason
            if slot then
                operation, reason = saves:OverwriteSave(slot.Handle, description)
            else
                operation, reason = saves:CreateSave(description)
            end
            if not operation then
                if reason == 'SaveNotFound' then
                    refresh()
                    name.Text = description
                end
                errorMessage(reason)
                return
            end
            pending = true
            window.CancelDrag()
            root.Visible = false
            operation.Completed:Connect(function(result)
                pending = false
                if result == 'Saved' then
                    close()
                    return
                end
                root.Visible = true
                if result == 'SaveNotFound' then
                    refresh()
                    name.Text = description
                end
                errorMessage(result)
            end, root)
        end
        if slot then
            modal.Open(text('OverwriteGameConfirmation'), request, name)
        else
            request()
        end
    end

    list = panes.newList(body, {
        OnAccept = submitSave,
        OnSelect = function(slot)
            setPreview(slot, slot and slot.Metadata.PlayerName)
            name.Text = if slot then slot.Description else ''
            submit.Label.Text = if slot then title('OverwriteSave') else title('Save')
        end,
    })
    newSave.Activated:Connect(function()
        list.Select(nil)
        startNewSave()
    end)
    cancel.Activated:Connect(close)
    submit.Activated:Connect(submitSave)
    name.KeyDown:Connect(function(event)
        if event.ScanCodeName == 'Return' or event.ScanCodeName == 'Keypad Enter' then submitSave() end
    end)

    window.FitViewport()
    refresh()
    menu.SetMenuOverlayOpen(true)
    startNewSave()
    return table.freeze({
        Close = close,
        Back = function()
            if not pending and not modal.Close() then close() end
        end,
    })
end

return table.freeze({new = new})
