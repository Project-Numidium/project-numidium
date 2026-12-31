declare extern type TES4NPCRecord extends ActorRecord with
    read Speed: number
    read Strength: number
    read Athletics: number
    read HeavyArmor: number
    read LightArmor: number
    read PackageIds: {string}?
    read RaceId: string
    read Acrobatics: number
    read SpellIds: {string}
    read HairId: string
    read EyesId: string
    read IsFemale: boolean
    read HairLength: number
    read HairColor: number
    read TextureWeights: {number}
end
