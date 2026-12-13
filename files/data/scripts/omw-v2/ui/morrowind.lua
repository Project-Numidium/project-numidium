local ui = OpenMW.UI
local colors = OpenMW.Colors
local cursorService = OpenMW.Services.CursorService
local fonts = OpenMW.Services.FontService
local enum = OpenMW.Enum
local vfs = OpenMW.Services.VFSService
local sound = OpenMW.Services.SoundService
local interfaceSettings = OpenMW.Services.SettingsService.Interface
local buttons = require('scripts.omw-v2.ui.button')
local windowDrag = require('scripts.omw-v2.ui.window_drag')
local layout = ui.LayoutVector.new
local flow = require('scripts.omw-v2.ui.layout')
local pixels, fraction = ui.GridTrack.Pixels, ui.GridTrack.Fraction
local fill = layout(1, 0, 1, 0)
local thinBorderWidth = 2
local fallbackBorderTexture = 'textures/omw_menu_scroll_center_h.dds'
local cursors = {}
local buttonTextColors = {
    Disabled = colors:FromHex('#b3a887'),
    SelectedPressed = colors:FromHex('#dfe2f4'),
    SelectedHighlighted = colors:FromHex('#9fa9df'),
    Selected = colors:FromHex('#6070ca'),
    Pressed = colors:FromHex('#f3eddd'),
    Highlighted = colors:FromHex('#dfc99f'),
    Normal = colors:FromHex('#caa560'),
}

local textures = require('scripts.omw-v2.ui.textures')

if OpenMW.Services.ContentService.HasFile('Morrowind.esm') then
    local function register(name, source, x, y, rotation)
        if not vfs.FileExists(source) then return end
        cursors[name] = cursorService:RegisterCursor({
            Name = 'Morrowind.' .. name,
            Source = source,
            Size = {X = 32, Y = 32},
            Hotspot = {X = x, Y = y},
            Rotation = rotation,
        })
    end
    register('Arrow', textures.CursorTextures.Arrow, 7, 0, 0)
    register('HorizontalResize', textures.CursorTextures.Resize, 16, 14, 0)
    register('VerticalResize', textures.CursorTextures.Resize, 17, 16, -90)
    register('DiagonalResize', textures.CursorTextures.Resize, 17, 15, 45)
    register('DiagonalResizeReverse', textures.CursorTextures.Resize, 15, 15, -45)
    register('DropGround', textures.CursorTextures.DropGround, 0, 24, 0)

    if not cursorService.DefaultCursor then
        cursorService.DefaultCursor = cursors.Arrow
    end
end

local function label(parent, text, size, position, name)
    local item = ui.TextLabel.new()
    item.Size = size or layout(0, 160, 0, 22)
    if text then item.Text = text end
    if position then item.Position = position end
    if name then item.Name = name end
    item.Parent = parent
    return item
end

local function image(parent, source, size, tileHorizontal, tileVertical)
    local item = ui.ImageLabel.new()
    item.Source = source
    item.Size = size
    if tileHorizontal then item.TileHorizontal = true end
    if tileVertical then item.TileVertical = true end
    item.Parent = parent
    return item
end

local function border(parent, textures, thickness, tileEdges)
    local tracks = {pixels(thickness), fraction(1), pixels(thickness)}
    local edges = flow.Grid(parent, tracks, tracks)
    edges.ContributesToContentSize = false
    local function piece(path, row, column, tileHorizontal, tileVertical)
        local texture = if vfs.FileExists(path) then path else fallbackBorderTexture
        local item = image(edges, texture, fill, tileHorizontal, tileVertical)
        item.GridRow, item.GridColumn = row, column
        if texture ~= path then item.Opacity = .55 end
    end
    piece(textures.Top, 1, 2, tileEdges)
    piece(textures.Bottom, 3, 2, tileEdges)
    piece(textures.Left, 2, 1, false, tileEdges)
    piece(textures.Right, 2, 3, false, tileEdges)
    piece(textures.TopLeft, 1, 1)
    piece(textures.TopRight, 1, 3)
    piece(textures.BottomLeft, 3, 1)
    piece(textures.BottomRight, 3, 3)
end

