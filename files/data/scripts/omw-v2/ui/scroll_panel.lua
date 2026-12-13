local ui = OpenMW.UI
local layout = ui.LayoutVector.new
local fill = layout(1, 0, 1, 0)
local preRender = OpenMW.Services.RunService.PreRender
local sound = OpenMW.Services.SoundService

local buttons = require('scripts.omw-v2.ui.button')
local flow = require('scripts.omw-v2.ui.layout')
local pixels, fraction = ui.GridTrack.Pixels, ui.GridTrack.Fraction
local thickness, inset, arrowGap = 16, 2, 4
local textures = {
    Horizontal = {
        Back = 'textures/omw_menu_scroll_left.dds',
        Forward = 'textures/omw_menu_scroll_right.dds',
        Thumb = 'textures/omw_menu_scroll_center_h.dds',
    },
    Vertical = {
        Back = 'textures/omw_menu_scroll_up.dds',
        Forward = 'textures/omw_menu_scroll_down.dds',
        Thumb = 'textures/omw_menu_scroll_center_v.dds',
    },
}

local function axisVector(horizontal, along, across)
    if horizontal then return layout(0, along, 0, across) end
    return layout(0, across, 0, along)
end

local function new(theme, options)
    options = options or {}
    local alwaysShowH = options.AutoHideHorizontalScroll == false
    local alwaysShowV = options.AutoHideVerticalScroll == false
    local wheelStep = options.WheelStep or 36
    local root = ui.Frame.new()
    root.Name = 'ScrollPanel'
    root.Size = fill
    local grid = flow.Grid(root, {fraction(1), pixels(0)}, {fraction(1), pixels(0)})
    local viewport = ui.Frame.new()
    viewport.Name = 'Viewport'
    viewport.GridRow, viewport.GridColumn = 1, 1
    viewport.Parent = grid
    local content = ui.Frame.new()
    content.Name = 'Content'
    content.Size = fill
    content.Parent = viewport

    local x, y = 0, 0
    local width, height, lastSize
    local viewWidth, viewHeight, rangeX, rangeY = 0, 0, 0, 0
    local refresh, setPosition, wheel

    local function bar(name, horizontal, paths)
        local rail = ui.Frame.new()
        rail.Name = name .. 'Scrollbar'
        rail.GridRow, rail.GridColumn = if horizontal then 2 else 1, if horizontal then 1 else 2
        rail.Parent = grid
        local parts = flow.Grid(rail, {fraction(1)}, {fraction(1)})
        local currentArrowSize, currentGap
        local track = theme.Box.new()
        track.Name = 'Track'
        if horizontal then track.GridColumn = 2 else track.GridRow = 2 end
        track.Parent = parts
        local trackInterior = flow.Grid(track, {fraction(1)}, {fraction(1)}, ui.Insets.new(inset, inset, inset, inset))
        local thumb = ui.ImageLabel.new()
        thumb.Name = 'Thumb'
        thumb.Source = paths.Thumb
        local channel = ui.Frame.new()
        channel.Parent = trackInterior
        thumb.Parent = channel

        local function scrollTo(value)
            if horizontal then setPosition(value, y) else setPosition(x, value) end
        end
        local function arrow(name, texture, direction)
            local icon = ui.ImageLabel.new()
            icon.Source = texture
            local item = buttons.new(function(enabled, _, highlighted, pressed)
                icon.Opacity = if not enabled then .5 elseif pressed then .75 elseif highlighted then 1 else .9
            end)
            item.Root.Name = name
            if horizontal then item.Root.GridColumn = if direction < 0 then 1 else 3
            else item.Root.GridRow = if direction < 0 then 1 else 3 end
            item.Root.Parent = parts
            theme.Box.new(item.Root, fill)
            icon.Parent = flow.Grid(item.Root, {fraction(1)}, {fraction(1)}, ui.Insets.new(inset, inset, inset, inset))
            item.Activated:Connect(function()
                sound.playSound('Menu Click')
                scrollTo((if horizontal then x else y) + direction * wheelStep)
            end)
            return item
        end
        local back, forward = arrow('Back', paths.Back, -1), arrow('Forward', paths.Forward, 1)
        local dragging, thumbLength, travel = false, 0, 0
        local function drag(event)
            if travel <= 0 then return end
            local cursor = if horizontal then event.LocalX else event.LocalY
            local range = if horizontal then rangeX else rangeY
            scrollTo((cursor - inset - thumbLength / 2) * range / travel)
        end
        rail.PointerWheel:Connect(function(event) wheel(event, horizontal) end)
        track.PointerDown:Connect(function(event)
            if event.ButtonName ~= 'Left' then return end
            dragging = true
            drag(event)
        end)
        track.PointerMove:Connect(function(event) if dragging then drag(event) end end)
        track.PointerUp:Connect(function(event) if event.ButtonName == 'Left' then dragging = false end end)
        track.InputCancelled:Connect(function() dragging = false end)

        return function(visible, length, range, offset)
            rail.Visible = visible
            if not visible then
                dragging = false
                return
            end
            local gap = math.min(arrowGap, math.floor(length / 4))
            local arrowSize = math.min(thickness, math.floor((length - 2 * gap) / 2))
            if arrowSize ~= currentArrowSize or gap ~= currentGap then
                currentArrowSize, currentGap = arrowSize, gap
                local tracks = {pixels(arrowSize), fraction(1), pixels(arrowSize)}
                if horizontal then
                    parts.GridTemplateColumns, parts.GridColumnGap = tracks, gap
                else
                    parts.GridTemplateRows, parts.GridRowGap = tracks, gap
                end
            end
            back.SetEnabled(range > 0)
            forward.SetEnabled(range > 0)
            local channelLength = math.max(0, length - 2 * (arrowSize + gap + inset))
            thumbLength = math.min(channelLength, math.max(thickness,
                math.floor(channelLength * length / math.max(1, length + range))))
            travel = channelLength - thumbLength
            local top = if range > 0 then math.round(travel * offset / range) else 0
            thumb.Size = axisVector(horizontal, thumbLength, thickness - 2 * inset)
            thumb.Position = axisVector(horizontal, top, 0)
        end
    end

    local horizontalBar = bar('Horizontal', true, textures.Horizontal)
    local verticalBar = bar('Vertical', false, textures.Vertical)
    local showH, showV

    local function updatePosition(nextX, nextY)
        x = math.clamp(math.round(nextX), 0, rangeX)
        y = math.clamp(math.round(nextY), 0, rangeY)
        content.Position = layout(0, -x, 0, -y)
        horizontalBar(showH, viewWidth, rangeX, x)
        verticalBar(showV, viewHeight, rangeY, y)
    end

    local function resolve(scale, offset, available)
        return math.clamp(math.round(scale * available + offset), 0, 65535)
    end

    refresh = function()
        local bounds, size = root.AbsoluteSize, content.Size
        if width == bounds.X and height == bounds.Y and size == lastSize then return end
        width, height, lastSize = bounds.X, bounds.Y, size
        showH, showV = alwaysShowH, alwaysShowV
        -- Either bar can reduce the available space enough to require the other.
        while true do
            viewWidth = math.max(0, width - (if showV then thickness else 0))
            viewHeight = math.max(0, height - (if showH then thickness else 0))
            rangeX = math.max(0, resolve(size.XScale, size.XOffset, viewWidth) - viewWidth)
            rangeY = math.max(0, resolve(size.YScale, size.YOffset, viewHeight) - viewHeight)
            if (showH or rangeX == 0) and (showV or rangeY == 0) then break end
            showH, showV = showH or rangeX > 0, showV or rangeY > 0
        end
        grid.GridTemplateColumns = {fraction(1), pixels(if showV then thickness else 0)}
        grid.GridTemplateRows = {fraction(1), pixels(if showH then thickness else 0)}
        updatePosition(x, y)
    end

    setPosition = function(nextX, nextY)
        refresh()
        if nextX ~= x or nextY ~= y then updatePosition(nextX, nextY) end
    end

    wheel = function(event, horizontal)
        refresh()
        local dx, dy = event.DeltaX, event.DeltaY
        if horizontal or rangeY == 0 then dx, dy = dx + dy, 0 end
        setPosition(x - dx * wheelStep, y - dy * wheelStep)
    end
    viewport.PointerWheel:Connect(wheel)
    preRender:Connect(function()
        local widget = root
        while widget do
            if not widget.Visible then return end
            widget = widget.Parent
        end
        refresh()
    end, root)

    local function reveal(widget)
        refresh()
        local origin, bounds, size = content.AbsolutePosition, widget.AbsolutePosition, widget.AbsoluteSize
        local left, top = bounds.X - origin.X, bounds.Y - origin.Y
        setPosition(math.clamp(x, math.min(left, left + size.X - viewWidth), left),
            math.clamp(y, math.min(top, top + size.Y - viewHeight), top))
    end

    return table.freeze({
        Root = root,
        Content = content,
        GetPosition = function() return x, y end,
        SetPosition = setPosition,
        Reveal = reveal,
        RevealOnFocus = function(widget) widget.SelectionGained:Connect(function() reveal(widget) end) end,
    })
end

return table.freeze({new = new})
