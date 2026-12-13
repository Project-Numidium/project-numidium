local UI = OpenMW.UI
local GridTrack = UI.GridTrack
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)
local VFSService = OpenMW.Services.VFSService
local Layout = require('scripts.omw-v2.ui.layout')
local Image = require('scripts.omw-v2.ui.morrowind.image')

local fallbackBorderTexture = 'textures/omw_menu_scroll_center_h.dds'

local function CreateBorderSegment(edges, path, row, column, tileHorizontal, tileVertical)
    local texture = if VFSService.FileExists(path) then path else fallbackBorderTexture

    local segment = Image.new(edges, texture, fill, tileHorizontal, tileVertical)
    segment.GridRow, segment.GridColumn = row, column

    if texture ~= path then
        segment.Opacity = .55
    end
end

local function CreateBorder(parent, paths, thickness, tileEdges)
    local tracks = {GridTrack.Pixels(thickness), GridTrack.Fraction(1), GridTrack.Pixels(thickness)}

    local edges = Layout.Grid(parent, tracks, tracks)
    edges.ContributesToContentSize = false

    CreateBorderSegment(edges, paths.Top, 1, 2, tileEdges)
    CreateBorderSegment(edges, paths.Bottom, 3, 2, tileEdges)
    CreateBorderSegment(edges, paths.Left, 2, 1, false, tileEdges)
    CreateBorderSegment(edges, paths.Right, 2, 3, false, tileEdges)
    CreateBorderSegment(edges, paths.TopLeft, 1, 1)
    CreateBorderSegment(edges, paths.TopRight, 1, 3)
    CreateBorderSegment(edges, paths.BottomLeft, 3, 1)
    CreateBorderSegment(edges, paths.BottomRight, 3, 3)
end

return table.freeze({new = CreateBorder})
