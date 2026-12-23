local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.numidium-v2.ui.layout')
local GridTrack = UI.GridTrack
local WindowLayouts = require('scripts.numidium-v2.morrowind.ui.window_layouts')
local UIService = Numidium.Services.UIService
local preRender = Numidium.Services.RunService.PreRender

local handles = {
    {Name = 'Left', Horizontal = -1, Vertical = 0, Cursor = 'HorizontalResize'},
    {Name = 'Right', Horizontal = 1, Vertical = 0, Cursor = 'HorizontalResize'},
    {Name = 'Top', Horizontal = 0, Vertical = -1, Cursor = 'VerticalResize'},
    {Name = 'Bottom', Horizontal = 0, Vertical = 1, Cursor = 'VerticalResize'},
    {Name = 'TopLeft', Horizontal = -1, Vertical = -1, Cursor = 'DiagonalResize'},
    {Name = 'BottomRight', Horizontal = 1, Vertical = 1, Cursor = 'DiagonalResize'},
    {Name = 'TopRight', Horizontal = 1, Vertical = -1, Cursor = 'DiagonalResizeReverse'},
    {Name = 'BottomLeft', Horizontal = -1, Vertical = 1, Cursor = 'DiagonalResizeReverse'},
}

local cornerSize = 14

local WindowDrag = {}
WindowDrag.__index = WindowDrag

function WindowDrag.new(root, caption, cursors, borderWidth, options)
    local self = setmetatable({}, WindowDrag)
    self.Root = root
    self.Caption = caption
    self.Options = options
    self.MinWidth = self.Options.MinimumWidth or 160
    self.MinHeight = self.Options.MinimumHeight or 96
    self.Margin = self.Options.ViewportMargin

    self.UserAdjusted = false

    preRender:Connect(function() self:FitViewport() end, self.Root)

    self:ConnectDrag(self.Caption, 0, 0)

    local sideColumns = {GridTrack.Pixels(borderWidth), GridTrack.Fraction(1), GridTrack.Pixels(borderWidth)}
    local sideRows = {GridTrack.Pixels(borderWidth), GridTrack.Fraction(1), GridTrack.Pixels(borderWidth)}

    local horizontalEdges = Layout.Grid(self.Root, sideColumns, {GridTrack.Fraction(1)},
        UI.Insets.new(0, borderWidth, 0, cornerSize))

    local verticalEdges = Layout.Grid(self.Root,
        {GridTrack.Fraction(1)}, sideRows, UI.Insets.new(cornerSize, 0, cornerSize, 0))

    local corners = Layout.Grid(self.Root,
        {GridTrack.Pixels(cornerSize), GridTrack.Fraction(1), GridTrack.Pixels(cornerSize)},
        {GridTrack.Pixels(borderWidth), GridTrack.Fraction(1), GridTrack.Pixels(cornerSize)})

    horizontalEdges.ZIndex, verticalEdges.ZIndex, corners.ZIndex = 2, 2, 2

    for _, definition in handles do
        local horizontal, vertical = definition.Horizontal, definition.Vertical

        local handle = UI.Frame.new()
        handle.Name = 'Resize' .. definition.Name
        handle.Cursor = cursors[definition.Cursor]

        if horizontal ~= 0 then
            handle.GridColumn = if horizontal < 0 then 1 else 3
        end

        if vertical ~= 0 then
            handle.GridRow = if vertical < 0 then 1 else 3
        end

        handle.Parent = if vertical == 0 then horizontalEdges elseif horizontal == 0 then verticalEdges else corners

        self:ConnectDrag(handle, horizontal, vertical)
    end

    return {
        UseSavedBounds = function(name) self:UseSavedBounds(name) end,
        FitViewport = function() self:FitViewport() end,
        CancelDrag = function() self.Drag = nil end,
    }
end

function WindowDrag:GetBounds()
    local position, size = self.Root.AbsolutePosition, self.Root.AbsoluteSize
    return {Left = position.X, Top = position.Y, Right = position.X + size.X, Bottom = position.Y + size.Y}
