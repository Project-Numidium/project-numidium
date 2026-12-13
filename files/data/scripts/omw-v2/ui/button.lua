local ui = OpenMW.UI
local center = OpenMW.Enum.Alignment.Center
local layout = ui.LayoutVector.new
local fill = layout(1, 0, 1, 0)

local function new(updateAppearance)
    local root = ui.Frame.new()
    root.Selectable = true
    local hovered, focused, selected = false, false, false
    local pointer, touch, key, controller
    local listeners = {}

    local function update()
        local pressed = (pointer ~= nil and hovered) or touch ~= nil or key ~= nil or controller ~= nil
        updateAppearance(root.Enabled, selected, hovered or focused, pressed)
    end

    local function activate(event)
        local widget = root
        while widget do
            if not widget.Enabled or not widget.Visible then return end
            widget = widget.Parent
        end
        for _, listener in table.clone(listeners) do
            if listener.callback then listener.callback(event) end
        end
    end

    root.PointerEnter:Connect(function() hovered = true; update() end)
    root.PointerLeave:Connect(function() hovered = false; update() end)
    root.SelectionGained:Connect(function() focused = true; update() end)
    root.SelectionLost:Connect(function()
        focused, key, controller = false, nil, nil
        update()
    end)
    root.PointerDown:Connect(function(event)
        if event.ButtonName ~= 'Left' or pointer ~= nil then return end
        pointer = event.DeviceId
        root:Focus()
        update()
    end)
    root.PointerUp:Connect(function(event)
        if event.ButtonName ~= 'Left' or pointer ~= event.DeviceId then return end
        pointer = nil
        update()
        if hovered then activate(event) end
    end)
    root.TouchDown:Connect(function(event)
        touch = event
        root:Focus()
        update()
    end)
    local function endTouch(event)
        if touch and touch.DeviceId == event.DeviceId and touch.FingerId == event.FingerId then
            touch = nil
            update()
        end
    end
    root.TouchUp:Connect(endTouch)
    root.TouchTap:Connect(activate)
    root.InputCancelled:Connect(function(event)
        if event.ButtonName == 'Left' and pointer == event.DeviceId then
            pointer = nil
            update()
        end
        endTouch(event)
    end)
    root.KeyDown:Connect(function(event)
        local scan = event.ScanCodeName
        if key or (scan ~= 'Return' and scan ~= 'Keypad Enter' and scan ~= 'Space') then return end
        key = scan
        update()
        activate(event)
    end)
    root.KeyUp:Connect(function(event)
        if key == event.ScanCodeName then
            key = nil
            update()
        end
    end)
    root.GamepadButtonDown:Connect(function(event)
        if event.ButtonName ~= 'a' or controller ~= nil then return end
        controller = event.DeviceId
        update()
        activate(event)
    end)
    root.GamepadButtonUp:Connect(function(event)
        if event.ButtonName == 'a' and controller == event.DeviceId then
            controller = nil
            update()
        end
    end)

    update()
    return {
        Root = root,
        Activated = table.freeze({
            Connect = function(_, callback)
                assert(type(callback) == 'function', 'Expected a callback')
                local listener = {callback = callback}
                listeners[#listeners + 1] = listener
                return table.freeze({Disconnect = function()
                    if not listener.callback then return end
                    listener.callback = nil
                    table.remove(listeners, table.find(listeners, listener))
                end})
            end,
        }),
        SetSelected = function(value)
            selected = value
            update()
        end,
        SetEnabled = function(value)
            root.Enabled = value
            if not value then
                pointer, touch, key, controller = nil, nil, nil, nil
                hovered = false
            end
            update()
        end,
    }
end

local function text(updateAppearance)
    local label = ui.TextLabel.new()
    label.Size = fill
    label.TextAlignH, label.TextAlignV = center, center
    local button = new(function(enabled, selected, highlighted, pressed)
        if updateAppearance then
            updateAppearance(label, enabled, selected, highlighted, pressed)
        else
            label.Opacity = if not enabled then .5 elseif pressed then .75 elseif highlighted then 1 else .9
        end
    end)
    label.Parent = button.Root
    button.Label = label
    return button
end

return table.freeze({new = new, text = text})
