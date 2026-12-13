local ui = OpenMW.UI
local services = OpenMW.Services
local fonts = services.FontService
local settings = services.SettingsService
local alignment = OpenMW.Enum.Alignment
local theme = ui.Morrowind
local layout = ui.LayoutVector.new
local text = services.L10NService.GetContext('OMWEngine')
local caption = services.L10NService.GetContext('LuaV2Title')
local interface = services.L10NService.GetContext('Interface')
local audio = require('scripts.omw-v2.ui.options.audio_settings')
local preferences = require('scripts.omw-v2.ui.options.preferences_settings')
local language = require('scripts.omw-v2.ui.options.language_settings')
local video = require('scripts.omw-v2.ui.options.video_settings')
local controls = require('scripts.omw-v2.ui.options.controls_settings')
local scripts = require('scripts.omw-v2.ui.options.scripts_settings')
local flow = require('scripts.omw-v2.ui.layout')
local pixels, fraction = ui.GridTrack.Pixels, ui.GridTrack.Fraction
local names = {'Preferences', 'Audio', 'Controls', 'Video', 'Scripts', 'Language'}

local function new(parent, onClose)
    local window = theme.TitledWindow.new(caption('SettingsCaption'), {
        InitialWidth = 800, InitialHeight = 400, MinimumWidth = 640, MinimumHeight = 400, ViewportMargin = 12,
    })
    local root = window.Root
    root.Name = 'Settings'
    root.Parent = parent
    root.Visible = false
    root.ZIndex = 4
    local content = root:FindFirstDescendantByName('InnerContent')

    local shell = flow.Grid(content, {fraction(1)},
        {pixels(24), pixels(6), fraction(1), pixels(8), pixels(24)}, ui.Insets.new(4, 8, 4, 6))
    local header = flow.Row(shell, 5)
    header.Name = 'Tabs'
    header.GridRow = 1
    local tabs = {}
    for _, name in names do
        local tab = theme.Button.new({FitWidthToContent = true})
        tab.Root.Name = name
        tab.Label.Text = text(name)
        tab.Root.Size = layout(0, 0, 0, 24)
        tab.Root.Parent = header
        tabs[name] = tab
    end

    local panel = theme.Box.new()
    panel.Name = 'Page'
    panel.GridRow = 3
    panel.Parent = shell
    local pageContent = flow.Grid(panel, {fraction(1)}, {fraction(1)}, ui.Insets.new(3, 3, 3, 3))

    local message = theme.Label.new()
    message.Text = text('ChangeRequiresRestart')
    message.TextAlignH, message.TextAlignV = alignment.Center, alignment.Center
    message.Size = layout(1, -8, 0, 26)
    local messageSize = fonts:MeasureText(message.Text, {Font = message.Font, TextSize = message.TextSize})
    local notice = theme.MessageModal.new(root, {
        Width = math.max(260, messageSize.X + 32), Height = 72, Background = content,
    })
    notice.Root.Name = 'RestartNotice'
    local noticeBody = flow.Grid(notice.Content, {fraction(1)}, {pixels(26), fraction(1), pixels(24)},
        ui.Insets.new(4, 4, 4, 4))
    message.Parent = noticeBody
    local dismiss = theme.Button.new()
    dismiss.Root.Name = 'RestartOK'
    dismiss.Root.Size = layout(0, 64, 0, 24)
    dismiss.Root.GridRow = 3
    dismiss.Root.GridJustifySelf = alignment.Center
    dismiss.Root.Parent = noticeBody
    dismiss.Label.Text = interface('OK')
    dismiss.Activated:Connect(notice.Close)
    local function showRestartNotice(control)
        window.CancelDrag()
        notice.Open(dismiss.Root, control)
    end

    local confirm = theme.MessageModal.new(root, {Width = 568, Height = 96, Background = content})
    confirm.Root.Name = 'VideoConfirmation'
    local prompt = theme.Label.new()
    prompt.Size = layout(1, -16, 0, 53)
    prompt.TextAlignH, prompt.TextAlignV = alignment.Center, alignment.Center
    local confirmationBody = flow.Grid(confirm.Content, {fraction(1)}, {pixels(53), fraction(1), pixels(24)},
        ui.Insets.new(8, 0, 8, 5))
    prompt.Parent = confirmationBody
    local confirmationActions = flow.Row(confirmationBody, 10)
    confirmationActions.GridRow = 3
    confirmationActions.FlexJustifyContent = OpenMW.Enum.Justification.Center

    local function confirmationButton(name, key)
        local item = theme.Button.new()
        item.Root.Name = name
        item.Root.Size = layout(0, 96, 0, 24)
        item.Root.Parent = confirmationActions
        item.Label.Text = interface(key)
        return item
    end
    local accept = confirmationButton('VideoConfirmOK', 'OK')
    local cancel = confirmationButton('VideoConfirmCancel', 'Cancel')
    local onAccept
    local function closeConfirmation()
        onAccept = nil
        return confirm.Close()
    end
    accept.Activated:Connect(function()
        local callback = onAccept
        if closeConfirmation() and callback then callback() end
    end)
    cancel.Activated:Connect(closeConfirmation)

    local function confirmChange(changeMessage, control, callback)
        local available = math.min(root.AbsoluteSize.X, 568) - 24
        local font = {Font = prompt.Font, TextSize = prompt.TextSize}
        local lines, line = {}, ''
        for word in changeMessage:gmatch('%S+') do
            local candidate = if line == '' then word else line .. ' ' .. word
            if line ~= '' and fonts:MeasureText(candidate, font).X > available then
                table.insert(lines, line)
                line = word
            else
                line = candidate
            end
        end
        table.insert(lines, line)
        prompt.Text = table.concat(lines, '\n')
        onAccept = callback
        cancel.Root.Visible = callback ~= nil
        window.CancelDrag()
        confirm.Open(if callback then cancel.Root else accept.Root, control)
    end

    local captureNotice = theme.MessageModal.new(root, {Width = 500, Height = 74, Background = content})
    captureNotice.Root.Name = 'CaptureNotice'
    local captureText = theme.Label.new()
    captureText.Size = layout(1, -12, 1, -12)
    captureText.TextAlignH, captureText.TextAlignV = alignment.Center, alignment.Center
    captureText.Text = text('RebindAction') .. '\n' .. caption('CancelRebindHint')
    captureText.Parent = flow.Grid(captureNotice.Content, {fraction(1)}, {fraction(1)}, ui.Insets.new(6, 6, 6, 6))
    local function showCapture(control)
        window.CancelDrag()
        captureNotice.Open(nil, control)
    end

    local pages = {
        Preferences = preferences.new(pageContent),
        Audio = audio.new(pageContent),
        Controls = controls.new(pageContent, confirmChange, showCapture, captureNotice.Close),
        Video = video.new(pageContent, confirmChange),
        Scripts = scripts.new(pageContent),
        Language = language.new(pageContent, showRestartNotice),
    }
    local selected = 'Preferences'
    local function selectPage(name)
        if pages[selected].CloseCapture then pages[selected].CloseCapture() end
        if pages[selected].ClosePicker then pages[selected].ClosePicker(false) end
        selected = name
        for pageName, page in pages do
            local active = pageName == name
            page.Root.Visible = active
            tabs[pageName].SetSelected(active)
        end
        if root.Visible then pages[name].Focus() end
    end
    for name, tab in tabs do
        tab.SetEnabled(pages[name] ~= nil)
        if pages[name] then
            tab.Activated:Connect(function() selectPage(name) end)
        end
    end
    selectPage(selected)

    local footer = flow.Row(shell)
    footer.Name = 'Footer'
    footer.GridRow = 5
    footer.FlexJustifyContent = OpenMW.Enum.Justification.End

    local close = theme.Button.new()
    close.Root.Name = 'CloseButton'
    close.Root.Size = layout(0, 48, 0, 24)
    close.Label.Text = interface('OK')
    close.Root.Parent = footer

    local function closeWindow(restoreFocus)
        notice.Close()
        closeConfirmation()
        if pages[selected].CloseCapture then pages[selected].CloseCapture() end
        if pages[selected].ClosePicker then pages[selected].ClosePicker(false) end
        window.CancelDrag()
        root.Visible = false
        services.MenuService.SetOptionsOpen(false)
        pages.Scripts.Save()
        settings:Save()
        if onClose then onClose(restoreFocus ~= false) end
    end
    close.Activated:Connect(function() closeWindow() end)

    return {
        Root = root,
        Open = function()
            window.FitViewport()
            root.Visible = true
            services.MenuService.SetOptionsOpen(true)
            pages[selected].Focus()
        end,
        Close = closeWindow,
        Back = function()
            if notice.Close() or closeConfirmation() then return end
            local page = pages[selected]
            if page.CloseCapture and page.CloseCapture() then return end
            if page.ClosePicker and page.ClosePicker(true) then return end
            closeWindow()
        end,
        IsOpen = function() return root.Visible end,
    }
end

return table.freeze({new = new})
