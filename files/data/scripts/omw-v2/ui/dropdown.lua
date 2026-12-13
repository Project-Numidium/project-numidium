local ui = OpenMW.UI
local services = OpenMW.Services
local layout = ui.LayoutVector.new
local fill = layout(1, 0, 1, 0)
local flow = require('scripts.omw-v2.ui.layout')
local borderWidth, maxHeight = 3, 200

local function new(theme, root, onOpenChanged)
    local rowHeight = theme.ListItem.GetHeight()
    local active
    local dismissArea = ui.Frame.new()
    dismissArea.Size = fill
    dismissArea.Visible = false
    dismissArea.ZIndex = 1
    dismissArea.Parent = root

    local function closePicker(restoreFocus)
        if not active then return false end
        local picker = active
        active = nil
        picker.Popup.Visible = false
        dismissArea.Visible = false
        if onOpenChanged then onOpenChanged(false) end
        if restoreFocus then picker.Trigger:Focus() end
        return true
    end
    dismissArea.PointerDown:Connect(function(event)
        if event.ButtonName == 'Left' then closePicker(true) end
    end)
    dismissArea.TouchDown:Connect(function() closePicker(true) end)

    local function add(options)
        local name, choices = options.Name, options.Choices
        local trigger = theme.DropdownButton.new()
        trigger.Root.Name = name
        trigger.Root.Size = options.Size
        if options.Position then trigger.Root.Position = options.Position end
        trigger.Root.Parent = options.Parent or root
        trigger.SetEnabled(#choices > 0)

        local popup = theme.Box.new()
        popup.Name = name .. 'Choices'
        popup.Overlay = true
        popup.Visible = false
        popup.ZIndex = 2
        popup.Parent = root
        local background = ui.ImageLabel.new()
        background.Source = 'black'
        local inset = ui.Insets.new(borderWidth, borderWidth, borderWidth, borderWidth)
        local backgroundLayer = ui.Frame.new()
        backgroundLayer.Size, backgroundLayer.Padding = fill, inset
        backgroundLayer.Parent = popup
        background.Size = fill
        background.Parent = backgroundLayer
        local view = theme.ScrollPanel.new({WheelStep = rowHeight})
        view.Root.ZIndex = 1
        local viewLayer = ui.Frame.new()
        viewLayer.Size, viewLayer.Padding = fill, inset
        viewLayer.ZIndex = 1
        viewLayer.Parent = popup
        view.Root.Parent = viewLayer
        view.Content.Size = layout(1, 0, 0, #choices * rowHeight)
        local content = flow.Column(view.Content)

        local buttons = {}
        local selected
        for i, choice in choices do
            local button = theme.ListItem.new()
            button.Root.Name = choice.Name
            button.Root.Size = layout(1, 0, 0, rowHeight)
            button.Root.Parent = content
            button.Label.Text = choice.Label
            view.RevealOnFocus(button.Root)
            button.Activated:Connect(function()
                if not popup.Visible then return end
                closePicker(true)
                if i ~= selected then options.Select(choice.Value, trigger.Root) end
            end)
            buttons[i] = button
        end

        local function setValue(value, fallback)
            selected = nil
            for i, choice in choices do
                local isSelected = choice.Value == value
                buttons[i].SetSelected(isSelected)
                if isSelected then selected = i end
            end
            trigger.Label.Text = (selected and choices[selected].Label) or fallback or ''
        end
        local picker = {Popup = popup, Trigger = trigger.Root}
        local function resizePopup()
            local pageHeight = root.AbsoluteSize.Y
            local triggerTop = trigger.Root.AbsolutePosition.Y - root.AbsolutePosition.Y
            local triggerLeft = trigger.Root.AbsolutePosition.X - root.AbsolutePosition.X
            local below = triggerTop + trigger.Root.AbsoluteSize.Y
            local desired = math.min(#choices * rowHeight + 2 * borderWidth, maxHeight)
            local openBelow = pageHeight - below >= desired or pageHeight - below >= triggerTop
            local height = math.max(0, math.min(desired, if openBelow then pageHeight - below else triggerTop))
            popup.Size = layout(0, trigger.Root.AbsoluteSize.X, 0, height)
            popup.Position = layout(0, triggerLeft, 0, if openBelow then below else triggerTop - height)
        end
        local function openPicker()
            if not trigger.Root.Enabled or active == picker then return end
            closePicker(false)
            active = picker
            resizePopup()
            if onOpenChanged then onOpenChanged(true) end
            dismissArea.Visible = true
            popup.Visible = true
            local index = selected or 1
            view.SetPosition(0, 0)
            view.Reveal(buttons[index].Root)
            buttons[index].Root:Focus()
        end
        trigger.Activated:Connect(openPicker)
        services.RunService.PreRender:Connect(function()
            if popup.Visible then resizePopup() end
        end, popup)
        return table.freeze({Root = trigger.Root, Open = openPicker, SetValue = setValue, SetEnabled = function(enabled)
            trigger.SetEnabled(enabled and #choices > 0)
        end})
    end

    return table.freeze({Add = add, Close = closePicker})
end

return table.freeze({new = new})
