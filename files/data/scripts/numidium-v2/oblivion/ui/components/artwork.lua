local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')

local Artwork = {}

local function Layout(xScale, x, yScale, y)
    return LayoutVector.new(xScale, math.round(x), yScale, math.round(y))
end

local function Place(widget, x, y, width, height)
    widget.Position = Layout(0, x, 0, y)
    widget.Size = Layout(0, width, 0, height)
end

local function Image(parent, texture, x, y, width, height)
    local image = UI.ImageLabel.new()
    image.Source = texture.Source
    Place(image, x, y, width, height)
    image.Parent = parent
    return image
end

-- A child image is clipped to its frame. Keep the original texel scale and
-- repeat long strips without stretching the border or its corner details.
local function Region(parent, texture, scale, x, y, width, height, cropX, cropY)
    local clip = UI.Frame.new()
    Place(clip, x, y, width, height)
    clip.Parent = parent

    local tileWidth = math.max(1, math.round(texture.Width * scale))
    local tileHeight = math.max(1, math.round(texture.Height * scale))

    for top = -(cropY or 0), height - 1, tileHeight do
        for left = -(cropX or 0), width - 1, tileWidth do
            Image(clip, texture, left, top, tileWidth, tileHeight)
        end
    end
end

Artwork.Layout = Layout
Artwork.Place = Place
Artwork.Image = Image
Artwork.Region = Region

function Artwork.Panel(parent, width, height, scale)
    local edge = math.round(44 * scale)
    local offset = math.round(64 * scale)
    local right, bottom = width - edge, height - edge
    local innerWidth, innerHeight = width - edge * 2, height - edge * 2

    Image(parent, Theme.Paper, edge, edge, innerWidth, innerHeight)
    Region(parent, Theme.Horizontal, scale, edge, 0, innerWidth, edge)
    Region(parent, Theme.Horizontal, scale, edge, bottom, innerWidth, edge, 0, offset)
    Region(parent, Theme.Vertical, scale, 0, edge, edge, innerHeight)
    Region(parent, Theme.Vertical, scale, right, edge, edge, innerHeight, offset, 0)
    Region(parent, Theme.Corners, scale, 0, 0, edge, edge)
    Region(parent, Theme.Corners, scale, right, 0, edge, edge, offset, 0)
    Region(parent, Theme.Corners, scale, 0, bottom, edge, edge, 0, offset)
    Region(parent, Theme.Corners, scale, right, bottom, edge, edge, offset, offset)
end

function Artwork.Selection(parent, width, height, scale)
    -- button_floating.xml overlaps the end cap with the paper strip.
    local cap = math.min(width, math.round(104 * scale))

    Region(parent, Theme.Selection, scale, 0, 0, width - math.round(10 * scale), height)
    Region(parent, Theme.SelectionEnd, scale, width - cap, 0, cap, height, math.round(104 * scale) - cap)
end

function Artwork.Focus(parent, width, height, scale)
    local focus = Theme.Focus
    local left, top = math.round(8 * scale), math.round(9 * scale)
    local right, bottom = width - math.round(12 * scale), height - math.round(14 * scale)
    local w, h = right - left, bottom - top

    Image(parent, focus.Center, left, top, w, h)
    Region(parent, focus.Top, scale, left, 0, w, top)
    Region(parent, focus.Bottom, scale, left, bottom, w, height - bottom)
    Region(parent, focus.Left, scale, 0, top, left, h)
    Region(parent, focus.Right, scale, right, top, width - right, h)
    Region(parent, focus.TopLeft, scale, 0, 0, left * 2, top * 2)
    Region(parent, focus.TopRight, scale, right - left, 0, width - right + left, top)
    Region(parent, focus.BottomLeft, scale, 0, bottom - left, left, height - bottom + left)
    Region(parent, focus.BottomRight, scale, right, bottom, width - right, height - bottom)
    Region(parent, focus.FadeRight, scale, right - math.round(2 * scale), bottom - left, left, left)
    Region(parent, focus.FadeBottom, scale, right - left, bottom, left, left)
end

return table.freeze(Artwork)
