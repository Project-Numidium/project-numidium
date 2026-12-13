local UI = OpenMW.UI
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.omw-v2.ui.layout')
local GridTrack = UI.GridTrack
local PreRender = OpenMW.Services.RunService.PreRender

local Handles = {
    {Name = 'Left', Horizontal = -1, Vertical = 0, Cursor = 'HorizontalResize'},
    {Name = 'Right', Horizontal = 1, Vertical = 0, Cursor = 'HorizontalResize'},
    {Name = 'Top', Horizontal = 0, Vertical = -1, Cursor = 'VerticalResize'},
    {Name = 'Bottom', Horizontal = 0, Vertical = 1, Cursor = 'VerticalResize'},
    {Name = 'TopLeft', Horizontal = -1, Vertical = -1, Cursor = 'DiagonalResize'},
    {Name = 'BottomRight', Horizontal = 1, Vertical = 1, Cursor = 'DiagonalResize'},
    {Name = 'TopRight', Horizontal = 1, Vertical = -1, Cursor = 'DiagonalResizeReverse'},
    {Name = 'BottomLeft', Horizontal = -1, Vertical = 1, Cursor = 'DiagonalResizeReverse'},
}

local CornerSize = 14

local WindowDrag = {}
WindowDrag.__index = WindowDrag

function WindowDrag.new(Root, Caption, Cursors, BorderWidth, Options)
    local self = setmetatable({}, WindowDrag)
    self.Root = Root
    self.Caption = Caption
    self.Options = Options
    self.MinWidth = self.Options.MinimumWidth or 160
    self.MinHeight = self.Options.MinimumHeight or 96
    self.Margin = self.Options.ViewportMargin

    self.UserAdjusted = false

    PreRender:Connect(function() self:FitViewport() end, self.Root)

    self:ConnectDrag(self.Caption, 0, 0)
    local SideColumns = {GridTrack.Pixels(BorderWidth), GridTrack.Fraction(1), GridTrack.Pixels(BorderWidth)}
    local SideRows = {GridTrack.Pixels(BorderWidth), GridTrack.Fraction(1), GridTrack.Pixels(BorderWidth)}
    local HorizontalEdges = Layout.Grid(self.Root, SideColumns, {GridTrack.Fraction(1)},
        UI.Insets.new(0, BorderWidth, 0, CornerSize))
    local VerticalEdges = Layout.Grid(self.Root,
        {GridTrack.Fraction(1)}, SideRows, UI.Insets.new(CornerSize, 0, CornerSize, 0))
    local Corners = Layout.Grid(self.Root,
        {GridTrack.Pixels(CornerSize), GridTrack.Fraction(1), GridTrack.Pixels(CornerSize)},
        {GridTrack.Pixels(BorderWidth), GridTrack.Fraction(1), GridTrack.Pixels(CornerSize)})
    HorizontalEdges.ZIndex, VerticalEdges.ZIndex, Corners.ZIndex = 2, 2, 2
    for _, Definition in Handles do
        local Horizontal, Vertical = Definition.Horizontal, Definition.Vertical
        local Handle = UI.Frame.new()
        Handle.Name = 'Resize' .. Definition.Name
        Handle.Cursor = Cursors[Definition.Cursor]
        if Horizontal ~= 0 then Handle.GridColumn = if Horizontal < 0 then 1 else 3 end
        if Vertical ~= 0 then Handle.GridRow = if Vertical < 0 then 1 else 3 end
        Handle.Parent = if Vertical == 0 then HorizontalEdges elseif Horizontal == 0 then VerticalEdges else Corners
        self:ConnectDrag(Handle, Horizontal, Vertical)
    end

    return {
        FitViewport = function() self:FitViewport() end,
        CancelDrag = function() self.Drag = nil end,
    }
end

function WindowDrag:GetBounds()
    local Position, Size = self.Root.AbsolutePosition, self.Root.AbsoluteSize
    return {Left = Position.X, Top = Position.Y, Right = Position.X + Size.X, Bottom = Position.Y + Size.Y}
end

function WindowDrag:SetBounds(Left, Top, Right, Bottom)
    local Position, Size = self.Root.AbsolutePosition, self.Root.AbsoluteSize
    local Width, Height = Right - Left, Bottom - Top
    if Width ~= Size.X or Height ~= Size.Y then
        self.Root.Size = LayoutVector.new(0, Width, 0, Height)
    end
    if Left ~= Position.X or Top ~= Position.Y then
        local Parent = self.Root.Parent
        local Origin, ParentSize, Padding = Parent.AbsolutePosition, Parent.AbsoluteSize, Parent.Padding
        local X = Left - Origin.X - math.min(Padding.Left, ParentSize.X)
        local Y = Top - Origin.Y - math.min(Padding.Top, ParentSize.Y)
        self.Root.Position = LayoutVector.new(0, X, 0, Y)
    end
