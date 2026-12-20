local UI = Numidium.UI
local Services = Numidium.Services
local MapService = Services.MapService
local MapController = require('scripts.numidium-v2.morrowind.map_controller')
local MapMarker = require('scripts.numidium-v2.morrowind.ui.inventory.map_marker')
local Theme = UI.Morrowind
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local View = require('scripts.numidium-v2.morrowind.ui.tooltips.view')
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)

local zoomStep = 1.08
local maxZoom = 4
local black = Numidium.Colors:FromHex('#000000')

local Map = {}
Map.__index = Map

local function Translate(key, fallback)
    return Services.L10NService:GetGameString(key, fallback)
end

local function Pixels(x, y)
    return LayoutVector.new(0, math.round(x), 0, math.round(y))
end

local function Layer(parent)
    local layer = UI.Frame.new()
    layer.Size = fill
    layer.Parent = parent

    return layer
end

function Map.new(window)
    local self = setmetatable({}, Map)
    self.Controller = MapController.new()
    self.World = false
    self.Zoom = {Local = 1, World = 1}
    self.Tooltip = Theme.Tooltip.new(window.Root.Parent)
    self.View = View.new(self.Tooltip)

    local content = window.Root:FindFirstDescendantByName('InnerContent')
    self.Viewport = Layer(content)
    self.Viewport.Name = 'MapViewport'
    self.Background = Image.new(self.Viewport, 'white', fill)
    self.Background.ColorTint = black

    self.Canvas = Layer(self.Viewport)
    self.Arrow = Image.new(self.Viewport, 'textures/compass.dds', Pixels(32, 32))
    self.Arrow.ZIndex = 3
    self.Arrow.Name = 'Compass'

    local controls = Layout.Row(content, 0, UI.Insets.new(0, 0, 10, 8))
    controls.Size = LayoutVector.new(0, 108, 0, 32)
    controls.Position = LayoutVector.new(1, -108, 1, -32)
    controls.FlexJustifyContent = Numidium.Enum.Justification.End
    controls.FlexAlignItems = Numidium.Enum.Alignment.End
    controls.ZIndex = 4
    self.Toggle = Controls.CreateButton(controls, Translate('sWorld', 'World'))
    self.Toggle.Root.Name = 'ToggleMap'

    self.Toggle.Activated:Connect(function() self:ToggleView() end)
    self:BindPan(self.Viewport)
    self.Viewport.PointerWheel:Connect(function(event) self:OnWheel(event) end)
    self:CreateEditor(window.Root, content)

    return self
end

function Map:BindPan(surface)
    surface.PointerDown:Connect(function(event) self:OnPress(event) end)
    surface.PointerMove:Connect(function(event) self:OnMove(event) end)
    surface.PointerUp:Connect(function() self.Drag = nil end)
    surface.InputCancelled:Connect(function() self.Drag = nil end)
end

function Map:CreateEditor(parent, content)
    self.Editor = Theme.MessageModal.new(parent, {Width = 310, Height = 148, Background = content})
    local body = Layout.Column(self.Editor.Content, 6, UI.Insets.new(6, 6, 6, 6))
    self.Note = UI.TextBox.new()
    self.Note.Name = 'MapNote'
    self.Note.FlexGrow = 1
    self.Note.Size = LayoutVector.new(1, 0, 0, 0)
    self.Note.MultiLine = true
    self.Note.Parent = body

    local actions = Layout.Row(body, 6)
    actions.Size = LayoutVector.new(1, 0, 0, 24)
    actions.FlexJustifyContent = Numidium.Enum.Justification.End

    self.Delete = Controls.CreateButton(actions, Translate('sDelete', 'Delete'))
    self.Delete.Activated:Connect(function() self:SaveNote('') end)
    Controls.CreateButton(actions, Translate('sCancel', 'Cancel')).Activated:Connect(function() self.Editor.Close() end)
    Controls.CreateButton(actions, Translate('sOK', 'OK')).Activated:Connect(function() self:SaveNote(self.Note.Text) end)
end

function Map:SaveNote(text)
    if #text <= 1024 and self.Editor.Close() then
        MapService:SetNote(self.NoteX, self.NoteY, text)
        self.MarkerKey = nil
    end
end

function Map:OnPress(event)
    if event.ButtonName ~= 'Left' or not self.Revision or self.Pending or not self.Scale then
        return
    end

    if event.Clicks == 2 and not self.World then
        self.Drag = nil
        self.Tooltip:Hide()

        local origin = self.Canvas.AbsolutePosition
        local x = (event.UiX - origin.X) / self.Scale + self.State.Left
        local y = self.State.Bottom + 1 - (event.UiY - origin.Y) / self.Scale
        local text = ''

        for _, marker in self.Markers do
            if marker.Kind == 'Note' and math.abs(marker.X - x) * self.Scale <= 8
                and math.abs(marker.Y - y) * self.Scale <= 8 then
                x, y = marker.X, marker.Y
                text = marker.Name
                break
            end
        end

        self.NoteX, self.NoteY = x, y
        self.Delete.Root.Visible = text ~= ''
        self.Note.Text = text
        self.Editor.Open(self.Note)
        return
    end

    self.Drag = {X = event.UiX, Y = event.UiY}
