local Services = Numidium.Services
local MapService = Services.MapService
local Controller = require('scripts.numidium-v2.morrowind.ui.inventory.controller')
local controller = Controller.new()
local map = controller.Windows.Panels[3]
local frame = 0
local resumed = false

controller:Mount()

local function HasLocation(name)
    for _, location in MapService:GetLocations() do
        if location.Name == name then
            return true
        end
    end

    return false
end

local function CheckMarker(widget, size)
    local gold = Numidium.UI.Morrowind.Constants.TextColor
    local width, height = Numidium.UI.GetImageSize('textures/door_icon.dds')

    assert(widget.Root.AbsoluteSize.X == size and widget.Root.AbsoluteSize.Y == size, 'Wrong marker size')
    assert(widget.Icon.AbsoluteSize.X == size * width / 8 and widget.Icon.AbsoluteSize.Y == size * height / 8,
        'Door icon must use the upper left 8x8 region')
    assert(widget.Icon.ColorTint:asHex() == gold:asHex(), 'Wrong map marker tint')
end

local function Zoom(delta)
    local origin = map.Viewport.AbsolutePosition
    local size = map.Viewport.AbsoluteSize

    map:OnWheel({UiX = origin.X + size.X * 0.4, UiY = origin.Y + size.Y * 0.6, DeltaY = delta})
end

local function CheckPanEdge(far)
    local viewport = map.Viewport.AbsolutePosition
    local canvas = map.Canvas.AbsolutePosition
    local size = map.Viewport.AbsoluteSize
    local image = map.Canvas.AbsoluteSize

    assert(canvas.X - viewport.X == (if far then size.X - image.X else 0), 'Horizontal drag escaped the map')
    assert(canvas.Y - viewport.Y == (if far then size.Y - image.Y else 0), 'Vertical drag escaped the map')
end

local function CheckZoomToCursor()
    local size = map.Viewport.AbsoluteSize
    local x, y = size.X * 0.4, size.Y * 0.6
    local beforeX, beforeY = map.PlayerX - x, map.PlayerY - y

    Zoom(1)
    assert(math.abs(map.PlayerX - x - beforeX * 1.08) <= 1, 'Horizontal zoom anchor moved')
    assert(math.abs(map.PlayerY - y - beforeY * 1.08) <= 1, 'Vertical zoom anchor moved')
end

Services.RunService.PreRender:Connect(function()
    frame += 1

    if frame == 45 then
        local state = assert(MapService:GetState())
        assert(state.Exterior and state.GridX == -2 and state.GridY == -9, state.Name)
        assert(MapService:GetFogOpacity(state.X, state.Y) < 0.1, 'Closed map did not explore')
        assert(HasLocation(state.Name), 'Named exterior not discovered')
        assert(HasLocation('Balmora'), 'ShowMap did not label Balmora')
        assert(not MapService:ExploreTile(200, 200), 'Unloaded tile accepted')

        for _, note in MapService:GetNotes() do
            if note.Name == 'Fog checkpoint' then
                assert(MapService:GetFogOpacity(note.X, note.Y) < 0.1, 'Explored tile did not persist')
                resumed = true
            end
        end

        if not resumed then
            local x, y = state.GridX + 0.25, state.GridY + 0.25

            if math.abs(x - state.X) < 0.3 then
                x = state.GridX + 0.75
            end

            assert(MapService:GetFogOpacity(x, y) > 0.9, 'Distant ground was already revealed')
            MapService:RevealArea(x, y, 0.16)
            assert(MapService:GetFogOpacity(x, y) < 0.1)
            MapService:SetNote(x, y, 'Fog checkpoint')
        end

        controller.Requested = true
    elseif frame == 65 then
        assert(map.Window.Root.Visible and map.Images and not map.Pending)
        assert(map.State.WorldTileSize == 18 and map.State.AllowZoom == nil)
        CheckZoomToCursor()
        assert(map.Zoom.Local > 1)
        Zoom(-200)
    elseif frame == 68 then
        local size = map.Viewport.AbsoluteSize
        local minimum = math.max(size.X / map.Width, size.Y / map.Height, 18 * 4) / map.State.TileSize

        assert(math.abs(map.Zoom.Local - minimum) < 0.0001)
        assert(map.Canvas.AbsoluteSize.X >= size.X and map.Canvas.AbsoluteSize.Y >= size.Y)
        Zoom(200)
        assert(map.Zoom.Local == 4)
        map:ToggleView()
    elseif frame == 80 then
        assert(map.World and map.Width > 0 and #map.Markers > 0)
        CheckMarker(map.MarkerWidgets[1], 12)
        map.Zoom.World = 1.5
    elseif frame == 83 then
        CheckMarker(map.MarkerWidgets[1], 18)
        map.Zoom.World = 0.75
    elseif frame == 86 then
        local grouped = false

        for _, widget in map.MarkerWidgets do
            CheckMarker(widget, math.floor(9 * math.sqrt(widget.Count)))
            grouped = grouped or widget.Count > 1
        end

        assert(grouped, 'Expected a grouped Balmora marker')
        Zoom(-200)
    elseif frame == 89 then
        local size = map.Viewport.AbsoluteSize
        local image = map.Canvas.AbsoluteSize
        local origin = map.Viewport.AbsolutePosition
        local position = map.Canvas.AbsolutePosition

        assert(image.X <= size.X and image.Y <= size.Y and (image.X == size.X or image.Y == size.Y))
        assert(math.abs(position.X - origin.X - (size.X - image.X) / 2) <= 1)
        assert(math.abs(position.Y - origin.Y - (size.Y - image.Y) / 2) <= 1)
        assert(map.Background.ColorTint:asHex() == Numidium.Colors:FromHex('#182421'):asHex())

        Zoom(200)
        assert(map.Zoom.World == 4)
        map:OnPress({ButtonName = 'Left', UiX = 10, UiY = 10})
        map:OnMove({UiX = 50000, UiY = 50000})
    elseif frame == 92 then
        CheckPanEdge(false)
        map:OnMove({UiX = -50000, UiY = -50000})
    elseif frame == 95 then
        CheckPanEdge(true)
        map:ToggleView()
    elseif frame == 100 then
        assert(map.Background.ColorTint:asHex() == Numidium.Colors:FromHex('#000000'):asHex())
        assert(map.Zoom.Local == 4)
        assert(not map.World and map.Arrow.Visible)
        local checkpoint

        for _, marker in map.Markers do
            if marker.Kind == 'Note' and marker.Name == 'Fog checkpoint' then
                checkpoint = marker
            end
        end

        assert(checkpoint, 'Map note missing after switching back from World')
        if resumed then
            MapService:SetNote(checkpoint.X, checkpoint.Y, '')
            for _, note in MapService:GetNotes() do
                assert(note.Name ~= 'Fog checkpoint', 'Map note deletion failed')
            end
        end

        if resumed then
            print('RESUMED_WORLD')
        end

        print('MAP_PASSED')
        controller:Close()
    end
end)
