local ContentService = Numidium.Services.ContentService

if ContentService.HasFile('Morrowind.esm') then
    return require('scripts.numidium-v2.morrowind.startup')
end

if ContentService.HasFile('Oblivion.esm') then
    return require('scripts.numidium-v2.oblivion.startup')
end

return false
