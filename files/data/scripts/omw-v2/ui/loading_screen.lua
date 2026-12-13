-- Runs before regular scripts load. The engine supplies OpenMW directly and require is unavailable.

local PanelBorder = {
    Top = 'textures/menu_thick_border_top.dds',
    Bottom = 'textures/menu_thick_border_bottom.dds',
    Left = 'textures/menu_thick_border_left.dds',
    Right = 'textures/menu_thick_border_right.dds',
    TopLeft = 'textures/menu_thick_border_top_left_corner.dds',
    TopRight = 'textures/menu_thick_border_top_right_corner.dds',
    BottomLeft = 'textures/menu_thick_border_bottom_left_corner.dds',
    BottomRight = 'textures/menu_thick_border_bottom_right_corner.dds',
}

local TrackBorder = {
    Top = 'textures/menu_thin_border_top.dds',
    Bottom = 'textures/menu_thin_border_bottom.dds',
    Left = 'textures/menu_thin_border_left.dds',
    Right = 'textures/menu_thin_border_right.dds',
    TopLeft = 'textures/menu_thin_border_top_left_corner.dds',
    TopRight = 'textures/menu_thin_border_top_right_corner.dds',
    BottomLeft = 'textures/menu_thin_border_bottom_left_corner.dds',
    BottomRight = 'textures/menu_thin_border_bottom_right_corner.dds',
}

local LoadingScreen = {}
LoadingScreen.__index = LoadingScreen

function LoadingScreen.new(OpenMW, SplashPaths)
    local self = setmetatable({}, LoadingScreen)
    self.UI = OpenMW.UI
    local Enum = OpenMW.Enum
    self.FontService = OpenMW.Services.FontService
    self.Alignment = Enum.Alignment
    self.LayoutVector = self.UI.LayoutVector
    self.GridTrack = self.UI.GridTrack
    self.Fill = self.LayoutVector.new(1, 0, 1, 0)
    local StretchTracks = {self.GridTrack.Fraction(1)}
    local Extensions = {tga = true, dds = true, ktx = true, png = true, bmp = true, jpeg = true, jpg = true}
    self.Splashes = {}
    for _, Path in SplashPaths do
        if Extensions[Path:match('%.([^./]+)$')] then
            table.insert(self.Splashes, Path)
        end
    end

    self:CreateImageLabel(self.UI.Root, 'black', 0)
    self.Art = self:CreateGrid(self.UI.Root, StretchTracks, StretchTracks)
    self.Art.ZIndex = 1

    self.Wallpaper = self:CreateImageLabel(self.Art, '', 0)
    self.Wallpaper.GridJustifySelf, self.Wallpaper.GridAlignSelf = self.Alignment.Center, self.Alignment.Center

    self.Scene = self:CreateImageLabel(self.UI.Root, '', 2)

    self.Overlay = self:CreateGrid(self.UI.Root, StretchTracks, StretchTracks, self.UI.Insets.new(0, 0, 0, 8))
    self.Overlay.ZIndex = 3

    local PanelBody
    self.Panel, PanelBody = self:CreateBorderedGrid(self.Overlay, PanelBorder, 4)
    self.Panel.GridJustifySelf = self.Alignment.Center

    self:CreateImageLabel(PanelBody, 'black', 0).Opacity = .86

    local Fields = self:CreateGrid(PanelBody, StretchTracks,
        {self.GridTrack.Pixels(18), self.GridTrack.Pixels(3), self.GridTrack.Pixels(6)},
        self.UI.Insets.new(16, 5, 16, 0))
    Fields.ZIndex = 1

    self.Label = self.UI.TextLabel.new()
    self.Label.TextAlignH, self.Label.TextAlignV = self.Alignment.Center, self.Alignment.Center
    self.Label.TextColor = OpenMW.Colors:FromRGB(202, 165, 96)
    self.Label.Parent = Fields

    local Track, Channel = self:CreateBorderedGrid(Fields, TrackBorder, 2)
    Track.GridRow = 3

    self.Progress = self:CreateImageLabel(Channel, 'white', 0)
    self.Progress.ColorTint = OpenMW.Colors:FromRGB(0, 160, 163)

    return function(Text, Value, Elapsed, Centered, Stretch, CapturedScene)
        self:Update(Text, Value, Elapsed, Centered, Stretch, CapturedScene)
    end
end

function LoadingScreen:CreateGrid(Parent, Columns, Rows, Padding)
    local Item = self.UI.Grid.new()
    Item.Size = self.Fill
    Item.GridTemplateColumns = Columns
    Item.GridTemplateRows = Rows
    if Padding then Item.Padding = Padding end
    Item.Parent = Parent
    return Item
