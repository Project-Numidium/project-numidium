local MapMarkers = {}

function MapMarkers.Mount()
    local markers = Numidium.Services.ReplicationService:GetEvent('Numidium.MapMarkers')

    markers.OnClientEvent:Connect(MapMarkers.OnLocationsDiscovered)
    markers:FireServer()
end

function MapMarkers.OnLocationsDiscovered(ids)
    local cells = Numidium.Morrowind.Records.Cells
    local view = Numidium.Services.InventoryViewService

    for id in string.gmatch(ids, '[^\n]+') do
        local cell = cells:Get(id)

        if cell and not cell.IsInterior and cell.Name ~= '' then
            view:AddMapMarker(cell.Name, cell.GridX, cell.GridY)
        end
    end
end

return MapMarkers