end

function WindowDrag:SetBounds(left, top, right, bottom)
    local position, size = self.Root.AbsolutePosition, self.Root.AbsoluteSize
    local width, height = right - left, bottom - top

    if width ~= size.X or height ~= size.Y then
        self.Root.Size = LayoutVector.new(0, width, 0, height)
    end

    if left ~= position.X or top ~= position.Y then
        local parent = self.Root.Parent
        local origin, parentSize, padding = parent.AbsolutePosition, parent.AbsoluteSize, parent.Padding
        local x = left - origin.X - math.min(padding.Left, parentSize.X)
        local y = top - origin.Y - math.min(padding.Top, parentSize.Y)

        self.Root.Position = LayoutVector.new(0, x, 0, y)
    end
end

function WindowDrag:ClampToViewport(width, height)
    local current = self:GetBounds()
    local clampedWidth = math.min(current.Right - current.Left, width)
    local clampedHeight = math.min(current.Bottom - current.Top, height)
    local left = math.clamp(current.Left, 0, width - clampedWidth)
    local top = math.clamp(current.Top, 0, height - clampedHeight)

    self:SetBounds(left, top, left + clampedWidth, top + clampedHeight)
end

function WindowDrag:UseSavedBounds(name)
    if self.LayoutName == name then
        return
    end

    if not self.LayoutName then
        self.InitialPosition = self.Root.Position
        self.InitialSize = self.Root.Size
    end

    self.LayoutName = name
    self.ViewportParent = nil
    self:FitViewport()
end

function WindowDrag:RestoreBounds()
    local x, y, width, height, maximized = UIService:GetWindowBounds(self.LayoutName)
    local screenWidth, screenHeight = self.ViewportWidth, self.ViewportHeight
    local defaults = WindowLayouts.GetDefaults(self.LayoutName, maximized)

    if screenWidth <= 0 or screenHeight <= 0 then
        return
    end

    -- Custom windows keep the layout supplied by their author until the first adjustment.
    if not defaults then
        defaults = {
            X = self.InitialPosition.XScale + self.InitialPosition.XOffset / screenWidth,
            Y = self.InitialPosition.YScale + self.InitialPosition.YOffset / screenHeight,
            Width = self.InitialSize.XScale + self.InitialSize.XOffset / screenWidth,
            Height = self.InitialSize.YScale + self.InitialSize.YOffset / screenHeight,
        }
    end

    x = x or defaults.X
    y = y or defaults.Y
    width = width or defaults.Width
    height = height or defaults.Height

    -- Round normalized values back to pixels so repeated opens never lose a pixel.
    width = math.min(screenWidth, math.max(self.MinWidth, math.round(width * screenWidth)))
    height = math.min(screenHeight, math.max(self.MinHeight, math.round(height * screenHeight)))
    x = math.clamp(math.round(x * screenWidth), 0, screenWidth - width)
    y = math.clamp(math.round(y * screenHeight), 0, screenHeight - height)

    self.Root.Size = LayoutVector.new(0, width, 0, height)
    self.Root.Position = LayoutVector.new(0, x, 0, y)
end

function WindowDrag:FitViewport()
    local parent = self.Root.Parent

    if not parent then
        self.ViewportParent, self.Drag = nil, nil
        return
    end

    local width, height = UI.GetViewportSize()

    if width == self.ViewportWidth and height == self.ViewportHeight and parent == self.ViewportParent then
        return
    end

    self.ViewportWidth, self.ViewportHeight, self.ViewportParent = width, height, parent
    self.Drag = nil

    if self.LayoutName then
        self:RestoreBounds()
    elseif self.Margin and not self.UserAdjusted then
        local availableWidth, availableHeight = math.max(0, width - 2 * self.Margin), math.max(0, height - 2 * self.Margin)
        local clampedWidth = math.min(self.Options.InitialWidth or availableWidth, availableWidth)
        local clampedHeight = math.min(self.Options.InitialHeight or availableHeight, availableHeight)
        local left, top = math.floor((width - clampedWidth) / 2), math.floor((height - clampedHeight) / 2)

        self:SetBounds(left, top, left + clampedWidth, top + clampedHeight)
    else
        self:ClampToViewport(width, height)
    end