end

function WindowDrag:ClampToViewport(Width, Height)
    local Current = self:GetBounds()
    local ClampedWidth = math.min(Current.Right - Current.Left, Width)
    local ClampedHeight = math.min(Current.Bottom - Current.Top, Height)
    local Left = math.clamp(Current.Left, 0, Width - ClampedWidth)
    local Top = math.clamp(Current.Top, 0, Height - ClampedHeight)
    self:SetBounds(Left, Top, Left + ClampedWidth, Top + ClampedHeight)
end

function WindowDrag:FitViewport()
    local Parent = self.Root.Parent
    if not Parent then
        self.ViewportParent, self.Drag = nil, nil
        return
    end
    local Width, Height = UI.GetViewportSize()
    if Width == self.ViewportWidth and Height == self.ViewportHeight and Parent == self.ViewportParent then return end
    self.ViewportWidth, self.ViewportHeight, self.ViewportParent = Width, Height, Parent
    self.Drag = nil
    if self.Margin and not self.UserAdjusted then
        local AvailableWidth, AvailableHeight = math.max(0, Width - 2 * self.Margin), math.max(0, Height - 2 * self.Margin)
        local ClampedWidth = math.min(self.Options.InitialWidth or AvailableWidth, AvailableWidth)
        local ClampedHeight = math.min(self.Options.InitialHeight or AvailableHeight, AvailableHeight)
        local Left, Top = math.floor((Width - ClampedWidth) / 2), math.floor((Height - ClampedHeight) / 2)
        self:SetBounds(Left, Top, Left + ClampedWidth, Top + ClampedHeight)
    else
        self:ClampToViewport(Width, Height)
    end
end

function WindowDrag:MoveWindow(Event)
    local Start = self.Drag.Bounds
    local DeltaX, DeltaY = math.round(Event.UiX - self.Drag.X), math.round(Event.UiY - self.Drag.Y)
    local Width, Height = Start.Right - Start.Left, Start.Bottom - Start.Top
    local Left, Top, Right, Bottom = Start.Left, Start.Top, Start.Right, Start.Bottom
    if self.Drag.Handle == self.Caption then
        Left = math.clamp(Left + DeltaX, 0, self.ViewportWidth - Width)
        Top = math.clamp(Top + DeltaY, 0, self.ViewportHeight - Height)
        Right, Bottom = Left + Width, Top + Height
    else
        local ClampedWidth, ClampedHeight = math.min(self.MinWidth, Width), math.min(self.MinHeight, Height)
        if self.Drag.Horizontal < 0 then
            Left = math.clamp(Left + DeltaX, 0, Right - ClampedWidth)
        elseif self.Drag.Horizontal > 0 then
            Right = math.clamp(Right + DeltaX, Left + ClampedWidth, self.ViewportWidth)
        end
        if self.Drag.Vertical < 0 then
            Top = math.clamp(Top + DeltaY, 0, Bottom - ClampedHeight)
        elseif self.Drag.Vertical > 0 then
            Bottom = math.clamp(Bottom + DeltaY, Top + ClampedHeight, self.ViewportHeight)
        end
    end
    if Left ~= Start.Left or Right ~= Start.Right or Top ~= Start.Top or Bottom ~= Start.Bottom then
        self.UserAdjusted = true
    end
    self:SetBounds(Left, Top, Right, Bottom)
end

function WindowDrag:IsActiveDrag(Handle, Event)
    return self.Drag and self.Drag.Handle == Handle and self.Drag.Device == Event.DeviceId and self.Root.Parent
end

function WindowDrag:ConnectDrag(Handle, Horizontal, Vertical)
    Handle.PointerDown:Connect(function(Event)
        if self.Drag or Event.ButtonName ~= 'Left' or not self.Root.Parent then return end
        self:FitViewport()
        self:ClampToViewport(self.ViewportWidth, self.ViewportHeight)
        self.Drag = {
            Handle = Handle, Device = Event.DeviceId, X = Event.UiX, Y = Event.UiY, Bounds = self:GetBounds(),
            Horizontal = Horizontal, Vertical = Vertical,
        }
    end)
    Handle.PointerMove:Connect(function(Event)
        if self:IsActiveDrag(Handle, Event) then self:MoveWindow(Event) end
    end)
    Handle.PointerUp:Connect(function(Event)
        if Event.ButtonName == 'Left' and self:IsActiveDrag(Handle, Event) then
            self:MoveWindow(Event)
            self.Drag = nil
        end
    end)
    Handle.InputCancelled:Connect(function(Event)
        if Event.ButtonName == 'Left' and self:IsActiveDrag(Handle, Event) then self.Drag = nil end
    end)
end

return table.freeze({new = WindowDrag.new})
