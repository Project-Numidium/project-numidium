--- This file is used for the Morrowind loading screens and gets ran before 
-- other script contexts are loaded and ready so it is standalone. The OpenMW namespace is added as
-- a function parameter and not available in the global Luau scope. It runs in a different loaded library directory
-- so you can't require() scripts from here either.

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

return function(OpenMW, splashPaths)
    local ui = OpenMW.UI
    local enum = OpenMW.Enum
    local fonts = OpenMW.Services.FontService
    local alignment = enum.Alignment
    local size = ui.LayoutVector.new
    local fraction, pixels = ui.GridTrack.Fraction, ui.GridTrack.Pixels
    local fill = size(1, 0, 1, 0)
    local stretchTracks = {fraction(1)}
    local extensions = {tga = true, dds = true, ktx = true, png = true, bmp = true, jpeg = true, jpg = true}
    local splashes = {}
    for _, path in splashPaths do
        if extensions[path:match('%.([^./]+)$')] then
            table.insert(splashes, path)
        end
    end

    local function grid(parent, columns, rows, padding)
        local item = ui.Grid.new()
        item.Size = fill
        item.GridTemplateColumns = columns
        item.GridTemplateRows = rows
        if padding then item.Padding = padding end
        item.Parent = parent
        return item
    end

    local function image(parent, source, zIndex)
        local item = ui.ImageLabel.new()
        item.Size = fill
        item.Source = source
        item.ZIndex = zIndex
        item.Parent = parent
        return item
    end

    local function borderedGrid(parent, textures, thickness)
        local tracks = {pixels(thickness), fraction(1), pixels(thickness)}
        local frame = grid(parent, tracks, tracks)
        local function piece(source, row, column, tileHorizontal, tileVertical)
            local item = image(frame, source, 0)
            item.GridRow, item.GridColumn = row, column
            if tileHorizontal then item.TileHorizontal = true end
            if tileVertical then item.TileVertical = true end
        end
        piece(textures.Top, 1, 2, true)
        piece(textures.Bottom, 3, 2, true)
        piece(textures.Left, 2, 1, false, true)
        piece(textures.Right, 2, 3, false, true)
        piece(textures.TopLeft, 1, 1)
        piece(textures.TopRight, 1, 3)
        piece(textures.BottomLeft, 3, 1)
        piece(textures.BottomRight, 3, 3)

        local body = ui.Frame.new()
        body.Size = fill
        body.GridRow, body.GridColumn = 2, 2
        body.Parent = frame
        return frame, body
    end

    image(ui.Root, 'black', 0)
    local art = grid(ui.Root, stretchTracks, stretchTracks)
    art.ZIndex = 1

    local wallpaper = image(art, '', 0)
    wallpaper.GridJustifySelf, wallpaper.GridAlignSelf = alignment.Center, alignment.Center

    local scene = image(ui.Root, '', 2)

    local overlay = grid(ui.Root, stretchTracks, stretchTracks, ui.Insets.new(0, 0, 0, 8))
    overlay.ZIndex = 3

    local panel, panelBody = borderedGrid(overlay, panelBorder, 4)
    panel.GridJustifySelf = alignment.Center

    image(panelBody, 'black', 0).Opacity = .86

    local fields = grid(panelBody, stretchTracks, {pixels(18), pixels(3), pixels(6)}, ui.Insets.new(16, 5, 16, 0))
    fields.ZIndex = 1

    local label = ui.TextLabel.new()
    label.TextAlignH, label.TextAlignV = alignment.Center, alignment.Center
    label.TextColor = OpenMW.Colors:FromRGB(202, 165, 96)
    label.Parent = fields

    local track, channel = borderedGrid(fields, trackBorder, 2)
    track.GridRow = 3

    local progress = image(channel, 'white', 0)
    progress.ColorTint = OpenMW.Colors:FromRGB(0, 160, 163)

    local wallpaperChangedAt
    local lastWidth, lastHeight, lastStretch, lastText, lastCentered, lastProgress, lastScene
    return function(text, value, elapsed, centered, stretch, capturedScene)
        if text == nil then
            wallpaperChangedAt = nil
            return
        end

        local width, height = ui.GetViewportSize()
        local resized = width ~= lastWidth or height ~= lastHeight
        if capturedScene ~= lastScene then
            lastScene = capturedScene
            scene.Source = capturedScene
        end
        scene.Visible = capturedScene ~= nil
        art.Visible = capturedScene == nil
        if not capturedScene then
            if wallpaperChangedAt == nil or elapsed - wallpaperChangedAt >= 5 then
                wallpaperChangedAt = elapsed
                wallpaper.Source = if #splashes > 0 then splashes[math.random(#splashes)]
                    else 'textures/openmw_loading_logo.png'
            end

            if resized or stretch ~= lastStretch or elapsed == wallpaperChangedAt then
                if #splashes == 0 then
                    local logoSize = math.floor(math.min(width, height) / 4)
                    wallpaper.Size = size(0, logoSize, 0, logoSize)
                elseif stretch then
                    wallpaper.Size = fill
                else
                    -- The original Morrowind splash textures use a 4:3 display rectangle.
                    local fittedWidth = math.min(width, math.floor(height * 4 / 3))
                    local fittedHeight = math.min(height, math.floor(width * 3 / 4))
                    wallpaper.Size = size(0, fittedWidth, 0, fittedHeight)
                end
            end
        end

        if lastText ~= text or resized then
            lastText = text
            label.Text = text
            local panelWidth = math.min(width, math.max(300, fonts:MeasureText(text).X + 40))
            panel.Size = size(0, panelWidth, 0, 48)
        end

        if centered ~= lastCentered then
            lastCentered = centered
            overlay.Padding = ui.Insets.new(0, 0, 0, if centered then 0 else 8)
            panel.GridAlignSelf = if centered then alignment.Center else alignment.End
        end

        if lastProgress ~= value then
            lastProgress = value
            progress.Size = size(value, 0, 1, 0)
        end

        lastWidth, lastHeight, lastStretch = width, height, stretch
    end
end
