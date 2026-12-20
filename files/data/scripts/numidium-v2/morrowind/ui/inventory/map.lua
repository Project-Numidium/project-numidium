local UI = Numidium.UI
local Services = Numidium.Services
local MapService = Services.MapService
local MapController = require('scripts.numidium-v2.morrowind.map_controller')
local Theme = UI.Morrowind
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local View = require('scripts.numidium-v2.morrowind.ui.tooltips.view')
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)
local markerTextures = {
    Door = 'textures/door_icon.dds',
    Location = 'textures/door_icon.dds',
    Note = 'icons/map_marker_red.dds',
}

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
    self.PanX, self.PanY = 0, 0
    self.Tooltip = Theme.Tooltip.new(window.Root.Parent)
    self.View = View.new(self.Tooltip)

    local content = window.Root:FindFirstDescendantByName('InnerContent')
    self.Viewport = Layer(content)
    self.Viewport.Name = 'MapViewport'
    Image.new(self.Viewport, 'black', fill)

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
    self.Viewport.PointerDown:Connect(function(event) self:OnPress(event) end)
    self.Viewport.PointerMove:Connect(function(event) self:OnMove(event) end)
    self.Viewport.PointerUp:Connect(function() self.Drag = nil end)
    self.Viewport.InputCancelled:Connect(function() self.Drag = nil end)
    self.Viewport.PointerWheel:Connect(function(event) self:OnWheel(event) end)
    self:CreateEditor(window.Root, content)

    return self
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
    if event.ButtonName ~= 'Left' or not self.State or self.Pending or not self.Scale then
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

    self.Drag = {X = event.UiX - self.PanX, Y = event.UiY - self.PanY}
end

function Map:OnMove(event)
    if self.Drag then
        self.PanX = event.UiX - self.Drag.X
        self.PanY = event.UiY - self.Drag.Y
        self.Tooltip:Hide()
    end
end

function Map:OnWheel(event)
    if not self.State or not self.State.AllowZoom then
        return
    end

    local mode = if self.World then 'World' else 'Local'
    local old = self.Zoom[mode]
    local zoom = math.clamp(old * 1.08 ^ event.DeltaY, 0.25, 4)
    local size = self.Viewport.AbsoluteSize
    local pos = self.Viewport.AbsolutePosition
    local x = event.UiX - pos.X - size.X / 2
    local y = event.UiY - pos.Y - size.Y / 2

    self.Zoom[mode] = zoom
    self.PanX = x + (self.PanX - x) * zoom / old
    self.PanY = y + (self.PanY - y) * zoom / old
end

function Map:ToggleView()
    self.World = not self.World
    self.Toggle.Label.Text = if self.World then Translate('sLocal', 'Local') else Translate('sWorld', 'World')
    self.Revision = nil
end

function Map:LoadImages(state)
    if self.Images then
        self.Images:Destroy()
    end

    self.Images = Layer(self.Canvas)
    self.Images.Name = 'MapImages'
    self.MarkerKey = nil
    self.Pending = false

    if self.World then
        local base, overlay = MapService:GetWorldImage()

        if not base or not overlay then
            self.Pending = true
            return
        end

        self.Width, self.Height = overlay.Width, overlay.Height
        Image.new(self.Images, base, fill)
        Image.new(self.Images, overlay, fill).ZIndex = 1
        return
    end

    local width, height = state.Right - state.Left + 1, state.Bottom - state.Top + 1
    self.Width, self.Height = width, height

    for x = state.Left, state.Right do
        for y = state.Top, state.Bottom do
            local base, fog = MapService:GetTile(x, y)

            if base then
                local tile = UI.Frame.new()
                tile.Size = LayoutVector.new(1 / width, 0, 1 / height, 0)
                tile.Position = LayoutVector.new((x - state.Left) / width, 0, (state.Bottom - y) / height, 0)
                tile.Parent = self.Images

                Image.new(tile, base, fill)

                if state.Fog and fog then
                    Image.new(tile, fog, fill).ZIndex = 1
                end
            elseif x == math.floor(state.X) and y == math.floor(state.Y) then
                self.Pending = true
            end
        end
    end
end

function Map:RefreshMarkers(state)
    local key = if self.World then 'World' else self.Controller.VisibleMarkers

    if self.MarkerKey == key then
        return
    end

    if self.MarkerLayer then
        self.Tooltip:Hide()
        self.MarkerLayer:Destroy()
    end

    self.MarkerKey = key
    self.Markers = self.Controller:GetMarkers(self.World)
    self.MarkerLayer = Layer(self.Canvas)
    self.MarkerLayer.ZIndex = 2

    for _, marker in self.Markers do
        local size = if marker.Kind == 'Note' then 16 else 8
        local x = if self.World then marker.X else marker.X - state.Left
        local y = if self.World then marker.Y else state.Bottom + 1 - marker.Y
        local cell = UI.Frame.new()
        cell.Size = Pixels(size, size)
        cell.Position = LayoutVector.new(x / self.Width, -size / 2, y / self.Height, -size / 2)
        cell.Parent = self.MarkerLayer

        Image.new(cell, markerTextures[marker.Kind], fill)
        self.Tooltip:Bind(cell, function() self.View:RenderMessage(marker.Name) end)
    end
end

function Map:Update()
    local state = MapService:GetState()

    if not state then
        return
    end

    self.State = state
    if self.Window.Heading.Text ~= state.Name then
        self.Window.Heading.Text = state.Name
    end

    if self.Revision ~= state.Revision or self.Fog ~= state.Fog then
        self.PanX, self.PanY = 0, 0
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
    local scale = if self.World then self.Zoom.World else state.TileSize * self.Zoom.Local
    local x = if self.World then state.WorldX else state.X - state.Left
    local y = if self.World then state.WorldY else state.Bottom + 1 - state.Y

    self.Scale = scale
    self.Canvas.Size = Pixels(self.Width * scale, self.Height * scale)
    self.PanX = math.clamp(self.PanX, (x - self.Width) * scale, x * scale)
    self.PanY = math.clamp(self.PanY, (y - self.Height) * scale, y * scale)

    local centerX, centerY = size.X / 2 + self.PanX, size.Y / 2 + self.PanY
    self.Canvas.Position = Pixels(centerX - x * scale, centerY - y * scale)
    self.Arrow.Position = Pixels(centerX - 16, centerY - 16)
    self.Arrow.Rotation = math.deg(state.Heading)
    self:RefreshMarkers(state)
end

return table.freeze(Map)
