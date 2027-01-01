local UI = Numidium.UI
local MapService = Numidium.MorrowindServices.MapService
local LayoutVector = UI.LayoutVector
local MapMarker = require('scripts.numidium-v2.morrowind.ui.map.marker')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local fill = LayoutVector.new(1, 0, 1, 0)
local black = Numidium.Colors:FromHex('#000000')
local maxZoom = 4

local MapCanvas = {}
MapCanvas.__index = MapCanvas

local function Pixels(x, y)
    return LayoutVector.new(0, math.round(x), 0, math.round(y))
end

local function Layer(parent)
    local layer = UI.Frame.new()
    layer.Size = fill
    layer.Parent = parent

    return layer
end

function MapCanvas.new(parent, controller, options)
    local self = setmetatable({}, MapCanvas)
    self.Controller = controller
    self.FixedZoom = options.FixedZoom
    self.BindMarker = options.BindMarker
    self.Tooltip = options.Tooltip
    self.World = false
    self.Zoom = {Local = self.FixedZoom or 1, World = 1}

    self.Viewport = Layer(parent)
    self.Viewport.Name = 'MapViewport'
    self.Background = Image.new(self.Viewport, 'white', fill)
    self.Background.ColorTint = black

    self.Canvas = Layer(self.Viewport)
    self.Arrow = Image.new(self.Viewport, 'textures/compass.dds', Pixels(32, 32))
    self.Arrow.ZIndex = 3
    self.Arrow.Name = 'Compass'

    return self
end

function MapCanvas:MinimumZoom()
    local size = self.Viewport.AbsoluteSize
    local fitX = size.X / self.Width
    local fitY = size.Y / self.Height

    if self.World then
        -- The entire world should fit at the furthest zoom.
        return math.min(fitX, fitY, maxZoom)
    end

    -- A local tile must cover the viewport with its neighbors and stay at
    -- least as detailed as a world tile at the closest world zoom.
    local detail = (self.State.WorldTileSize or 0) * maxZoom
    return math.min(math.max(fitX, fitY, detail) / self.State.TileSize, maxZoom)
end

function MapCanvas:LoadImages(state)
    if self.Images then
        self.Tooltip:Hide()
        self.Images:Destroy()
        self.MarkerLayer, self.NoteLayer = nil, nil
    end

    self.Images = Layer(self.Canvas)
    self.Images.Name = 'MapImages'
    self.MarkerKey = nil
    self.MagicLayer = nil
    self.MagicKey = nil
    self.Pending = false

    if self.World then
        local base, overlay, background = MapService:GetWorldImage()

        if not base or not overlay then
            self.Pending = true
            return
        end

        self.Background.ColorTint = background
        self.Width, self.Height = overlay.Width, overlay.Height
        Image.new(self.Images, base, fill)
        Image.new(self.Images, overlay, fill).ZIndex = 1
        return
    end

    self.Background.ColorTint = black

    local width, height = state.Right - state.Left + 1, state.Bottom - state.Top + 1
    self.Width, self.Height = width, height

    -- Local doors fade under the fog. Player notes sit above it.
    local fogLayer = Layer(self.Images)
    fogLayer.ZIndex = 2

    local bounds = self.TileBounds

    for x = bounds.Left, bounds.Right do
        for y = bounds.Top, bounds.Bottom do
            local base, fog = MapService:GetTile(x, y)

            if base then
                local size = LayoutVector.new(1 / width, 0, 1 / height, 0)
                local position = LayoutVector.new((x - state.Left) / width, 0, (state.Bottom - y) / height, 0)

                Image.new(self.Images, base, size).Position = position

                if self.Fog and fog then
                    Image.new(fogLayer, fog, size).Position = position
                end
            elseif x == math.floor(state.X) and y == math.floor(state.Y) then
                self.Pending = true
            end
        end
    end
end

function MapCanvas:RefreshMarkers(state)
    if not self.World and self.MagicKey ~= self.Controller.MagicMarkers then
        self:RefreshMagic(state)
    end

    local grouped = self.World and self.Zoom.World < 1
    local key = if self.World then grouped else self.Controller.MarkerVersion

    if self.MarkerKey == key then
        if self.World and self.MarkerZoom ~= self.Zoom.World then
            self.MarkerZoom = self.Zoom.World

            for _, widget in self.MarkerWidgets do
                widget:SetZoom(self.MarkerZoom)
            end
        end

        return
    end

    self.Tooltip:Hide()

    if self.MarkerLayer then
        self.MarkerLayer:Destroy()
        self.NoteLayer:Destroy()
    end

    self.MarkerKey = key
    self.MarkerZoom = self.Zoom.World
    self.Markers = self.Controller:GetMarkers(self.World, grouped)
    self.MarkerWidgets = {}

    self.MarkerLayer = Layer(self.Images)
    self.MarkerLayer.ZIndex = if self.World then 2 else 1

    self.NoteLayer = Layer(self.Images)
    self.NoteLayer.ZIndex = 3

    for _, marker in self.Markers do
        local x = if self.World then marker.X else marker.X - state.Left
        local y = if self.World then marker.Y else state.Bottom + 1 - marker.Y
        local parent = if marker.Kind == 'Note' then self.NoteLayer else self.MarkerLayer
        local widget = MapMarker.new(parent, marker, x / self.Width, y / self.Height)

        widget:SetZoom(self.MarkerZoom)
        self.BindMarker(widget.Root, marker.Name)
        table.insert(self.MarkerWidgets, widget)
    end
