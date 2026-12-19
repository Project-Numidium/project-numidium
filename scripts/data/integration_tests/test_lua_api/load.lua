local content = require('numidium.content')

local function testApparatusContent()
    local apparatuses = content.apparatuses.records
    apparatuses.NUMIDIUM_Generated_Apparatus = {
        name = 'Generated apparatus',
        model = 'meshes/a/generated.nif',
        icon = 'icons/a/generated.dds',
        mwscript = 'generated_script',
        type = content.apparatuses.TYPE.Alembic,
        quality = 2.5,
        weight = 4,
        value = 300,
    }
    local apparatus = apparatuses.NUMIDIUM_Generated_Apparatus
    apparatus.name = 'Modified apparatus'
    apparatus.model = 'meshes/a/modified.nif'
    apparatus.icon = 'icons/a/modified.dds'
    apparatus.mwscript = nil
    apparatus.type = content.apparatuses.TYPE.Calcinator
    apparatus.quality = 10
    apparatus.weight = 5.5
    apparatus.value = 450

    apparatuses.NUMIDIUM_Templated_Apparatus = { template = apparatus, name = 'Templated apparatus' }
    apparatuses.NUMIDIUM_Copied_Apparatus = apparatus
    apparatuses.NUMIDIUM_Temporary_Apparatus = { type = content.apparatuses.TYPE.Retort }
    apparatuses.NUMIDIUM_Temporary_Apparatus = nil

    local ok = pcall(function()
        apparatuses.NUMIDIUM_Invalid_Apparatus = { type = 4 }
    end)
    assert(not ok, 'Invalid apparatus type should be rejected during creation')
    ok = pcall(function()
        apparatus.type = -1
    end)
    assert(not ok, 'Invalid apparatus type should be rejected during mutation')
end

return {
    engineHandlers = {
        onContentFilesLoaded = function()
            content.statics.records.NUMIDIUM_Generated_Static = { model = 'meshes/generatedonload.nif' }
            testApparatusContent()
        end
    }
}
