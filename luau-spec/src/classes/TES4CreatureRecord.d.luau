declare extern type TES4CreatureRecord extends ActorRecord with
    read Speed: number
    read Strength: number
    read PackageIds: {string}?
    read BaseScale: number
    read Parts: {string}
end