end

function WindowDrag:MoveWindow(event)
    local start = self.Drag.Bounds
    local deltaX, deltaY = math.round(event.UiX - self.Drag.X), math.round(event.UiY - self.Drag.Y)
    local width, height = start.Right - start.Left, start.Bottom - start.Top
    local left, top, right, bottom = start.Left, start.Top, start.Right, start.Bottom

    if self.Drag.Handle == self.Caption then
        left = math.clamp(left + deltaX, 0, self.ViewportWidth - width)
        top = math.clamp(top + deltaY, 0, self.ViewportHeight - height)
        right, bottom = left + width, top + height
    else
        local clampedWidth, clampedHeight = math.min(self.MinWidth, width), math.min(self.MinHeight, height)

        if self.Drag.Horizontal < 0 then
            left = math.clamp(left + deltaX, 0, right - clampedWidth)
        elseif self.Drag.Horizontal > 0 then
            right = math.clamp(right + deltaX, left + clampedWidth, self.ViewportWidth)
        end

        if self.Drag.Vertical < 0 then
            top = math.clamp(top + deltaY, 0, bottom - clampedHeight)
        elseif self.Drag.Vertical > 0 then
            bottom = math.clamp(bottom + deltaY, top + clampedHeight, self.ViewportHeight)
        end
    end

    if left ~= start.Left or right ~= start.Right or top ~= start.Top or bottom ~= start.Bottom then
        self.UserAdjusted = true
    end

    self:SetBounds(left, top, right, bottom)
    return left, top, right - left, bottom - top
end

function WindowDrag:IsActiveDrag(handle, event)
    return self.Drag and self.Drag.Handle == handle and self.Drag.Device == event.DeviceId and self.Root.Parent
end

function WindowDrag:BeginDrag(handle, horizontal, vertical, event)
    if self.Drag or event.ButtonName ~= 'Left' or not self.Root.Parent then
        return
    end

    self:FitViewport()

    if self.LayoutName and handle == self.Caption and event.Clicks == 2 then
        UIService:ToggleMaximized(self.LayoutName)
        self:RestoreBounds()
        return
    end

    self:ClampToViewport(self.ViewportWidth, self.ViewportHeight)
    self.Drag = {
        Handle = handle, Device = event.DeviceId, X = event.UiX, Y = event.UiY, Bounds = self:GetBounds(),
        Horizontal = horizontal, Vertical = vertical,
    }
end

function WindowDrag:ConnectDrag(handle, horizontal, vertical)
    handle.PointerDown:Connect(function(event)
        self:BeginDrag(handle, horizontal, vertical, event)
    end)

    handle.PointerMove:Connect(function(event)
        if self:IsActiveDrag(handle, event) then
            self:MoveWindow(event)
        end
    end)

    handle.PointerUp:Connect(function(event)
        if event.ButtonName == 'Left' and self:IsActiveDrag(handle, event) then
            local x, y, width, height = self:MoveWindow(event)
            self.Drag = nil

            if self.LayoutName and self.ViewportWidth > 0 and self.ViewportHeight > 0 then
                UIService:SetWindowBounds(self.LayoutName, x / self.ViewportWidth, y / self.ViewportHeight,
                    width / self.ViewportWidth, height / self.ViewportHeight)
            end

            if self.Options.OnBoundsChanged then
                self.Options.OnBoundsChanged(x, y, width, height)
            end
        end
    end)

    handle.InputCancelled:Connect(function(event)
        if event.ButtonName == 'Left' and self:IsActiveDrag(handle, event) then
            self.Drag = nil
        end
    end)
end

return table.freeze({new = WindowDrag.new})
