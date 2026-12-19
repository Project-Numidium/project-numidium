local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local fill = LayoutVector.new(1, 0, 1, 0)
local preRender = Numidium.Services.RunService.PreRender
local Layout = require('scripts.numidium-v2.ui.layout')
local ScrollBar = require('scripts.numidium-v2.morrowind.ui.components.scroll_bar')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')

local thickness = ScrollBar.Thickness

local function ResolveLength(scale, offset, available)
    return math.clamp(math.round(scale * available + offset), 0, 65535)
end

local ScrollPanel = {}
ScrollPanel.__index = ScrollPanel

function ScrollPanel.new(options)
    local self = setmetatable({}, ScrollPanel)
    options = options or {}
    self.AlwaysShowHorizontal = options.AutoHideHorizontalScroll == false
    self.AlwaysShowVertical = options.AutoHideVerticalScroll == false
    self.WheelStep = options.WheelStep or 36

    self.Root = UI.Frame.new()
    self.Root.Name = 'ScrollPanel'
    self.Root.Size = fill

    self.Grid = Layout.Grid(self.Root,
        {GridTrack.Fraction(1), GridTrack.Pixels(0)},
        {GridTrack.Fraction(1), GridTrack.Pixels(0)})

    local viewport = UI.Frame.new()
    viewport.Name = 'Viewport'
    viewport.GridRow, viewport.GridColumn = 1, 1
    viewport.Parent = self.Grid

    self.Content = UI.Frame.new()
    self.Content.Name = 'Content'
    self.Content.Size = fill
    self.Content.Parent = viewport

    self.X, self.Y = 0, 0

    self.ViewWidth, self.ViewHeight, self.RangeX, self.RangeY = 0, 0, 0, 0

    self.HorizontalBar = ScrollBar.new(self, 'Horizontal', true, Textures.ScrollTextures.Horizontal)
    self.VerticalBar = ScrollBar.new(self, 'Vertical', false, Textures.ScrollTextures.Vertical)

    viewport.PointerWheel:Connect(function(event) self:OnWheel(event) end)
    preRender:Connect(function() self:OnPreRender() end, self.Root)

    return table.freeze({
        Root = self.Root,
        Content = self.Content,
        GetPosition = function() return self.X, self.Y end,
        SetPosition = function(nextX, nextY) self:SetPosition(nextX, nextY) end,
        Reveal = function(widget) self:Reveal(widget) end,
        RevealOnFocus = function(widget) widget.SelectionGained:Connect(function() self:Reveal(widget) end) end,
    })
end

function ScrollPanel:OnPreRender()
    local widget = self.Root

    while widget do
        if not widget.Visible then
            return
        end

        widget = widget.Parent
    end

    self:RefreshLayout()
end

function ScrollPanel:UpdatePosition(nextX, nextY)
    self.X = math.clamp(math.round(nextX), 0, self.RangeX)
    self.Y = math.clamp(math.round(nextY), 0, self.RangeY)
    self.Content.Position = LayoutVector.new(0, -self.X, 0, -self.Y)

    self.HorizontalBar:Update(self.ShowHorizontal, self.ViewWidth, self.RangeX, self.X)
    self.VerticalBar:Update(self.ShowVertical, self.ViewHeight, self.RangeY, self.Y)
end

function ScrollPanel:RefreshLayout()
    local bounds, size = self.Root.AbsoluteSize, self.Content.Size

    local fittedHeight = if self.Content.FitHeightToContent then self.Content.AbsoluteSize.Y else nil

    if self.Width == bounds.X and self.Height == bounds.Y and size == self.LastSize and fittedHeight == self.LastFittedHeight then
        return
    end

    self.Width, self.Height, self.LastSize = bounds.X, bounds.Y, size
    self.LastFittedHeight = fittedHeight
    self.ShowHorizontal, self.ShowVertical = self.AlwaysShowHorizontal, self.AlwaysShowVertical

    local verticalWidth, horizontalHeight

    -- Either bar can reduce the available space enough to require the other.
    while true do
        verticalWidth = if self.ShowVertical then thickness else 0

        horizontalHeight = if self.ShowHorizontal then thickness else 0

        self.ViewWidth = math.max(0, self.Width - verticalWidth)
        self.ViewHeight = math.max(0, self.Height - horizontalHeight)

        self.RangeX = math.max(0, ResolveLength(size.XScale, size.XOffset, self.ViewWidth) - self.ViewWidth)
        local contentHeight = fittedHeight or ResolveLength(size.YScale, size.YOffset, self.ViewHeight)
        self.RangeY = math.max(0, contentHeight - self.ViewHeight)

        if (self.ShowHorizontal or self.RangeX == 0) and (self.ShowVertical or self.RangeY == 0) then
            break
        end

        self.ShowHorizontal, self.ShowVertical = self.ShowHorizontal or self.RangeX > 0, self.ShowVertical or self.RangeY > 0
    end

    self.Grid.GridTemplateColumns = {GridTrack.Fraction(1), GridTrack.Pixels(verticalWidth)}
    self.Grid.GridTemplateRows = {GridTrack.Fraction(1), GridTrack.Pixels(horizontalHeight)}

    self:UpdatePosition(self.X, self.Y)
end

function ScrollPanel:SetPosition(nextX, nextY)
    self:RefreshLayout()

    if nextX ~= self.X or nextY ~= self.Y then
        self:UpdatePosition(nextX, nextY)
    end
end

function ScrollPanel:OnWheel(event, horizontal)
    self:RefreshLayout()

    local deltaX, deltaY = event.DeltaX, event.DeltaY

    if horizontal or self.RangeY == 0 then
        deltaX, deltaY = deltaX + deltaY, 0
    end

    self:SetPosition(self.X - deltaX * self.WheelStep, self.Y - deltaY * self.WheelStep)
end

function ScrollPanel:Reveal(widget)
    self:RefreshLayout()

    local origin, bounds, size = self.Content.AbsolutePosition, widget.AbsolutePosition, widget.AbsoluteSize
    local left, top = bounds.X - origin.X, bounds.Y - origin.Y

    self:SetPosition(math.clamp(self.X, math.min(left, left + size.X - self.ViewWidth), left),
        math.clamp(self.Y, math.min(top, top + size.Y - self.ViewHeight), top))
end

return table.freeze({new = ScrollPanel.new})
