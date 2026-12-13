local ui = OpenMW.UI
local layout = ui.LayoutVector.new
local flow = require('scripts.omw-v2.ui.layout')
local pixels, fraction = ui.GridTrack.Pixels, ui.GridTrack.Fraction
local preRender = OpenMW.Services.RunService.PreRender

local handles = {
    {'Left', -1, 0, 'HorizontalResize'},
    {'Right', 1, 0, 'HorizontalResize'},
    {'Top', 0, -1, 'VerticalResize'},
    {'Bottom', 0, 1, 'VerticalResize'},
    {'TopLeft', -1, -1, 'DiagonalResize'},
    {'BottomRight', 1, 1, 'DiagonalResize'},
    {'TopRight', 1, -1, 'DiagonalResizeReverse'},
    {'BottomLeft', -1, 1, 'DiagonalResizeReverse'},
}

local cornerSize = 14

local function new(root, caption, cursors, borderWidth, options)
    local minWidth = options.MinimumWidth or 160
    local minHeight = options.MinimumHeight or 96
    local margin = options.ViewportMargin
    local viewportWidth, viewportHeight, viewportParent
    local drag
    local userAdjusted = false

    local function bounds()
        local position, size = root.AbsolutePosition, root.AbsoluteSize
        return {left = position.X, top = position.Y, right = position.X + size.X, bottom = position.Y + size.Y}
    end

    local function place(left, top, right, bottom)
        local position, size = root.AbsolutePosition, root.AbsoluteSize
        local width, height = right - left, bottom - top
        if width ~= size.X or height ~= size.Y then
            root.Size = layout(0, width, 0, height)
        end
        if left ~= position.X or top ~= position.Y then
            local parent = root.Parent
            local origin, parentSize, padding = parent.AbsolutePosition, parent.AbsoluteSize, parent.Padding
            local x = left - origin.X - math.min(padding.Left, parentSize.X)
            local y = top - origin.Y - math.min(padding.Top, parentSize.Y)
            root.Position = layout(0, x, 0, y)
        end
    end

    local function clampToViewport(width, height)
        local current = bounds()
        local w = math.min(current.right - current.left, width)
        local h = math.min(current.bottom - current.top, height)
        local left = math.clamp(current.left, 0, width - w)
        local top = math.clamp(current.top, 0, height - h)
        place(left, top, left + w, top + h)
    end

    local function fitViewport()
        local parent = root.Parent
        if not parent then
            viewportParent, drag = nil, nil
            return
        end
        local width, height = ui.GetViewportSize()
        if width == viewportWidth and height == viewportHeight and parent == viewportParent then return end
        viewportWidth, viewportHeight, viewportParent = width, height, parent
        drag = nil
        if margin and not userAdjusted then
            local availableWidth, availableHeight = math.max(0, width - 2 * margin), math.max(0, height - 2 * margin)
            local w = math.min(options.InitialWidth or availableWidth, availableWidth)
            local h = math.min(options.InitialHeight or availableHeight, availableHeight)
            local left, top = math.floor((width - w) / 2), math.floor((height - h) / 2)
            place(left, top, left + w, top + h)
        else
            clampToViewport(width, height)
        end
    end
    preRender:Connect(fitViewport, root)

    local function move(event)
        local start = drag.bounds
        local dx, dy = math.round(event.UiX - drag.x), math.round(event.UiY - drag.y)
        local width, height = start.right - start.left, start.bottom - start.top
        local left, top, right, bottom = start.left, start.top, start.right, start.bottom
        if drag.handle == caption then
            left = math.clamp(left + dx, 0, viewportWidth - width)
            top = math.clamp(top + dy, 0, viewportHeight - height)
            right, bottom = left + width, top + height
        else
            local w, h = math.min(minWidth, width), math.min(minHeight, height)
            if drag.horizontal < 0 then
                left = math.clamp(left + dx, 0, right - w)
            elseif drag.horizontal > 0 then
                right = math.clamp(right + dx, left + w, viewportWidth)
            end
            if drag.vertical < 0 then
                top = math.clamp(top + dy, 0, bottom - h)
            elseif drag.vertical > 0 then
                bottom = math.clamp(bottom + dy, top + h, viewportHeight)
            end
        end
        if left ~= start.left or right ~= start.right or top ~= start.top or bottom ~= start.bottom then
            userAdjusted = true
        end
        place(left, top, right, bottom)
    end

    local function connectDrag(handle, horizontal, vertical)
        handle.PointerDown:Connect(function(event)
            if drag or event.ButtonName ~= 'Left' or not root.Parent then return end
            fitViewport()
            clampToViewport(viewportWidth, viewportHeight)
            drag = {
                handle = handle, device = event.DeviceId, x = event.UiX, y = event.UiY, bounds = bounds(),
                horizontal = horizontal, vertical = vertical,
            }
        end)
        local function matches(event)
            return drag and drag.handle == handle and drag.device == event.DeviceId and root.Parent
        end
        handle.PointerMove:Connect(function(event)
            if matches(event) then move(event) end
        end)
        handle.PointerUp:Connect(function(event)
            if event.ButtonName == 'Left' and matches(event) then
                move(event)
                drag = nil
            end
        end)
        handle.InputCancelled:Connect(function(event)
            if event.ButtonName == 'Left' and matches(event) then drag = nil end
        end)
    end

    connectDrag(caption, 0, 0)
    local sideColumns = {pixels(borderWidth), fraction(1), pixels(borderWidth)}
    local sideRows = {pixels(borderWidth), fraction(1), pixels(borderWidth)}
    local horizontalEdges = flow.Grid(root, sideColumns, {fraction(1)},
        ui.Insets.new(0, borderWidth, 0, cornerSize))
    local verticalEdges = flow.Grid(root, {fraction(1)}, sideRows, ui.Insets.new(cornerSize, 0, cornerSize, 0))
    local corners = flow.Grid(root, {pixels(cornerSize), fraction(1), pixels(cornerSize)},
        {pixels(borderWidth), fraction(1), pixels(cornerSize)})
    horizontalEdges.ZIndex, verticalEdges.ZIndex, corners.ZIndex = 2, 2, 2
    for _, definition in handles do
        local name, horizontal, vertical, cursor = unpack(definition)
        local handle = ui.Frame.new()
        handle.Name = 'Resize' .. name
        handle.Cursor = cursors[cursor]
        if horizontal ~= 0 then handle.GridColumn = if horizontal < 0 then 1 else 3 end
        if vertical ~= 0 then handle.GridRow = if vertical < 0 then 1 else 3 end
        handle.Parent = if vertical == 0 then horizontalEdges elseif horizontal == 0 then verticalEdges else corners
        connectDrag(handle, horizontal, vertical)
    end

    return {
        FitViewport = fitViewport,
        CancelDrag = function() drag = nil end,
    }
end

return table.freeze({new = new})
