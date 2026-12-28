local gameId = Numidium.Services.ContentService.GetGameId()

if gameId == 'morrowind' then
    return require('scripts.numidium-v2.morrowind.startup')
end

if gameId == 'oblivion' then
    return require('scripts.numidium-v2.oblivion.startup')
end

return false
