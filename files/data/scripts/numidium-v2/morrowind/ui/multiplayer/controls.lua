local UI = Numidium.UI
local Theme = UI.Morrowind
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Layout = require('scripts.numidium-v2.ui.layout')
local Localize = Numidium.Services.L10NService.GetContext('LuaV2Title')
local rowHeight = Theme.ListItem.GetHeight()

local Controls = {}

function Controls.CreateWindow(name, width, height)
    local window = Theme.TitledWindow.new(Localize(name), {
        InitialWidth = width, InitialHeight = height, MinimumWidth = math.min(width, 524), MinimumHeight = math.min(height, 368), ViewportMargin = 8,
    })
    window.Root.Name = name
    window.Root.ZIndex = 6

    local content = window.Root:FindFirstDescendantByName('InnerContent')
    local body = Layout.Column(content, 8, UI.Insets.new(10, 10, 10, 10))

    return window.Root, body
end

function Controls.Grow(widget)
    widget.Size = LayoutVector.new(0, 0, 0, 0)
    widget.FlexGrow = 1

    return widget
end

function Controls.Spacer(parent)
    local spacer = Controls.Grow(UI.Frame.new())
    spacer.Parent = parent
end

function Controls.CreateRow(parent, height)
    local row = Layout.Row(parent, 8)
    row.Size = LayoutVector.new(1, 0, 0, height or 26)
    row.FlexAlignItems = Alignment.Center

    return row
end

function Controls.CreateLabel(parent, text, width)
    local label = Theme.Label.new()
    label.Text = text
    label.Size = LayoutVector.new(if width then 0 else 1, width or 0, 0, 22)
    label.TextAlignV = Alignment.Center
    label.Parent = parent

    return label
end

function Controls.CreateButton(parent, key, onActivate)
    local button = Theme.Button.new({FitWidthToContent = true})
    button.Root.Size = LayoutVector.new(0, 0, 0, 24)
    button.Root.Name = key
    button.Label.Text = Localize(key)
    button.Root.Parent = parent

    button.Activated:Connect(onActivate)
    return button
end

function Controls.CreateField(parent, name, text, width)
    local field = UI.TextBox.new()
    field.Name = name
    field.Text = text
    field.Size = LayoutVector.new(0, width or 0, 0, 24)
    field.FlexGrow = if width then 0 else 1
    field.Parent = parent

    return field
end

function Controls.OnSubmit(field, submit)
    field.KeyDown:Connect(function(event)
        if event.ScanCodeName == 'Return' or event.ScanCodeName == 'Keypad Enter' then
            submit()
        end
    end)
end

function Controls.CreateList(parent, count)
    local box = Controls.Grow(Theme.Box.new())
    box.Parent = parent

    local scroll = Theme.ScrollPanel.new({WheelStep = rowHeight * 3})
    scroll.Root.Parent = Layout.Cell(box, UI.Insets.new(5, 5, 5, 5))
    scroll.Content.Size = LayoutVector.new(1, 0, 0, count * rowHeight)

    return Layout.Column(scroll.Content), scroll
end

function Controls.CreateItem(parent, scroll, name, text, suffix)
    local item = Theme.ListItem.new(if suffix then text else nil)
    item.Label.Text = suffix or text
    item.Root.Size = LayoutVector.new(1, 0, 0, rowHeight)
    item.Root.Name = name
    item.Root.Parent = parent

    scroll.RevealOnFocus(item.Root)
    return item
end

function Controls.ValidName(name)
    return #name > 0 and #name <= 64 and not name:find('%c') and not name:match('^%s') and not name:match('%s$')
end

function Controls.Port(field)
    local port = tonumber(field.Text)

    if field.Text:match('^%d+$') and port and port >= 1 and port <= 65535 then
        return port
    end

    field:Focus()
    return nil
end

return table.freeze(Controls)
