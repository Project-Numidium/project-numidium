-- Runs before regular scripts load. The engine supplies OpenMW directly and require is unavailable.

local panelBorder = {
    Top = 'textures/menu_thick_border_top.dds',
    Bottom = 'textures/menu_thick_border_bottom.dds',
    Left = 'textures/menu_thick_border_left.dds',
    Right = 'textures/menu_thick_border_right.dds',
    TopLeft = 'textures/menu_thick_border_top_left_corner.dds',
    TopRight = 'textures/menu_thick_border_top_right_corner.dds',
    BottomLeft = 'textures/menu_thick_border_bottom_left_corner.dds',
    BottomRight = 'textures/menu_thick_border_bottom_right_corner.dds',
}

local trackBorder = {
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

function LoadingScreen.new(openMW, splashPaths)
    if not openMW.Services.ContentService.HasFile('Morrowind.esm') then
        return nil
    end

    local self = setmetatable({}, LoadingScreen)
    self.UI = openMW.UI

    local Enum = openMW.Enum
    self.FontService = openMW.Services.FontService
    self.Alignment = Enum.Alignment
    self.LayoutVector = self.UI.LayoutVector
    self.GridTrack = self.UI.GridTrack
    self.Fill = self.LayoutVector.new(1, 0, 1, 0)

    local stretchTracks = {self.GridTrack.Fraction(1)}
    local extensions = {tga = true, dds = true, ktx = true, png = true, bmp = true, jpeg = true, jpg = true}

    self.Splashes = {}

    for _, path in splashPaths do
        if extensions[path:match('%.([^./]+)$')] then
            table.insert(self.Splashes, path)
        end
    end

    self:CreateImageLabel(self.UI.Root, 'black', 0)

    self.Art = self:CreateGrid(self.UI.Root, stretchTracks, stretchTracks)
    self.Art.ZIndex = 1

    self.Wallpaper = self:CreateImageLabel(self.Art, '', 0)
    self.Wallpaper.GridJustifySelf, self.Wallpaper.GridAlignSelf = self.Alignment.Center, self.Alignment.Center

    self.Scene = self:CreateImageLabel(self.UI.Root, '', 2)

    self.Overlay = self:CreateGrid(self.UI.Root, stretchTracks, stretchTracks, self.UI.Insets.new(0, 0, 0, 8))
    self.Overlay.ZIndex = 3

    local panelBody

    self.Panel, panelBody = self:CreateBorderedGrid(self.Overlay, panelBorder, 4)
    self.Panel.GridJustifySelf = self.Alignment.Center

    self:CreateImageLabel(panelBody, 'black', 0).Opacity = .86

    local fields = self:CreateGrid(panelBody, stretchTracks,
        {self.GridTrack.Pixels(18), self.GridTrack.Pixels(3), self.GridTrack.Pixels(6)},
        self.UI.Insets.new(16, 5, 16, 0))
    fields.ZIndex = 1

    self.Label = self.UI.TextLabel.new()
    self.Label.TextAlignH, self.Label.TextAlignV = self.Alignment.Center, self.Alignment.Center
    self.Label.TextColor = openMW.Colors:FromRGB(202, 165, 96)
    self.Label.Parent = fields

    local track, channel = self:CreateBorderedGrid(fields, trackBorder, 2)
    track.GridRow = 3

    self.Progress = self:CreateImageLabel(channel, 'white', 0)
    self.Progress.ColorTint = openMW.Colors:FromRGB(0, 160, 163)

    return function(text, value, elapsed, centered, stretch, capturedScene)
        self:Update(text, value, elapsed, centered, stretch, capturedScene)
    end
end

function LoadingScreen:CreateGrid(parent, columns, rows, padding)
    local item = self.UI.Grid.new()
    item.Size = self.Fill
    item.GridTemplateColumns = columns
    item.GridTemplateRows = rows

    if padding then
        item.Padding = padding
    end

    item.Parent = parent

    return item
end

function LoadingScreen:CreateImageLabel(parent, source, zIndex)
    local item = self.UI.ImageLabel.new()
    item.Size = self.Fill
    item.Source = source
    item.ZIndex = zIndex
    item.Parent = parent

    return item
end

function LoadingScreen:CreateBorderSegment(frame, source, row, column, tileHorizontal, tileVertical)
    local item = self:CreateImageLabel(frame, source, 0)
    item.GridRow, item.GridColumn = row, column

    if tileHorizontal then
        item.TileHorizontal = true
    end

    if tileVertical then
        item.TileVertical = true
    end
end

function LoadingScreen:CreateBorderedGrid(parent, textures, thickness)
    local tracks = {self.GridTrack.Pixels(thickness), self.GridTrack.Fraction(1), self.GridTrack.Pixels(thickness)}
    local frame = self:CreateGrid(parent, tracks, tracks)

    self:CreateBorderSegment(frame, textures.Top, 1, 2, true)
    self:CreateBorderSegment(frame, textures.Bottom, 3, 2, true)
    self:CreateBorderSegment(frame, textures.Left, 2, 1, false, true)
    self:CreateBorderSegment(frame, textures.Right, 2, 3, false, true)
    self:CreateBorderSegment(frame, textures.TopLeft, 1, 1)
    self:CreateBorderSegment(frame, textures.TopRight, 1, 3)
    self:CreateBorderSegment(frame, textures.BottomLeft, 3, 1)
    self:CreateBorderSegment(frame, textures.BottomRight, 3, 3)

    local body = self.UI.Frame.new()
    body.Size = self.Fill
    body.GridRow, body.GridColumn = 2, 2
    body.Parent = frame

    return frame, body
end

function LoadingScreen:Update(text, value, elapsed, centered, stretch, capturedScene)
    if text == nil then
        self.WallpaperChangedAt = nil
        return
    end

    local width, height = self.UI.GetViewportSize()
    local resized = width ~= self.LastWidth or height ~= self.LastHeight

    if capturedScene ~= self.LastScene then
        self.LastScene = capturedScene
        self.Scene.Source = capturedScene
    end

    self.Scene.Visible = capturedScene ~= nil
    self.Art.Visible = capturedScene == nil

    if not capturedScene then
        if self.WallpaperChangedAt == nil or elapsed - self.WallpaperChangedAt >= 5 then
            self.WallpaperChangedAt = elapsed

            self.Wallpaper.Source = if #self.Splashes > 0 then self.Splashes[math.random(#self.Splashes)] else 'textures/openmw_loading_logo.png'
        end

        if resized or stretch ~= self.LastStretch or elapsed == self.WallpaperChangedAt then
            if #self.Splashes == 0 then
                local logoSize = math.floor(math.min(width, height) / 4)
                self.Wallpaper.Size = self.LayoutVector.new(0, logoSize, 0, logoSize)
            elseif stretch then
                self.Wallpaper.Size = self.Fill
            else
                -- The original Morrowind splash textures use a 4:3 display rectangle.
                local fittedWidth = math.min(width, math.floor(height * 4 / 3))
                local fittedHeight = math.min(height, math.floor(width * 3 / 4))
                self.Wallpaper.Size = self.LayoutVector.new(0, fittedWidth, 0, fittedHeight)
            end
        end
    end

    if self.LastText ~= text or resized then
        self.LastText = text
        self.Label.Text = text

        local panelWidth = math.min(width, math.max(300, self.FontService:MeasureText(text).X + 40))
        self.Panel.Size = self.LayoutVector.new(0, panelWidth, 0, 48)
    end

    if centered ~= self.LastCentered then
        self.LastCentered = centered

        if centered then
            self.Overlay.Padding = self.UI.Insets.new(0, 0, 0, 0)
            self.Panel.GridAlignSelf = self.Alignment.Center
        else
            self.Overlay.Padding = self.UI.Insets.new(0, 0, 0, 8)
            self.Panel.GridAlignSelf = self.Alignment.End
        end
    end

    if self.LastProgress ~= value then
        self.LastProgress = value
        self.Progress.Size = self.LayoutVector.new(value, 0, 1, 0)
    end

    self.LastWidth, self.LastHeight, self.LastStretch = width, height, stretch
end

return LoadingScreen.new
