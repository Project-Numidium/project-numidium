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
        map:ToggleView()
    elseif frame == 80 then
        assert(map.World and map.Width > 0 and #map.Markers > 0)
        map:ToggleView()
    elseif frame == 94 then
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