end

function LoadingScreen:CreateImageLabel(Parent, Source, ZIndex)
    local Item = self.UI.ImageLabel.new()
    Item.Size = self.Fill
    Item.Source = Source
    Item.ZIndex = ZIndex
    Item.Parent = Parent
    return Item
end

function LoadingScreen:CreateBorderSegment(Frame, Source, Row, Column, TileHorizontal, TileVertical)
    local Item = self:CreateImageLabel(Frame, Source, 0)
    Item.GridRow, Item.GridColumn = Row, Column
    if TileHorizontal then Item.TileHorizontal = true end
    if TileVertical then Item.TileVertical = true end
end

function LoadingScreen:CreateBorderedGrid(Parent, Textures, Thickness)
    local Tracks = {self.GridTrack.Pixels(Thickness), self.GridTrack.Fraction(1), self.GridTrack.Pixels(Thickness)}
    local Frame = self:CreateGrid(Parent, Tracks, Tracks)
    self:CreateBorderSegment(Frame, Textures.Top, 1, 2, true)
    self:CreateBorderSegment(Frame, Textures.Bottom, 3, 2, true)
    self:CreateBorderSegment(Frame, Textures.Left, 2, 1, false, true)
    self:CreateBorderSegment(Frame, Textures.Right, 2, 3, false, true)
    self:CreateBorderSegment(Frame, Textures.TopLeft, 1, 1)
    self:CreateBorderSegment(Frame, Textures.TopRight, 1, 3)
    self:CreateBorderSegment(Frame, Textures.BottomLeft, 3, 1)
    self:CreateBorderSegment(Frame, Textures.BottomRight, 3, 3)

    local Body = self.UI.Frame.new()
    Body.Size = self.Fill
    Body.GridRow, Body.GridColumn = 2, 2
    Body.Parent = Frame
    return Frame, Body
end

function LoadingScreen:Update(Text, Value, Elapsed, Centered, Stretch, CapturedScene)
    if Text == nil then
        self.WallpaperChangedAt = nil
        return
    end

    local Width, Height = self.UI.GetViewportSize()
    local Resized = Width ~= self.LastWidth or Height ~= self.LastHeight
    if CapturedScene ~= self.LastScene then
        self.LastScene = CapturedScene
        self.Scene.Source = CapturedScene
    end
    self.Scene.Visible = CapturedScene ~= nil
    self.Art.Visible = CapturedScene == nil
    if not CapturedScene then
        if self.WallpaperChangedAt == nil or Elapsed - self.WallpaperChangedAt >= 5 then
            self.WallpaperChangedAt = Elapsed
            self.Wallpaper.Source = if #self.Splashes > 0 then self.Splashes[math.random(#self.Splashes)]
                else 'textures/openmw_loading_logo.png'
        end

        if Resized or Stretch ~= self.LastStretch or Elapsed == self.WallpaperChangedAt then
            if #self.Splashes == 0 then
                local LogoSize = math.floor(math.min(Width, Height) / 4)
                self.Wallpaper.Size = self.LayoutVector.new(0, LogoSize, 0, LogoSize)
            elseif Stretch then
                self.Wallpaper.Size = self.Fill
            else
                -- The original Morrowind splash textures use a 4:3 display rectangle.
                local FittedWidth = math.min(Width, math.floor(Height * 4 / 3))
                local FittedHeight = math.min(Height, math.floor(Width * 3 / 4))
                self.Wallpaper.Size = self.LayoutVector.new(0, FittedWidth, 0, FittedHeight)
            end
        end
    end

    if self.LastText ~= Text or Resized then
        self.LastText = Text
        self.Label.Text = Text
        local PanelWidth = math.min(Width, math.max(300, self.FontService:MeasureText(Text).X + 40))
        self.Panel.Size = self.LayoutVector.new(0, PanelWidth, 0, 48)
    end

    if Centered ~= self.LastCentered then
        self.LastCentered = Centered
        self.Overlay.Padding = self.UI.Insets.new(0, 0, 0, if Centered then 0 else 8)
        self.Panel.GridAlignSelf = if Centered then self.Alignment.Center else self.Alignment.End
    end

    if self.LastProgress ~= Value then
        self.LastProgress = Value
        self.Progress.Size = self.LayoutVector.new(Value, 0, 1, 0)
    end

    self.LastWidth, self.LastHeight, self.LastStretch = Width, Height, Stretch
end

return LoadingScreen.new