end

function Map:OnMove(event)
    if not self.Drag then
        return
    end

    local dx = event.UiX - self.Drag.X
    local dy = event.UiY - self.Drag.Y

    self.Drag.X, self.Drag.Y = event.UiX, event.UiY
    self:PositionCanvas(self.PlayerX + dx, self.PlayerY + dy)
    self.Tooltip:Hide()
end

function Map:MinimumZoom()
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

function Map:OnWheel(event)
    if not self.Revision or self.Pending or event.DeltaY == 0 then
        return
    end

    local mode = if self.World then 'World' else 'Local'
    local old = self.Zoom[mode]
    local zoom = math.clamp(old * zoomStep ^ event.DeltaY, self:MinimumZoom(), maxZoom)

    if zoom == old then
        return
    end

    local pos = self.Viewport.AbsolutePosition
    local x, y = event.UiX - pos.X, event.UiY - pos.Y
    local ratio = zoom / old

    self.Zoom[mode] = zoom
    self:PositionCanvas(x + (self.PlayerX - x) * ratio, y + (self.PlayerY - y) * ratio)
end

function Map:ToggleView()
    self.Drag = nil
    self.World = not self.World
    self.Toggle.Label.Text = if self.World then Translate('sLocal', 'Local') else Translate('sWorld', 'World')
    self.Revision = nil
end

function Map:LoadImages(state)
    if self.Images then
        self.Tooltip:Hide()
        self.Images:Destroy()
        self.MarkerLayer, self.NoteLayer = nil, nil
    end

    self.Images = Layer(self.Canvas)
    self.Images.Name = 'MapImages'
    self.MarkerKey = nil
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

    for x = state.Left, state.Right do
        for y = state.Top, state.Bottom do
            local base, fog = MapService:GetTile(x, y)

            if base then
                local size = LayoutVector.new(1 / width, 0, 1 / height, 0)
                local position = LayoutVector.new((x - state.Left) / width, 0, (state.Bottom - y) / height, 0)

                Image.new(self.Images, base, size).Position = position

                if state.Fog and fog then
                    Image.new(fogLayer, fog, size).Position = position
                end
            elseif x == math.floor(state.X) and y == math.floor(state.Y) then
                self.Pending = true
            end
        end
    end
end

function Map:RefreshMarkers(state)
    local grouped = self.World and self.Zoom.World < 1
    local key = if self.World then grouped else self.Controller.VisibleMarkers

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
        self:BindPan(widget.Root)
        self.Tooltip:Bind(widget.Root, function() self.View:RenderMessage(marker.Name) end)
        table.insert(self.MarkerWidgets, widget)
    end
end

local function CanvasOffset(viewSize, canvasSize, requested)
    if canvasSize <= viewSize then
        return math.round((viewSize - canvasSize) / 2)
    end

    return math.clamp(math.round(requested), viewSize - canvasSize, 0)
end

function Map:PositionCanvas(playerX, playerY)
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

    self.Scale = scale
    self.PlayerX, self.PlayerY = left + pointX, top + pointY
    self.Canvas.Size = Pixels(width, height)
    self.Canvas.Position = Pixels(left, top)
    self.Arrow.Position = Pixels(self.PlayerX - 16, self.PlayerY - 16)
end

function Map:Update()
    local state = MapService:GetState()

    if not state then
        return
    end

    local previous = self.State
    self.State = state

    if self.Window.Heading.Text ~= state.Name then
        self.Window.Heading.Text = state.Name
    end

    if self.Revision ~= state.Revision or self.Fog ~= state.Fog then
        self.Drag = nil
        self.PlayerX, self.PlayerY = nil, nil
        self.Fog = state.Fog
        self.Revision = state.Revision
        self:LoadImages(state)
    elseif self.Pending then
        self:LoadImages(state)
    end

    if self.Pending then
        return
    end

    local size = self.Viewport.AbsoluteSize
    local mode = if self.World then 'World' else 'Local'

    self.Zoom[mode] = math.clamp(self.Zoom[mode], self:MinimumZoom(), maxZoom)

    if not self.PlayerX or previous.X ~= state.X or previous.Y ~= state.Y then
        self:PositionCanvas(size.X / 2, size.Y / 2)
    elseif self.ViewWidth ~= size.X or self.ViewHeight ~= size.Y then
        self:PositionCanvas(self.PlayerX + (size.X - self.ViewWidth) / 2, self.PlayerY + (size.Y - self.ViewHeight) / 2)
    else
        self:PositionCanvas(self.PlayerX, self.PlayerY)
    end

    self.ViewWidth, self.ViewHeight = size.X, size.Y
    self.Arrow.Rotation = math.deg(state.Heading)
    self:RefreshMarkers(state)
end

return table.freeze(Map)
