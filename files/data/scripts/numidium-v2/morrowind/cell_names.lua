-- Use content records so a destination can be named before anyone enters its cell.
local CellNames = {}

function CellNames.GetDisplayName(id, records, wilderness)
    if not id or id == '' then
        return wilderness
    end

    local cellId = id:gsub('^cell:', '')
    local cell = records.Cells:Get(cellId)

    if not cell then
        -- Interior IDs are names, including destinations added by scripts.
        return if cellId:match('^Esm3ExteriorCell:') then wilderness else cellId
    end

    if cell.Name ~= '' then
        return cell.Name
    end

    if cell.RegionId and cell.RegionId ~= '' then
        local region = records.Regions:Get(cell.RegionId)

        if region then
            return if region.Name ~= '' then region.Name else cell.RegionId
        end
    end

    return wilderness
end

return table.freeze(CellNames)
