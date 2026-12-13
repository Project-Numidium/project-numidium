local UI = OpenMW.UI
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Fill = LayoutVector.new(1, 0, 1, 0)
local PreRender = OpenMW.Services.RunService.PreRender
local Layout = require('scripts.omw-v2.ui.layout')
local ScrollBar = require('scripts.omw-v2.ui.morrowind.scroll_bar')
local Textures = require('scripts.omw-v2.ui.morrowind.textures')

local Thickness = ScrollBar.Thickness

local function ResolveLength(Scale, Offset, Available)
    return math.clamp(math.round(Scale * Available + Offset), 0, 65535)
end

local ScrollPanel = {}
ScrollPanel.__index = ScrollPanel

function ScrollPanel.new(Options)
    local self = setmetatable({}, ScrollPanel)
    Options = Options or {}
    self.AlwaysShowHorizontal = Options.AutoHideHorizontalScroll == false
    self.AlwaysShowVertical = Options.AutoHideVerticalScroll == false
    self.WheelStep = Options.WheelStep or 36
    self.Root = UI.Frame.new()
    self.Root.Name = 'ScrollPanel'
    self.Root.Size = Fill
    self.Grid = Layout.Grid(self.Root,
        {GridTrack.Fraction(1), GridTrack.Pixels(0)},
        {GridTrack.Fraction(1), GridTrack.Pixels(0)})
    local Viewport = UI.Frame.new()
    Viewport.Name = 'Viewport'
    Viewport.GridRow, Viewport.GridColumn = 1, 1
    Viewport.Parent = self.Grid
    self.Content = UI.Frame.new()
    self.Content.Name = 'Content'
    self.Content.Size = Fill
    self.Content.Parent = Viewport

    self.X, self.Y = 0, 0

    self.ViewWidth, self.ViewHeight, self.RangeX, self.RangeY = 0, 0, 0, 0

    self.HorizontalBar = ScrollBar.new(self, 'Horizontal', true, Textures.ScrollTextures.Horizontal)
    self.VerticalBar = ScrollBar.new(self, 'Vertical', false, Textures.ScrollTextures.Vertical)

    Viewport.PointerWheel:Connect(function(Event) self:OnWheel(Event) end)
    PreRender:Connect(function()
        local Widget = self.Root
        while Widget do
            if not Widget.Visible then return end
            Widget = Widget.Parent
        end
        self:RefreshLayout()
    end, self.Root)

    return table.freeze({
        Root = self.Root,
        Content = self.Content,
        GetPosition = function() return self.X, self.Y end,
        SetPosition = function(NextX, NextY) self:SetPosition(NextX, NextY) end,
        Reveal = function(Widget) self:Reveal(Widget) end,
        RevealOnFocus = function(Widget) Widget.SelectionGained:Connect(function() self:Reveal(Widget) end) end,
    })
end

function ScrollPanel:UpdatePosition(NextX, NextY)
    self.X = math.clamp(math.round(NextX), 0, self.RangeX)
    self.Y = math.clamp(math.round(NextY), 0, self.RangeY)
    self.Content.Position = LayoutVector.new(0, -self.X, 0, -self.Y)
    self.HorizontalBar:Update(self.ShowHorizontal, self.ViewWidth, self.RangeX, self.X)
    self.VerticalBar:Update(self.ShowVertical, self.ViewHeight, self.RangeY, self.Y)
end

function ScrollPanel:RefreshLayout()
    local Bounds, Size = self.Root.AbsoluteSize, self.Content.Size
    if self.Width == Bounds.X and self.Height == Bounds.Y and Size == self.LastSize then return end
    self.Width, self.Height, self.LastSize = Bounds.X, Bounds.Y, Size
    self.ShowHorizontal, self.ShowVertical = self.AlwaysShowHorizontal, self.AlwaysShowVertical
    -- Either bar can reduce the available space enough to require the other.
    while true do
        self.ViewWidth = math.max(0, self.Width - (if self.ShowVertical then Thickness else 0))
        self.ViewHeight = math.max(0, self.Height - (if self.ShowHorizontal then Thickness else 0))
        self.RangeX = math.max(0, ResolveLength(Size.XScale, Size.XOffset, self.ViewWidth) - self.ViewWidth)
        self.RangeY = math.max(0, ResolveLength(Size.YScale, Size.YOffset, self.ViewHeight) - self.ViewHeight)
        if (self.ShowHorizontal or self.RangeX == 0) and (self.ShowVertical or self.RangeY == 0) then break end
        self.ShowHorizontal, self.ShowVertical = self.ShowHorizontal or self.RangeX > 0, self.ShowVertical or self.RangeY > 0
    end
    self.Grid.GridTemplateColumns = {GridTrack.Fraction(1), GridTrack.Pixels(if self.ShowVertical then Thickness else 0)}
    self.Grid.GridTemplateRows = {GridTrack.Fraction(1), GridTrack.Pixels(if self.ShowHorizontal then Thickness else 0)}
    self:UpdatePosition(self.X, self.Y)
end

function ScrollPanel:SetPosition(NextX, NextY)
    self:RefreshLayout()
    if NextX ~= self.X or NextY ~= self.Y then self:UpdatePosition(NextX, NextY) end
end

function ScrollPanel:OnWheel(Event, Horizontal)
    self:RefreshLayout()
    local DeltaX, DeltaY = Event.DeltaX, Event.DeltaY
    if Horizontal or self.RangeY == 0 then DeltaX, DeltaY = DeltaX + DeltaY, 0 end
    self:SetPosition(self.X - DeltaX * self.WheelStep, self.Y - DeltaY * self.WheelStep)
end

function ScrollPanel:Reveal(Widget)
    self:RefreshLayout()
    local Origin, Bounds, Size = self.Content.AbsolutePosition, Widget.AbsolutePosition, Widget.AbsoluteSize
    local Left, Top = Bounds.X - Origin.X, Bounds.Y - Origin.Y
    self:SetPosition(math.clamp(self.X, math.min(Left, Left + Size.X - self.ViewWidth), Left),
        math.clamp(self.Y, math.min(Top, Top + Size.Y - self.ViewHeight), Top))
end

return table.freeze({new = ScrollPanel.new})
