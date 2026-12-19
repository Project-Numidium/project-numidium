local UI = Numidium.UI
local GridTrack = UI.GridTrack
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)
local VFSService = Numidium.Services.VFSService
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')

local fallbackBorderTexture = 'textures/numidium_menu_scroll_center_h.dds'

local Border = {}

function Border.new(parent, paths, thickness, tileEdges)
    local tracks = {GridTrack.Pixels(thickness), GridTrack.Fraction(1), GridTrack.Pixels(thickness)}

    local edges = Layout.Grid(parent, tracks, tracks)
    edges.ContributesToContentSize = false

    Border.CreateSegment(edges, paths.Top, 1, 2, tileEdges)
    Border.CreateSegment(edges, paths.Bottom, 3, 2, tileEdges)
    Border.CreateSegment(edges, paths.Left, 2, 1, false, tileEdges)
    Border.CreateSegment(edges, paths.Right, 2, 3, false, tileEdges)
    Border.CreateSegment(edges, paths.TopLeft, 1, 1)
    Border.CreateSegment(edges, paths.TopRight, 1, 3)
    Border.CreateSegment(edges, paths.BottomLeft, 3, 1)
    Border.CreateSegment(edges, paths.BottomRight, 3, 3)
end

function Border.CreateSegment(edges, path, row, column, tileHorizontal, tileVertical)
    local texture = if VFSService.FileExists(path) then path else fallbackBorderTexture

    local segment = Image.new(edges, texture, fill, tileHorizontal, tileVertical)
    segment.GridRow, segment.GridColumn = row, column

    if texture ~= path then
        segment.Opacity = .55
    end
end

return table.freeze({new = Border.new})
