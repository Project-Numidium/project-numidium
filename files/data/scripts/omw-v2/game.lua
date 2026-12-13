local ContentService = OpenMW.Services.ContentService

if ContentService.HasFile('Morrowind.esm') then
    return require('scripts.omw-v2.morrowind.startup')
end

return require('scripts.omw-v2.fallback.startup')