local function box(parent, size, position, thick)
    local frame = ui.Frame.new()
    if size then frame.Size = size end
    if position then frame.Position = position end
    frame.Parent = parent
    border(frame, if thick then textures.BorderTextures.Thick else textures.BorderTextures.Thin, if thick then 4 else thinBorderWidth)
    return frame
end

local function messageModal(parent, options)
    options = options or {}
    local width, height = options.Width or 320, options.Height or 96
    local background = options.Background
    local root = ui.Frame.new()
    root.Name = 'MessageModal'
    root.Overlay = true
    root.Size = fill
    root.ZIndex = options.ZIndex or 3
    root.Visible = false
    root.Parent = parent
    root.PointerDown:Connect(function() end)

    local shade = image(root, 'black', fill)
    shade.Opacity = .55
    local layer = flow.Grid(root, {fraction(1)}, {fraction(1)})
    layer.ZIndex = 1
    local panel = box(layer, nil, nil, true)
    panel.GridAlignSelf, panel.GridJustifySelf = enum.Alignment.Center, enum.Alignment.Center
    panel.ZIndex = 1
    local interior = ui.Frame.new()
    interior.Size = fill
    interior.Padding = ui.Insets.new(4, 4, 4, 4)
    interior.Parent = panel
    image(interior, 'black', fill).Opacity = .95
    local content = ui.Frame.new()
    content.Name = 'InnerContent'
    content.Size = fill
    content.Parent = interior

    local lastWidth, lastHeight
    local function fit()
        local size = parent.AbsoluteSize
        local w, h = math.min(width, size.X), math.min(height, size.Y)
        if w == lastWidth and h == lastHeight then return end
        lastWidth, lastHeight = w, h
        panel.Size = layout(0, w, 0, h)
    end
    OpenMW.Services.RunService.PreRender:Connect(function()
        if root.Visible then fit() end
    end, root)

    local backgroundEnabled, returnFocus
    return table.freeze({
        Root = root,
        Content = content,
        Open = function(initialFocus, restoreFocus)
            if root.Visible then return end
            returnFocus = restoreFocus
            if background then
                backgroundEnabled = background.Enabled
                background.Enabled = false
            end
            fit()
            root.Visible = true
            if initialFocus then initialFocus:Focus() end
        end,
        Close = function()
            if not root.Visible then return false end
            root.Visible = false
            if background then background.Enabled = backgroundEnabled end
            if returnFocus then returnFocus:Focus() end
            returnFocus = nil
            return true
        end,
    })
end

local function updateButtonText(text, enabled, selected, highlighted, pressed)
    if not enabled then
        text.TextColor = buttonTextColors.Disabled
    elseif selected then
        text.TextColor = if pressed then buttonTextColors.SelectedPressed
            elseif highlighted then buttonTextColors.SelectedHighlighted else buttonTextColors.Selected
    else
        text.TextColor = if pressed then buttonTextColors.Pressed
            elseif highlighted then buttonTextColors.Highlighted else buttonTextColors.Normal
    end
end

local function textButton(updateAppearance)
    local item = buttons.text(updateAppearance or updateButtonText)
    item.Activated:Connect(function() sound.playSound('Menu Click') end)
    return item
end

local function button(options)
    local item = textButton()
    item.Root.Size = layout(0, 140, 0, 28)
    -- The native button text area has three pixels above it and five below.
    local fitWidth = options and options.FitWidthToContent
    local horizontalPadding = if fitWidth then 9 else 0
    local caption = flow.Grid(item.Root, {fraction(1)}, {fraction(1)},
        ui.Insets.new(horizontalPadding, 3, horizontalPadding, 5))
    item.Label.Parent = caption
    if fitWidth then item.Root.FitWidthToContent = true end
    border(item.Root, textures.BorderTextures.Button, 4)
    return item
end

local rowHeight
local function listRowHeight()
    rowHeight = rowHeight or fonts:MeasureText('Ag').Y + 2
    return rowHeight
end

