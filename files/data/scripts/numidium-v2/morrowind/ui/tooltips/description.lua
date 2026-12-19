local L10NService = Numidium.Services.L10NService
local Description = {}
Description.__index = Description

function Description.new(title)
    return setmetatable({Title = title, Lines = {}, Effects = {}}, Description)
end

function Description:Line(text)
    table.insert(self.Lines, text)
end

function Description:Field(key, fallback, value)
    local label = L10NService:GetGameString(key, fallback)
    local separator = if string.sub(label, -1) == ':' then ' ' else ': '

    self:Line(label .. separator .. value)
end

local function DestinationName(id)
    local records = Numidium.Morrowind.Records
    local cell = id and records.Cells:Get(id)

    if cell and cell.Name ~= '' then
        return cell.Name
    end

    if cell and cell.RegionId and cell.RegionId ~= '' then
        local region = records.Regions:Get(cell.RegionId)

        if region then
            return if region.Name ~= '' then region.Name else cell.RegionId
        end
    end

    return L10NService:GetGameString('sDefaultCellname', 'Wilderness')
end

function Description:Location(focus)
    if focus.Teleport then
        self:Line(L10NService:GetGameString('sTo', 'to'))
        self:Line(DestinationName(focus.DestinationCellId))
    end

    if focus.Locked then
        self:Field('sLockLevel', 'Lock Level', focus.LockLevel)
    elseif focus.LockLevel ~= 0 then
        self:Line(L10NService:GetGameString('sUnlocked', 'Unlocked'))
    end

    if focus.Trapped then
        self:Line(L10NService:GetGameString('sTrapped', 'Trapped'))
    end
end

return table.freeze(Description)
