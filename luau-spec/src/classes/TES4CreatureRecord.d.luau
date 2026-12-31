declare extern type TES4CreatureRecord extends ActorRecord with
    read PackageIds: {string}?
    read BaseScale: number
    read Parts: {string}
end