local function listItem(leadingText)
    local leading = if leadingText then label() else nil
    local item = textButton(function(text, enabled, selected, highlighted, pressed)
        updateButtonText(text, enabled, selected, highlighted, pressed)
        if leading then leading.TextColor = text.TextColor end
    end)
    item.Root.Size = layout(0, 140, 0, listRowHeight())
    item.Label.TextAlignH = enum.Alignment.Start
    if leading then
        local fields = flow.Grid(item.Root, {fraction(.62), fraction(.38)}, {fraction(1)})
        local leadingCell = flow.Grid(fields, {fraction(1)}, {fraction(1)}, ui.Insets.new(2, 0, 4, 0))
        local bindingCell = flow.Grid(fields, {fraction(1)}, {fraction(1)}, ui.Insets.new(0, 0, 2, 0))
        leading.Text = leadingText
        leading.TextAlignV = enum.Alignment.Center
        leading.Parent = leadingCell
        item.Label.Parent = bindingCell
        item.Label.TextAlignH = enum.Alignment.End
    else
        item.Label.Parent = flow.Grid(item.Root, {fraction(1)}, {fraction(1)}, ui.Insets.new(2, 0, 2, 0))
    end
    return item
end

local function dropdownButton()
    local item = textButton()
    local fields = flow.Grid(item.Root, {fraction(1), pixels(14)}, {fraction(1)}, ui.Insets.new(6, 0, 7, 0))
    fields.GridColumnGap = 7
    item.Label.Parent = fields
    item.Label.TextAlignH = enum.Alignment.Start
    border(item.Root, textures.BorderTextures.Thin, thinBorderWidth)
    local arrow = image(fields, 'textures/omw_menu_scroll_down.dds', layout(0, 14, 0, 11))
    arrow.GridColumn = 2
    arrow.GridAlignSelf = enum.Alignment.Center
    return item
end

