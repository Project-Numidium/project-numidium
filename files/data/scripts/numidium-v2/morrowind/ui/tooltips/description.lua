local L10NService = Numidium.Services.L10NService
local CellNames = require('scripts.numidium-v2.morrowind.cell_names')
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

function Description:Location(focus)
    if focus.Teleport then
        self:Line(L10NService:GetGameString('sTo', 'to'))
        local wilderness = L10NService:GetGameString('sDefaultCellname', 'Wilderness')
        self:Line(CellNames.GetDisplayName(focus.DestinationCellId, Numidium.Morrowind.Records, wilderness))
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
