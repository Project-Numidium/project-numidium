local UI = OpenMW.UI
local GridTrack = UI.GridTrack
local LayoutVector = UI.LayoutVector
local Fill = LayoutVector.new(1, 0, 1, 0)
local VFSService = OpenMW.Services.VFSService
local Layout = require('scripts.omw-v2.ui.layout')
local Image = require('scripts.omw-v2.ui.morrowind.image')

local FallbackBorderTexture = 'textures/omw_menu_scroll_center_h.dds'

local function CreateBorderSegment(Edges, Path, Row, Column, TileHorizontal, TileVertical)
    local Texture = if VFSService.FileExists(Path) then Path else FallbackBorderTexture
    local Segment = Image.new(Edges, Texture, Fill, TileHorizontal, TileVertical)
    Segment.GridRow, Segment.GridColumn = Row, Column
    if Texture ~= Path then Segment.Opacity = .55 end
end

local function CreateBorder(Parent, Paths, Thickness, TileEdges)
    local Tracks = {GridTrack.Pixels(Thickness), GridTrack.Fraction(1), GridTrack.Pixels(Thickness)}
    local Edges = Layout.Grid(Parent, Tracks, Tracks)
    Edges.ContributesToContentSize = false
    CreateBorderSegment(Edges, Paths.Top, 1, 2, TileEdges)
    CreateBorderSegment(Edges, Paths.Bottom, 3, 2, TileEdges)
    CreateBorderSegment(Edges, Paths.Left, 2, 1, false, TileEdges)
    CreateBorderSegment(Edges, Paths.Right, 2, 3, false, TileEdges)
    CreateBorderSegment(Edges, Paths.TopLeft, 1, 1)
    CreateBorderSegment(Edges, Paths.TopRight, 1, 3)
    CreateBorderSegment(Edges, Paths.BottomLeft, 3, 1)
    CreateBorderSegment(Edges, Paths.BottomRight, 3, 3)
end

return table.freeze({new = CreateBorder})
