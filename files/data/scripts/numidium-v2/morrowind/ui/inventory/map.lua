local UI = Numidium.UI
local Services = Numidium.Services
local MapService = Numidium.MorrowindServices.MapService
local MapCanvas = require('scripts.numidium-v2.morrowind.ui.map.canvas')
local Theme = UI.Morrowind
local Layout = require('scripts.numidium-v2.ui.layout')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local View = require('scripts.numidium-v2.morrowind.ui.tooltips.view')
local LayoutVector = UI.LayoutVector
local zoomStep = 1.08
local maxZoom = 4

local Map = {}
Map.__index = Map

local function Translate(key, fallback)
    return Services.L10NService:GetGameString(key, fallback)
end

function Map.new(window, controller)
    local self = setmetatable({}, Map)
    self.Controller = controller
    self.Tooltip = Theme.Tooltip.new(window.Root.Parent)
    self.View = View.new(self.Tooltip)

    local content = window.Root:FindFirstDescendantByName('InnerContent')
    self.Map = MapCanvas.new(content, controller, {
        Tooltip = self.Tooltip,
        BindMarker = function(root, name) self:BindMarker(root, name) end,
    })

    local controls = Layout.Row(content, 0, UI.Insets.new(0, 0, 10, 8))
    controls.Size = LayoutVector.new(0, 108, 0, 32)
    controls.Position = LayoutVector.new(1, -108, 1, -32)
    controls.FlexJustifyContent = Numidium.Enum.Justification.End
    controls.FlexAlignItems = Numidium.Enum.Alignment.End
    controls.ZIndex = 4
    self.Toggle = Controls.CreateButton(controls, Translate('sWorld', 'World'))
    self.Toggle.Root.Name = 'ToggleMap'

    self.Toggle.Activated:Connect(function() self:ToggleView() end)
    self:BindPan(self.Map.Viewport)
    self.Map.Viewport.PointerWheel:Connect(function(event) self:OnWheel(event) end)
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
        self.Controller:RefreshNotes()
    end
end

function Map:OnPress(event)
    if event.ButtonName ~= 'Left' or not self.Map.Revision or self.Map.Pending or not self.Map.Scale then
        return
    end

    if event.Clicks == 2 and not self.Map.World then
        self.Drag = nil
        self.Tooltip:Hide()

        local origin = self.Map.Canvas.AbsolutePosition
        local x = (event.UiX - origin.X) / self.Map.Scale + self.Map.State.Left
        local y = self.Map.State.Bottom + 1 - (event.UiY - origin.Y) / self.Map.Scale
        local text = ''

        for _, marker in self.Map.Markers do
            if marker.Kind == 'Note' and math.abs(marker.X - x) * self.Map.Scale <= 8
                and math.abs(marker.Y - y) * self.Map.Scale <= 8 then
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
    self.Map:PositionCanvas(self.Map.PlayerX + dx, self.Map.PlayerY + dy)
    self.Tooltip:Hide()
end

function Map:OnWheel(event)
    if not self.Map.Revision or self.Map.Pending or event.DeltaY == 0 then
        return
    end

    local mode = if self.Map.World then 'World' else 'Local'
    local old = self.Map.Zoom[mode]
    local zoom = math.clamp(old * zoomStep ^ event.DeltaY, self.Map:MinimumZoom(), maxZoom)

    if zoom == old then
        return
    end

    local pos = self.Map.Viewport.AbsolutePosition
    local x, y = event.UiX - pos.X, event.UiY - pos.Y
    local ratio = zoom / old

    self.Map.Zoom[mode] = zoom
    self.Map:PositionCanvas(x + (self.Map.PlayerX - x) * ratio, y + (self.Map.PlayerY - y) * ratio)
end

function Map:ToggleView()
    self.Drag = nil
    self.Map.World = not self.Map.World
    self.Toggle.Label.Text = if self.Map.World then Translate('sLocal', 'Local') else Translate('sWorld', 'World')
    self.Map.Revision = nil
end

function Map:BindMarker(root, name)
    self:BindPan(root)
    self.Tooltip:Bind(root, function() self.View:RenderMessage(name) end)
end

function Map:Update()
    local state = self.Controller.State

    if not state then
        return
    end

    if self.Window.Heading.Text ~= state.Name then
        self.Window.Heading.Text = state.Name
    end

    if self.Map.Revision ~= state.Revision then
        self.Drag = nil
    end

    self.Map:Update(state)
end

return table.freeze(Map)
