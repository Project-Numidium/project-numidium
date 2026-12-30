declare extern type TES4NPCRecord extends ActorRecord with
    read RaceId: string
    read SpellIds: {string}
    read HairId: string
    read EyesId: string
    read IsFemale: boolean
    read HairLength: number
    read HairColor: number
    read TextureWeights: {number}
end
