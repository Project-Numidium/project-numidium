local Services = Numidium.Services
local MapService = Numidium.MorrowindServices.MapService
local World = Services.WorldService
local Records = Numidium.Morrowind.Records
local CellNames = require('scripts.numidium-v2.morrowind.cell_names')

-- Distances are fractions of one local map tile. Opacity ranges from clear to opaque.
local revealRadius = 0.17
local markerFogLimit = 200 / 255
local palette = 'textures/numidium_map_color_palette.dds'
local wilderness = Services.L10NService:GetGameString('sDefaultCellname', 'Wilderness')

local MapController = {}
MapController.__index = MapController

function MapController.new()
    local self = setmetatable({}, MapController)
    self.Doors = {}
    self.Revision = 0
    self.MarkerVersion = 0
    self.VisibleMarkers = {}
    self.MagicMarkers = {}

    MapService:Configure(palette)

    for _, cell in World:GetCells() do
        for _, object in cell:GetChildren() do
            self:Track(object)
        end
    end

    World.ObjectAdded:Connect(function(object) self:Track(object) end)
    World.ObjectRemoved:Connect(function(object) self:Untrack(object) end)

    local markers = Services.ReplicationService:GetEvent('Numidium.MapMarkers')

    markers.OnClientEvent:Connect(function(ids) self:OnLocationsDiscovered(ids) end)
    markers:FireServer()

    local detection = Services.ReplicationService:GetEvent('Numidium.DetectionMarkers')

    detection.OnClientEvent:Connect(function(...) self:ReceiveDetection(...) end)
    detection:FireServer()

    -- Exploration continues when the player closes or unpins the map.
    Services.RunService.PreRender:Connect(function() self:Update() end)

    return self
end

function MapController:Track(object)
    if not object.IsValid or not object:IsA('Door') or self.Doors[object] then
        return
    end

    self.Doors[object] = object.Changed:Connect(function()
        self.Revision += 1
    end)
    self.Revision += 1
end

function MapController:Untrack(object)
    local connection = self.Doors[object]

    if connection then
        connection:Disconnect()
        self.Doors[object] = nil
        self.Revision += 1
    end
end

function MapController:OnLocationsDiscovered(ids)
    -- ShowMap and FillMap label destinations without revealing their terrain.
    for id in string.gmatch(ids, '[^\n]+') do
        local cell = Records.Cells:Get(id)

        if cell and not cell.IsInterior and cell.Name ~= '' then
            MapService:AddLocation(cell.Name, cell.GridX, cell.GridY)
        end
    end
end

function MapController:ReceiveDetection(cell, data, first, last)
    if first then
        self.PendingDetection = {}
    end

    if not self.PendingDetection then
        return
    end

    for kind, x, y in string.gmatch(data, '(%a+) (%-?%d+) (%-?%d+)\n') do
        table.insert(self.PendingDetection, {Kind = kind, X = tonumber(x), Y = tonumber(y)})
    end

    if last then
        self.DetectionCell = cell
        self.Detection = self.PendingDetection
        self.PendingDetection = nil
    end
end

local noMarkers = table.freeze({})

function MapController:Update()
    local state = MapService:GetState()
    self.State = state

    if not state then
        return
    end

    local player = Services.PlayerService.LocalPlayer
    local actor = player and player.IsValid and player.Actor
    local cell = actor and actor.Parent

    self.MagicMarkers = if cell and self.DetectionCell == cell.Id then self.Detection else noMarkers

    if state.Exterior then
        if self.GridX ~= state.GridX or self.GridY ~= state.GridY then
            if MapService:ExploreTile(state.GridX, state.GridY) then
                self.GridX, self.GridY = state.GridX, state.GridY

                if state.CellName ~= '' then
                    MapService:AddLocation(state.Name, state.GridX, state.GridY)
                end
            end
        end
    else
        self.GridX, self.GridY = nil, nil
    end

    if self.X ~= state.X or self.Y ~= state.Y or self.Layer ~= state.Revision then
        MapService:RevealArea(state.X, state.Y, revealRadius)
        self.X, self.Y = state.X, state.Y
        self.Layer = state.Revision
    end

    local x = math.floor(state.X * 64)
    local y = math.floor(state.Y * 64)

    if self.MarkerX ~= x or self.MarkerY ~= y or self.MarkerLayer ~= state.Revision
        or self.MarkerRevision ~= self.Revision or self.Fog ~= state.Fog then
        self.MarkerX, self.MarkerY = x, y
        self.MarkerLayer = state.Revision
        self.MarkerRevision = self.Revision
        self.Fog = state.Fog
        self:RefreshDoors(state)
    end
end

function MapController:DoorMarker(door, state)
    if not door.IsValid or not door.Teleport or not door.DestinationCellId or door:GetAttribute('Disabled') then
        return
    end

    local cell = door.Parent
    local player = Services.PlayerService.LocalPlayer
    local actor = player and player.IsValid and player.Actor

    if not cell or not actor or (cell ~= actor.Parent and not (state.Exterior and cell:GetAttribute('GridX'))) then
        return
    end

    local position = door.Position
    local x, y = MapService:ProjectLocal(position.X, position.Y)

    if not x or x < state.Left or x >= state.Right + 1 or y < state.Top or y >= state.Bottom + 1 then
        return
    end

    if state.Fog and MapService:GetFogOpacity(x, y) >= markerFogLimit then
        return
    end

    local name = CellNames.GetDisplayName(door.DestinationCellId, Records, wilderness)

    if name ~= '' then
        return {Kind = 'Door', Name = name, X = x, Y = y}
    end
end

function MapController:RefreshDoors(state)
    local visible = {}

    for door in self.Doors do
        local marker = self:DoorMarker(door, state)

        if marker then
            table.insert(visible, marker)
        end
    end

    -- Keep existing marker widgets and their hover timers when only the player moved.
    if #visible == #self.VisibleMarkers then
        local unchanged = true

        for index, marker in visible do
            local previous = self.VisibleMarkers[index]

            if previous.Name ~= marker.Name or previous.X ~= marker.X or previous.Y ~= marker.Y then
                unchanged = false
                break
            end
        end

        if unchanged then
            return
        end
    end

    self.VisibleMarkers = visible
    self.MarkerVersion += 1
end

function MapController:RefreshNotes()
    -- Invalidate both views even if none of the door positions changed.
    self.MarkerVersion += 1
end

-- At distant zoom levels, show one marker at the center of each settlement.
local function GroupLocations(locations)
    local byName = {}
    local groups = {}

    for _, location in locations do
        local name = string.match(location.Name, '^[^,]*')
        local group = byName[name]

        if not group then
            group = {Kind = 'Location', Name = name, Count = 0, X = 0, Y = 0}
            byName[name] = group
            table.insert(groups, group)
        end

        group.Count += 1
        group.X += location.X
        group.Y += location.Y
    end

    for _, group in groups do
        group.X /= group.Count
        group.Y /= group.Count
    end

    return groups
end

function MapController:GetMarkers(world, grouped)
    if world then
        local locations = MapService:GetLocations()

        if grouped then
            return GroupLocations(locations)
        end

        for _, location in locations do
            location.Kind = 'Location'
        end

        return locations
    end

    local markers = MapService:GetNotes()

    for _, note in markers do
        note.Kind = 'Note'
    end

    for _, marker in self.VisibleMarkers do
        table.insert(markers, marker)
    end

    return markers
end

return table.freeze(MapController)