local function slider()
    local root = ui.Frame.new()
    root.Size = layout(0, 160, 0, 18)
    root.Selectable = true

    local side, thumbWidth = 18, 30
    local texture = 'textures/omw_menu_scroll_'
    local fields = flow.Grid(root, {pixels(side), fraction(1), pixels(side)}, {fraction(1)})
    local function arrow(direction, column, padding)
        local cell = flow.Grid(fields, {fraction(1)}, {fraction(1)}, padding)
        cell.GridColumn = column
        local button = box(cell)
        local face = flow.Grid(button, {fraction(1)}, {fraction(1)}, ui.Insets.new(2, 2, 2, 2))
        image(face, texture .. direction .. '.dds', fill)
    end
    arrow('left', 1, ui.Insets.new(0, 0, 4, 0))
    local track = box(fields)
    track.GridColumn = 2
    local trackInterior = ui.Frame.new()
    trackInterior.Name = 'TrackInterior'
    trackInterior.Parent = flow.Grid(track, {fraction(1)}, {fraction(1)},
        ui.Insets.new(thinBorderWidth, thinBorderWidth, thinBorderWidth, thinBorderWidth))
    arrow('right', 3, ui.Insets.new(4, 0, 0, 0))
    local thumb = image(trackInterior, texture .. 'center_h.dds', layout(0, thumbWidth, 1, 0))
    thumb.Name = 'Thumb'

    local values = {Minimum = 0, Maximum = 1, Step = 0.01, Value = 0}
    local listeners = {}
    local destroyed = false
    local properties = {
        Root = root,
        Focus = function() root:Focus() end,
        Destroy = function()
            if destroyed then return end
            destroyed = true
            table.clear(listeners)
            root:Destroy()
        end,
        ValueChanged = table.freeze({
            Connect = function(_, callback)
                assert(not destroyed, 'Slider was destroyed')
                assert(type(callback) == 'function', 'Expected a callback')
                local listener = {callback = callback}
                listeners[#listeners + 1] = listener
                return table.freeze({Disconnect = function() listener.callback = nil end})
            end,
        }),
    }

    local function range()
        return values.Maximum - values.Minimum
    end

    local function fraction()
        return (values.Value - values.Minimum) / range()
    end

    local function updateThumb()
        local position = fraction()
        thumb.Position = layout(position, -math.round(position * thumbWidth), 0, 0)
    end

    local function change(value)
        value = math.clamp(value, values.Minimum, values.Maximum)
        if values.Step > 0 and value > values.Minimum and value < values.Maximum then
            local steps = (value - values.Minimum) / values.Step
            if steps < math.huge then
                value = math.min(values.Maximum, values.Minimum + math.round(steps) * values.Step)
            end
        end
        if value == values.Value then return end
        values.Value = value
        updateThumb()

        local failure
        for i = 1, #listeners do
            local listener = listeners[i]
            if listener and listener.callback then
                local ok, message = pcall(listener.callback, value)
                if not ok and failure == nil then failure = tostring(message) end
            end
        end
        for i = #listeners, 1, -1 do
            if not listeners[i].callback then table.remove(listeners, i) end
        end
        if failure then error(failure, 0) end
    end

    local function step(direction)
        local amount = if values.Step > 0 then values.Step else range() / 100
        change(values.Value + direction * amount)
    end

    local function travel()
        return math.max(0, trackInterior.AbsoluteSize.X - thumbWidth)
    end

    local drag
    local function slide(x, offset)
        local distance = travel()
        if distance > 0 then
            local position = math.clamp((x - side - thinBorderWidth - offset) / distance, 0, 1)
            change(values.Minimum + position * range())
        end
    end

    local function press(event)
        if drag then return end
        sound.playSound('Menu Click')
        root:Focus()
        local x = event.LocalX
        local width = root.AbsoluteSize.X
        local canStep = trackInterior.AbsoluteSize.X >= thumbWidth
        if x < side and canStep then
            step(-1)
        elseif x >= width - side and canStep then
            step(1)
        else
            local left = thumb.AbsolutePosition.X - root.AbsolutePosition.X
            local onThumb = x >= left and x < left + thumbWidth
            local offset = if onThumb then x - left else thumbWidth / 2
            drag = {device = event.Device, id = event.DeviceId, finger = event.FingerId, offset = offset}
            if not onThumb then slide(x, offset) end
        end
    end

    local function matchesDrag(event)
        return drag and event.Device == drag.device and event.DeviceId == drag.id and event.FingerId == drag.finger
    end

    local function move(event)
        if matchesDrag(event) then slide(event.LocalX, drag.offset) end
    end

    local function release(event)
        if matchesDrag(event) then
            local offset = drag.offset
            drag = nil
            slide(event.LocalX, offset)
        end
    end

    root.PointerDown:Connect(function(event)
        if event.ButtonName == 'Left' then press(event) end
    end)
    root.PointerMove:Connect(move)
    root.PointerUp:Connect(function(event)
        if event.ButtonName == 'Left' then release(event) end
    end)
    root.TouchDown:Connect(press)
    root.TouchMove:Connect(move)
    root.TouchUp:Connect(release)
    root.InputCancelled:Connect(function(event)
        if matchesDrag(event) and (event.ButtonName == nil or event.ButtonName == 'Left') then drag = nil end
    end)
    root.PointerWheel:Connect(function(event)
        if event.DeltaY ~= 0 then step(-math.sign(event.DeltaY)) end
    end)
    local function arrow(event)
        if event.ScanCodeName == 'Left' then
            step(-1)
        elseif event.ScanCodeName == 'Right' then
            step(1)
        end
    end
    root.KeyDown:Connect(arrow)
    root.KeyRepeated:Connect(arrow)
    root.GamepadButtonDown:Connect(function(event)
        if event.ButtonName == 'dpleft' then
            step(-1)
        elseif event.ButtonName == 'dpright' then
            step(1)
        end
    end)

    return setmetatable({}, {
        __index = function(_, key)
            return values[key] or properties[key]
        end,
        __newindex = function(_, key, value)
            assert(not destroyed, 'Slider was destroyed')
            assert(values[key] ~= nil, 'Unknown or read-only slider property ' .. tostring(key))
            assert(type(value) == 'number' and math.abs(value) < math.huge, 'Slider values must be finite')
            if key == 'Step' then
                assert(value >= 0, 'Slider step must be nonnegative')
            elseif key == 'Minimum' then
                assert(value < values.Maximum and values.Maximum - value < math.huge, 'Invalid slider minimum')
            elseif key == 'Maximum' then
                assert(value > values.Minimum and value - values.Minimum < math.huge, 'Invalid slider maximum')
            end
            values[key] = value
            values.Value = math.clamp(values.Value, values.Minimum, values.Maximum)
            updateThumb()
        end,
        __metatable = false,
    })
end

local function titledWindow(title, options)
    local borderWidth = 4
    local root = ui.Frame.new()
    root.Name = 'TitledWindow'
    root.Size = layout(0, 480, 0, 328)
    local background = image(root, 'black', fill)
    background.Name = 'Background'
    local function refreshAppearance()
        background.Opacity = interfaceSettings.MenuOpacity
    end
    refreshAppearance()
    interfaceSettings:GetChangedSignal('MenuOpacity'):Connect(function(value)
        background.Opacity = value
    end, background)
    border(root, textures.BorderTextures.Thick, borderWidth, true)

    local body = flow.Column(root, 0, ui.Insets.new(borderWidth, borderWidth, borderWidth, borderWidth))
    body.ZIndex = 1

    local caption = ui.Flex.new()
    caption.Name = 'Caption'
    caption.Size = layout(0, 0, 0, 20)
    caption.FlexAlignItems = enum.Alignment.Stretch
    caption.Parent = body

    local function captionBlock()
        local block = ui.Frame.new()
        block.Size = layout(0, 0, 0, 0)
        block.FlexGrow = 1
        block.Parent = caption
        local textures = textures.BorderTextures.Caption
        if vfs.FileExists(textures.Middle) then
            local face = flow.Grid(block, {fraction(1)}, {fraction(1)}, ui.Insets.new(2, 2, 2, 2))
            image(face, textures.Middle, fill, true)
        end
        border(block, textures, 2, true)
    end
    captionBlock()
    local heading = label()
    heading.Name = 'Heading'
    heading.Text = title or ''
    heading.TextAlignH = enum.Alignment.Center
    heading.TextAlignV = enum.Alignment.Center
    -- Center one pixel above the middle of the 20-pixel artwork.
    heading.FlexAlignSelf = enum.Alignment.Start
    local textSize = fonts:MeasureText(heading.Text, {Font = heading.Font, TextSize = heading.TextSize})
    heading.Size = layout(0, textSize.X + 24, 0, 18)
    heading.Parent = caption
    captionBlock()

    local inner = ui.Frame.new()
    inner.Name = 'InnerFrame'
    inner.Size = layout(0, 0, 0, 0)
    inner.FlexGrow = 1
    inner.Parent = body
    border(inner, textures.BorderTextures.Thick, borderWidth, true)

    local content = ui.Frame.new()
    content.Name = 'InnerContent'
    content.Size = fill
    content.Parent = flow.Grid(inner, {fraction(1)}, {fraction(1)},
        ui.Insets.new(borderWidth, borderWidth, borderWidth, borderWidth))

    local interaction = windowDrag.new(root, caption, cursors, borderWidth, options or {})
    return table.freeze({
        Root = root,
        Heading = heading,
        RefreshAppearance = refreshAppearance,
        FitViewport = interaction.FitViewport,
        CancelDrag = interaction.CancelDrag,
    })
end

local theme
theme = table.freeze({
    Constants = table.freeze({
        TextColor = OpenMW.Colors:FromRGB(202, 165, 96),
        ProgressBarColor = OpenMW.Colors:FromRGB(0, 160, 163)
    }),
    Cursors = table.freeze(cursors),
    TitledWindow = table.freeze({new = titledWindow}),
    MessageModal = table.freeze({new = messageModal}),
    Dropdown = table.freeze({new = function(parent, onOpenChanged)
        return require('scripts.omw-v2.ui.dropdown').new(theme, parent, onOpenChanged)
    end}),
    ScrollPanel = table.freeze({new = function(options)
        return require('scripts.omw-v2.ui.scroll_panel').new(theme, options)
    end}),
    Button = table.freeze({new = button}),
    ListItem = table.freeze({new = listItem, GetHeight = listRowHeight}),
    DropdownButton = table.freeze({new = dropdownButton}),
    Label = table.freeze({new = label}),
    Slider = table.freeze({new = slider}),
    Box = table.freeze({new = box}),
    Panel = table.freeze({new = function() return box(nil, nil, nil, true) end}),
})

return theme