end

-- Detection moves more frequently than notes and doors. Keep their hover state intact.
function MapCanvas:RefreshMagic(state)
    if self.MagicLayer then
        self.MagicLayer:Destroy()
    end

    self.MagicKey = self.Controller.MagicMarkers
    self.MagicLayer = Layer(self.Images)
    self.MagicLayer.ZIndex = 4

    for _, marker in self.MagicKey do
        local x, y = MapService:ProjectLocal(marker.X, marker.Y)

        if x and x >= state.Left and x < state.Right + 1 and y >= state.Top and y < state.Bottom + 1 then
            local u = (x - state.Left) / self.Width
            local v = (state.Bottom + 1 - y) / self.Height

            MapMarker.new(self.MagicLayer, marker, u, v):SetZoom(1)
        end
    end
end

local function CanvasOffset(viewSize, canvasSize, requested)
    if canvasSize <= viewSize then
        return math.round((viewSize - canvasSize) / 2)
    end

    return math.clamp(math.round(requested), viewSize - canvasSize, 0)
end

function MapCanvas:PositionCanvas(playerX, playerY)
    local state = self.State
    local size = self.Viewport.AbsoluteSize
    local scale = if self.World then self.Zoom.World else state.TileSize * self.Zoom.Local
    local width, height = math.round(self.Width * scale), math.round(self.Height * scale)
    local x = if self.World then state.WorldX else state.X - state.Left
    local y = if self.World then state.WorldY else state.Bottom + 1 - state.Y

    -- Use the same rounded canvas dimensions as the marker layer.
    local pointX, pointY = x * width / self.Width, y * height / self.Height
    local left = CanvasOffset(size.X, width, playerX - pointX)
    local top = CanvasOffset(size.Y, height, playerY - pointY)

    if self.FixedZoom then
        -- The HUD always centers the player, including near the edge of an interior.
        left, top = math.round(playerX - pointX), math.round(playerY - pointY)
    end

    self.Scale = scale
    self.PlayerX, self.PlayerY = left + pointX, top + pointY
    self.Canvas.Size = Pixels(width, height)
    self.Canvas.Position = Pixels(left, top)
    self.Arrow.Position = Pixels(self.PlayerX - 16, self.PlayerY - 16)
end

function MapCanvas:GetTileBounds(state, size)
    if not self.FixedZoom then
        return state
    end

    -- Request just the tiles under the HUD, including any seam we straddle.
    local scale = state.TileSize * self.FixedZoom
    local dx, dy = size.X / (2 * scale), size.Y / (2 * scale)

    return {
        Left = math.max(state.Left, math.floor(state.X - dx)),
        Right = math.min(state.Right, math.floor(state.X + dx)),
        Top = math.max(state.Top, math.floor(state.Y - dy)),
        Bottom = math.min(state.Bottom, math.floor(state.Y + dy)),
    }
end

function MapCanvas:Update(state)
    local previous = self.State
    local size = self.Viewport.AbsoluteSize
    local fog = if self.FixedZoom then state.HudFog else state.Fog
    local bounds = self:GetTileBounds(state, size)
    local old = self.TileBounds

    self.State = state
    self.TileBounds = bounds

    if self.Revision ~= state.Revision or self.Fog ~= fog then
        self.PlayerX, self.PlayerY = nil, nil
        self.Fog = fog
        self.Revision = state.Revision
        self:LoadImages(state)
    elseif self.Pending or bounds.Left ~= old.Left or bounds.Right ~= old.Right
        or bounds.Top ~= old.Top or bounds.Bottom ~= old.Bottom then
        self:LoadImages(state)
    end

    if self.Pending then
        return
    end

    local mode = if self.World then 'World' else 'Local'

    if not self.FixedZoom then
        self.Zoom[mode] = math.clamp(self.Zoom[mode], self:MinimumZoom(), maxZoom)
    end

    if not self.PlayerX or previous.X ~= state.X or previous.Y ~= state.Y then
        self:PositionCanvas(size.X / 2, size.Y / 2)
    elseif self.ViewWidth ~= size.X or self.ViewHeight ~= size.Y then
        self:PositionCanvas(self.PlayerX + (size.X - self.ViewWidth) / 2, self.PlayerY + (size.Y - self.ViewHeight) / 2)
    elseif not self.FixedZoom then
        self:PositionCanvas(self.PlayerX, self.PlayerY)
    end

    self.ViewWidth, self.ViewHeight = size.X, size.Y

    if self.Heading ~= state.Heading then
        self.Heading = state.Heading
        self.Arrow.Rotation = math.deg(state.Heading)
    end

    self:RefreshMarkers(state)
end

return table.freeze(MapCanvas)
