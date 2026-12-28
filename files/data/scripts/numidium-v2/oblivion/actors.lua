-- Stock modular equipment for the prison cast. Rigid face parts attach to the
-- head bone. Clothing and armor share the actor's skinning skeleton.
local function Outfit(body, hair)
    local head = {
        'characters/imperial/headhuman.nif',
        'characters/imperial/earshuman.nif',
        'characters/imperial/eyelefthuman.nif',
        'characters/imperial/eyerighthuman.nif',
        hair,
    }
    return {Body = body, Head = head}
end

local function Blade(sex, hair)
    return Outfit({
        'armor/blades/' .. sex .. '/cuirass.nif',
        'armor/blades/' .. sex .. '/greaves.nif',
        'armor/blades/m/boots.nif',
        'armor/blades/m/gauntlets.nif',
    }, hair)
end

local prisoner = Outfit({
    'clothes/lowerclass/01/m/shirt.nif',
    'clothes/lowerclass/01/m/pants.nif',
    'characters/_male/hand.nif',
    'characters/_male/foot.nif',
})

return {
    Skeleton = 'characters/_male/skeleton.nif',
    HeadBone = 'Bip01 Head',
    Idle = 'characters/_male/idle.kf',
    Walk = 'characters/_male/walkforward.kf',
    Morphs = {
        ['characters/imperial/headhuman.nif'] = 'characters/imperial/headhuman.egm',
        ['characters/imperial/earshuman.nif'] = 'characters/imperial/earshuman.egm',
    },
    Textures = {
        ['textures/facegen/ears/human/earshuman.dds'] = 'textures/characters/imperial/earshuman.dds',
        ['textures/grey.dds'] = 'textures/characters/hair/grey.dds',
    },
    Outfits = {
        ['oblivion.esm:0x1fc43'] = prisoner,
        ['oblivion.esm:0x32a15'] = Blade('f', 'characters/hair/humanfemalefringes.nif'),
        ['oblivion.esm:0x32a16'] = Blade('m', 'characters/hair/style03.nif'),
        ['oblivion.esm:0x32a17'] = Blade('m', 'characters/hair/redguardmalecornrows.nif'),
        ['oblivion.esm:0x32a18'] = Outfit({
            'clothes/upperclass/emperor/shirt.nif',
            'clothes/upperclass/emperor/shoes.nif',
            'characters/_male/hand.nif',
        }, 'characters/hair/emperor.nif'),
        Player = prisoner,
    },
}
